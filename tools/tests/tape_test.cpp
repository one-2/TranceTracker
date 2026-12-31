// tape_test — the tape recorder, the MP3 size rule and the popup after a render or a take, headless.
// Most of it runs on a stand-in encoder that writes as many bytes as a constant-bit-rate one would;
// test_real_mp3* runs the app's own (LAME) and reads the files back with dr_mp3.
//
// Not covered: a real slow disk, the share sheet, a browser's download.

#include <cmath>
#include <cstddef>
#include <cstring>
#include <filesystem>
#include <new>
#include <thread>

#ifndef _WIN32
#include <csignal>
#include <sys/resource.h>
#endif

#include "common.h"
#include "mp3/lame-encoder.h"
#include "songcore/mp3_export.h"
#include "songcore/tape.h"
#include "ui/button_mapper.h"
#include "ui/input_dispatcher.h"
#include "ui/std_filesystem.h"
#include "vendor/dr_mp3/dr_mp3.h"   // declarations; audio-decoders.cpp has the bodies

namespace {
thread_local bool counting    = false;
thread_local long allocations = 0;
void* take(std::size_t n) {
    if (counting) ++allocations;
    if (void* p = std::malloc(n ? n : 1)) return p;
    throw std::bad_alloc();
}
}  // namespace

void* operator new(std::size_t n) { return take(n); }
void* operator new[](std::size_t n) { return take(n); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

using namespace songcore;
using namespace pt::ui;
namespace fsys = std::filesystem;

namespace {

constexpr int BLOCK = 512;
std::string   g_dir;

// Frames × (kbps × 125 / rate) bytes, and a last frame's worth at the end.
struct FakeEncoder : Mp3Encoder {
    double perFrame = 0, owed = 0;
    int    bytesPerSecond = 0;
    bool begin(int rate, int kbps) override {
        bytesPerSecond = kbps * 125;
        perFrame       = static_cast<double>(bytesPerSecond) / rate;
        return true;
    }
    bool encode(const int16_t*, int frames, std::vector<uint8_t>& out) override {
        owed += frames * perFrame;
        const auto n = static_cast<size_t>(owed);
        owed -= static_cast<double>(n);
        out.insert(out.end(), n, 0x55);
        return true;
    }
    bool end(std::vector<uint8_t>& out) override {
        out.insert(out.end(), 1500, 0x55);
        return true;
    }
};
std::unique_ptr<Mp3Encoder> fake() { return std::make_unique<FakeEncoder>(); }

std::vector<int16_t> samples(const std::string& path) {
    const std::string    b = read_file(path);
    std::vector<int16_t> out;
    for (size_t i = 44; i + 1 < b.size(); i += 2)
        out.push_back(static_cast<int16_t>(static_cast<uint8_t>(b[i]) | (static_cast<uint8_t>(b[i + 1]) << 8)));
    return out;
}

// A WAV of `seconds` of silence, sparse on disk.
std::string silent_wav(const std::string& name, int seconds) {
    const std::string path = g_dir + "/" + name + ".wav";
    { WavStreamWriter w(path, 44100); CHECK(w.is_open() && w.finish()); }
    const uint32_t data = static_cast<uint32_t>(seconds) * 44100u * 4u;
    fsys::resize_file(path, 44 + static_cast<uintmax_t>(data));
    std::FILE*     f = std::fopen(path.c_str(), "r+b");
    const uint8_t  n[4] = {static_cast<uint8_t>(data), static_cast<uint8_t>(data >> 8),
                           static_cast<uint8_t>(data >> 16), static_cast<uint8_t>(data >> 24)};
    CHECK(f && std::fseek(f, 40, SEEK_SET) == 0 && std::fwrite(n, 1, 4, f) == 4);
    std::fclose(f);
    return path;
}

// The app without a window: the buttons, the screens, the engine.
struct App {
    std::unique_ptr<AudioEngine> engine = std::make_unique<AudioEngine>();
    SongcoreHost                 host{engine.get(), AudioEngine::SAMPLE_RATE};
    AppState                     s;
    StdFileSystem                fs{g_dir};
    std::unique_ptr<InputDispatcher> d;
    MapperState ms;
    ButtonMods  held;
    uint64_t    now = 100000;
    std::vector<std::vector<std::string>> shared;

    App() {
        host.new_project();
        host.push_params();
        Project& p = host.edit_project();
        p.tracks[0].chainRefs       = {0};
        p.chains[0].phraseRefs[0]   = 0;
        PhraseStep& st              = p.phrases[0].steps[0];
        st.note                     = Note{0, 4};
        st.instrument               = 0;
        st.volume                   = 0x60;
        host.set_instrument_type(0, InstrumentType::ACID, false);
        host.push_instrument(0);
        s.project = &p;
        d         = std::make_unique<InputDispatcher>(s, host, fs);
    }

    void event(Button b, bool down) {
        if (b == Button::A) held.a = down;
        if (b == Button::B) held.b = down;
        if (b == Button::R_SHIFT) held.r = down;
        now += 20;
        d->set_now(static_cast<long long>(now));
        handle_button(ButtonEvent{b, down ? ButtonAction::PRESSED : ButtonAction::RELEASED, held}, *d, ms, now);
    }
    void tap(Button b) { event(b, true); event(b, false); }
    void a() { now += 1000; tap(Button::A); }
    void down(int times = 1) { for (int i = 0; i < times; ++i) tap(Button::DPAD_DOWN); }

    // PROJECT, the cursor on EXPORT's button `column` (1 MIX, 2 STEMS, 3 TAPE).
    void to_export(int column) {
        s.currentScreen = ScreenType::PROJECT;
        s.projectCursor = {static_cast<int>(ProjectRow::EXPORT), column};
    }

    // The live stream, as a device asks for it, with the frame's poll between blocks.
    std::vector<int16_t> run(int blocks, bool poll = true) {
        std::vector<int16_t> heard;
        float                out[BLOCK * 2];
        for (int i = 0; i < blocks; ++i) {
            host.poll();
            engine->processLiveBlock(out, BLOCK, 2, static_cast<float>(AudioEngine::SAMPLE_RATE));
            for (const float v : out) heard.push_back(float_to_int16(v));
            if (poll) d->poll_tape();
        }
        return heard;
    }
    void convert() {
        for (int i = 0; s.take.converting && i < 100000; ++i) d->poll_tape();
        CHECK(!s.take.converting);
    }
};

// ── the recorder ──

// What the tape holds is what processLiveBlock gave out, a knob turned in the middle included.
void test_samples(bool threaded) {
    App          app;
    TapeRecorder tape(threaded);
    const std::string path = g_dir + "/equal.wav";
    app.host.play_song(0, 0);
    CHECK(tape.start(app.engine->masterTap(), path, AudioEngine::SAMPLE_RATE));
    std::vector<int16_t> heard = app.run(60, false);
    CHECK(!tape.poll(AudioEngine::SAMPLE_RATE));
    app.host.edit_project().masterVolume = 0x40;
    app.host.push_globals();
    const std::vector<int16_t> after = app.run(60, false);
    heard.insert(heard.end(), after.begin(), after.end());
    const TapeRecorder::Take take = tape.stop();
    CHECK(take.ok && !take.diskFull && !take.dropped && take.frames == 120 * BLOCK);
    CHECK(samples(path) == heard);
    CHECK(*std::max_element(heard.begin(), heard.end()) > 100);
    CHECK(!fsys::exists(path + ".tmp"));
}

// The metronome is heard and is not on the tape: with it on, the tape holds what it holds with it off.
void test_no_click_on_tape() {
    const auto take = [&](bool click, std::vector<int16_t>& heard) {
        App          app;
        TapeRecorder tape(false);
        const std::string path = g_dir + "/click.wav";
        app.engine->setMetronome(click, 0.5f);
        CHECK(tape.start(app.engine->masterTap(), path, AudioEngine::SAMPLE_RATE));
        app.host.play_song(0, 0);
        heard = app.run(120, false);
        CHECK(tape.stop().ok);
        return samples(path);
    };
    std::vector<int16_t> with, without;
    const std::vector<int16_t> on = take(true, with), off = take(false, without);
    CHECK(with != without);
    CHECK(on == off && off == without);
}

void test_audio_thread_allocates_nothing() {
    App          app;
    TapeRecorder tape(false);
    app.host.play_song(0, 0);
    float out[BLOCK * 2];
    const auto block = [&] {
        app.engine->processLiveBlock(out, BLOCK, 2, static_cast<float>(AudioEngine::SAMPLE_RATE));
    };
    block();
    counting = true;
    for (int i = 0; i < 50; ++i) block();
    counting = false;
    const long without = allocations;
    CHECK(tape.start(app.engine->masterTap(), g_dir + "/alloc.wav", AudioEngine::SAMPLE_RATE));
    allocations = 0;
    counting    = true;
    for (int i = 0; i < 50; ++i) block();
    counting = false;
    CHECK(allocations <= without);
    CHECK(tape.stop().ok);
}

// Nobody takes from the ring (a disk that hangs): audio goes on, and the take says it has gaps.
void test_slow_disk() {
    App app;
    app.to_export(3);
    TapeRecorder tape(false);
    CHECK(tape.start(app.engine->masterTap(), g_dir + "/slow.wav", AudioEngine::SAMPLE_RATE));
    app.run(MasterTap::Ring::CAPACITY / BLOCK + 20, false);
    const TapeRecorder::Take take = tape.stop();
    CHECK(take.ok && take.dropped && take.frames == MasterTap::Ring::CAPACITY);
}

#ifndef _WIN32
void set_file_limit(rlim_t bytes) {
    rlimit r{};
    CHECK(getrlimit(RLIMIT_FSIZE, &r) == 0);
    r.rlim_cur = bytes;
    CHECK(setrlimit(RLIMIT_FSIZE, &r) == 0);
}

// A file size limit stands in for a full disk: the write fails part way.
void test_full_disk() {
    std::signal(SIGXFSZ, SIG_IGN);
    App app;
    app.to_export(3);
    app.a();
    CHECK(app.s.tapeOn);
    set_file_limit(100000);
    app.run(100);
    for (int i = 0; app.s.tapeOn && i < 200; ++i) { std::this_thread::sleep_for(std::chrono::milliseconds(10)); app.d->poll_tape(); }
    set_file_limit(RLIM_INFINITY);
    CHECK(!app.s.tapeOn && app.s.take.isOpen && app.s.take.note == "DISK FULL: CUT SHORT");
    const std::string path = app.s.take.files.at(0);
    WavInfo           info;
    CHECK(wav_info(path, info) && info.frames > 0 && info.frames * 4 + 44 <= 100000);
    CHECK(fsys::file_size(path) >= static_cast<uintmax_t>(info.frames * 4 + 44));

    // Full from the start: no file, and it says so.
    app.tap(Button::B);
    CHECK(!app.s.take.isOpen);
    set_file_limit(10);
    app.a();
    set_file_limit(RLIM_INFINITY);
    CHECK(!app.s.tapeOn && app.s.statusMessage == "TAPE FAILED" && !app.s.take.isOpen);
}
#endif

// ── the bit rate ──

void test_rates() {
    CHECK(mp3_kbps_for(1) == 320);
    CHECK(mp3_kbps_for(240) == 320);   // 240 s at 320 is 9.6 MB
    CHECK(mp3_kbps_for(250) == 256);
    CHECK(mp3_kbps_for(600) == 128);
    CHECK(mp3_kbps_for(2400) == 32);
    CHECK(mp3_kbps_for(2500) == 0);
    for (int seconds = 1; seconds < 2600; seconds += 7) {
        const int kbps = mp3_kbps_for(seconds);
        if (kbps) CHECK(seconds * kbps * 125LL < MP3_LIMIT_BYTES);
        for (const int higher : MP3_RATES)
            if (higher > kbps) CHECK(mp3_bytes_bound(seconds, higher) >= MP3_LIMIT_BYTES);
    }
}

// Ten minutes: below 10 MB, at the highest rate that fits.
void test_long_mp3() {
    const std::string wav = silent_wav("long", 600);
    Mp3Job            job(wav, fake());
    CHECK(job.kbps() == 128);
    int steps = 0;
    while (job.step(65536) == Mp3Job::State::RUNNING) ++steps;
    CHECK(job.state() == Mp3Job::State::DONE && steps > 100);
    const uintmax_t size = fsys::file_size(g_dir + "/long.mp3");
    CHECK(size < 10000000 && size > 9500000 && !fsys::exists(g_dir + "/long.mp3.tmp"));
    fsys::remove(wav);

    const std::string huge = silent_wav("huge", 2600);
    Mp3Job            none(huge, fake());
    CHECK(none.state() == Mp3Job::State::TOO_LONG && !fsys::exists(g_dir + "/huge.mp3.tmp"));
    fsys::remove(huge);
}

// ── the real encoder ──

// Left 440 Hz at half of full scale, right white noise or 1 kHz at a quarter.
std::string tone_wav(const std::string& name, int rate, int seconds, bool noise) {
    const std::string path = g_dir + "/" + name + ".wav";
    WavStreamWriter   w(path, rate);
    CHECK(w.is_open());
    std::vector<float> block(static_cast<size_t>(rate) * 2);
    uint32_t           random = 1;
    for (int second = 0; second < seconds; ++second) {
        for (int i = 0; i < rate; ++i) {
            random = random * 1664525u + 1013904223u;
            const double t = static_cast<double>(i) / rate;
            block[i * 2]     = static_cast<float>(0.5 * std::sin(2 * 3.14159265358979 * 440 * t));
            block[i * 2 + 1] = noise ? (static_cast<int>(random >> 16) - 32768) / 40000.0f
                                     : static_cast<float>(0.25 * std::sin(2 * 3.14159265358979 * 1000 * t));
        }
        w.append_interleaved(block.data(), rate);
    }
    CHECK(w.finish());
    return path;
}

struct Decoded {
    int      channels = 0, rate = 0;
    uint64_t frames = 0;
    double   rms[2] = {0, 0};
    double   seconds() const { return rate ? static_cast<double>(frames) / rate : 0.0; }
};

Decoded decode(const std::string& path) {
    Decoded d;
    drmp3   mp3;
    CHECK(drmp3_init_file(&mp3, path.c_str(), nullptr));
    d.channels = static_cast<int>(mp3.channels);
    d.rate     = static_cast<int>(mp3.sampleRate);
    CHECK(d.channels == 2);
    int16_t pcm[4096 * 2];
    double  sum[2] = {0, 0};
    while (const drmp3_uint64 n = drmp3_read_pcm_frames_s16(&mp3, 4096, pcm)) {
        for (drmp3_uint64 i = 0; i < n * 2; ++i) sum[i & 1] += static_cast<double>(pcm[i]) * pcm[i];
        d.frames += n;
    }
    drmp3_uninit(&mp3);
    for (int c = 0; c < 2; ++c) d.rms[c] = d.frames ? std::sqrt(sum[c] / static_cast<double>(d.frames)) / 32767 : 0;
    return d;
}

Mp3Job::State convert(Mp3Job& job) {
    while (job.step(65536) == Mp3Job::State::RUNNING) {}
    return job.state();
}

// Both device rates: the MP3 decodes to the same length, rate, channels and level.
void test_real_mp3() {
    for (const int rate : {44100, 48000}) {
        const std::string wav = tone_wav("tone" + std::to_string(rate), rate, 5, false);
        Mp3Job            job(wav, ptmp3::make_lame_encoder());
        CHECK(job.kbps() == 320 && convert(job) == Mp3Job::State::DONE);
        CHECK(fsys::file_size(job.path()) == static_cast<uintmax_t>(job.bytes()));
        CHECK(job.bytes() <= mp3_bytes_bound(5, 320) && job.bytes() > 5 * 40000);
        const Decoded d = decode(job.path());
        CHECK(d.rate == rate && d.seconds() >= 5.0 && d.seconds() < 5.1);
        CHECK(std::fabs(d.rms[0] - 0.354) < 0.02 && std::fabs(d.rms[1] - 0.177) < 0.01);
    }
}

// The longest takes of a rate, where the file comes closest to the limit: below 10,000,000 bytes, and
// all of it decodes. 2400 s is the MPEG-2 end of the table, where LAME lowers the sample rate.
void test_real_mp3_long() {
    struct Case { int seconds, kbps; bool silent; };
    for (const Case c : {Case{249, 320, false}, Case{600, 128, false}, Case{2400, 32, true}}) {
        const std::string wav = c.silent ? silent_wav("real", c.seconds) : tone_wav("real", 44100, c.seconds, true);
        Mp3Job            job(wav, ptmp3::make_lame_encoder());
        CHECK(job.kbps() == c.kbps && convert(job) == Mp3Job::State::DONE);
        const uintmax_t size = fsys::file_size(job.path());
        const Decoded   d    = decode(job.path());
        std::printf("mp3: %d s at %d kbps: %ju bytes, %.3f s at %d Hz\n", c.seconds, c.kbps, size, d.seconds(), d.rate);
        CHECK(size < 10000000 && size > static_cast<uintmax_t>(c.seconds) * c.kbps * 125);
        CHECK(d.seconds() >= c.seconds && d.seconds() < c.seconds + 0.2);
        fsys::remove(wav);
        fsys::remove(job.path());
    }
}

// ── the popup ──

void test_popup_after_take() {
    App app;
    app.d->makeMp3Encoder = fake;
    app.to_export(3);
    app.a();
    CHECK(app.s.tapeOn && !app.s.take.isOpen);
    // It goes on while another screen is up.
    app.s.currentScreen = ScreenType::MIXER;
    app.run(100);
    app.to_export(3);
    app.a();
    CHECK(!app.s.tapeOn && app.s.take.isOpen && app.s.take.recorded && app.s.take.kbps == 320);
    const std::string wav = app.s.take.files.at(0);
    CHECK(wav.find("_TAPE_") != std::string::npos && fsys::exists(wav));

    // The popup owns the buttons; MP3 shows progress and, on a desktop, the new file's name.
    app.down();
    CHECK(app.s.take.cursorRow == static_cast<int>(TakeRow::MP3));
    app.a();
    CHECK(app.s.take.converting);
    app.convert();
    CHECK(app.s.take.isOpen && app.s.take.files.at(0) == mp3_path_for(wav) && fsys::exists(mp3_path_for(wav)));
    CHECK(app.s.take.result.rfind("MP3 SAVED", 0) == 0 && fsys::exists(wav));
    app.a();   // CLOSE, where the cursor is
    CHECK(!app.s.take.isOpen);

    // With nothing recorded there is no popup.
    app.to_export(3);
    app.a();
    app.a();
    CHECK(!app.s.take.isOpen && app.s.statusMessage == "NOTHING RECORDED");
}

void test_popup_after_render_and_share() {
    App app;
    app.d->shareFiles     = [&app](const std::vector<std::string>& f) { app.shared.push_back(f); };
    app.d->makeMp3Encoder = fake;
    const auto render = [&](int column) {
        app.to_export(column);
        app.a();
        CHECK(app.s.renderDialog.isOpen);
        app.down(3);
        app.a();
    };

    render(1);
    CHECK(!app.s.renderDialog.isOpen && app.s.take.isOpen && !app.s.take.recorded && app.s.take.files.size() == 1);
    const std::string wav = app.s.take.files[0];
    CHECK(app.shared.empty());
    app.a();   // WAV
    CHECK(!app.s.take.isOpen && app.shared.size() == 1 && app.shared[0] == std::vector<std::string>{wav});

    render(1);
    app.down();
    app.a();   // MP3: shared once it is made
    CHECK(app.shared.size() == 1);
    app.convert();
    CHECK(!app.s.take.isOpen && app.shared.size() == 2 && app.shared[1].at(0).find(".mp3") != std::string::npos);

    // B stops the encoder and leaves no part of an MP3.
    render(1);
    const std::string mp3 = mp3_path_for(app.s.take.files.at(0));
    app.down();
    app.a();
    app.tap(Button::B);
    CHECK(app.s.take.isOpen && !app.s.take.converting && !fsys::exists(mp3) && !fsys::exists(mp3 + ".tmp"));
    app.tap(Button::B);
    CHECK(!app.s.take.isOpen);

    // STEMS: one popup for all of them.
    render(2);
    CHECK(app.s.take.isOpen && !app.s.take.files.empty());
    const size_t stems = app.s.take.files.size();
    app.down();
    app.a();
    app.convert();
    CHECK(app.shared.back().size() == stems);
}

// The popup on the app's own encoder: what the shell sets.
void test_popup_real_mp3() {
    App app;
    app.d->makeMp3Encoder = ptmp3::make_lame_encoder;
    app.to_export(3);
    app.a();
    app.run(200);
    app.a();
    CHECK(app.s.take.isOpen && app.s.take.kbps == 320);
    const std::string mp3 = mp3_path_for(app.s.take.files.at(0));
    app.down();
    app.a();
    app.convert();
    CHECK(app.s.take.result.rfind("MP3 SAVED", 0) == 0);
    const Decoded d = decode(mp3);
    CHECK(d.rate == AudioEngine::SAMPLE_RATE && d.frames >= 200 * BLOCK);
}

void test_no_encoder_and_guards() {
    App app;
    app.to_export(3);
    app.a();
    app.run(10);
    // A render would silence what the tape takes.
    app.to_export(1);
    app.a();
    app.down(3);
    app.a();
    CHECK(app.s.tapeOn && app.s.statusMessage == "STOP TAPE FIRST" && !app.s.take.isOpen);
    app.to_export(3);
    app.a();
    CHECK(app.s.take.isOpen && app.s.take.kbps == 0 && app.s.take.noMp3 == "NOT IN THIS BUILD");
    app.down();   // over MP3 to CLOSE
    CHECK(app.s.take.cursorRow == static_cast<int>(TakeRow::CLOSE));
}

}  // namespace

int main() {
    g_dir = (fsys::temp_directory_path() / "pt_tape_test").string();
    fsys::remove_all(g_dir);
    fsys::create_directories(g_dir);

    test_samples(false);
    test_samples(true);
    test_no_click_on_tape();
    test_audio_thread_allocates_nothing();
    test_slow_disk();
#ifndef _WIN32
    test_full_disk();
#endif
    test_rates();
    test_long_mp3();
    test_real_mp3();
    test_real_mp3_long();
    test_popup_real_mp3();
    test_popup_after_take();
    test_popup_after_render_and_share();
    test_no_encoder_and_guards();

    fsys::remove_all(g_dir);
    std::printf("tape_test: ok\n");
    return 0;
}
