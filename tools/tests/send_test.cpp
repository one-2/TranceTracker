// send_test <sounds folder> — what each track feeds the send buses, read at every bus's input while the
// song plays as it does live. MUTE stops it for every kind of voice; on a PRE track the fader leaves it
// alone, on a POST track the fader scales it.
#include <algorithm>
#include <cmath>

#include "common.h"
#include "songcore/effect_codes.h"

using namespace songcore;

static std::string g_sounds;

constexpr int BLOCK = 256;
// REV, DEL and one added bus.
constexpr int BUSES[] = {BUS_REV, BUS_DEL, BUS_EXTRA_FIRST};

static const InstrumentType KINDS[] = {InstrumentType::SAMPLER, InstrumentType::SOUNDFONT, InstrumentType::MONO,
                                       InstrumentType::ACID,    InstrumentType::POLY,      InstrumentType::HOOVER,
                                       InstrumentType::FM,      InstrumentType::MACRO,     InstrumentType::BOOM};

static const char* kind_name(InstrumentType t) { return INSTRUMENT_TYPE_NAMES[static_cast<int>(t)]; }

// Tempo 60: a row is 0.25 s. C-4 once a second on track 1, sending to all three buses.
static Project song(InstrumentType type) {
    Project p = make_default_project();
    p.tempo = 60;
    add_bus(p, BUS_EXTRA_FIRST, BUS_DELAY);
    Instrument& ins = p.instruments[0];
    ins.instrumentType = type;
    if (type == InstrumentType::SAMPLER) ins.sampleFilePath = "sine.wav";   // loaded by hand, below
    ins.reverbSend = ins.delaySend = ins.fxSends[0] = 0xC0;
    p.tracks[0].chainRefs = {0};
    p.chains[0].phraseRefs[0] = 0;
    for (int row : {0, 4, 8, 12}) p.phrases[0].steps[static_cast<size_t>(row)].note = Note{0, 4};
    return p;
}

// The song played block by block, as the device's callback does it.
struct Live {
    Rig rig;

    explicit Live(const Project& p) {
        rig.load(p);
        const InstrumentType type = p.instruments[0].instrumentType;
        if (type == InstrumentType::SAMPLER) {   // six seconds of a 220 Hz sine
            std::vector<float> data(6 * AudioEngine::SAMPLE_RATE);
            for (size_t i = 0; i < data.size(); ++i)
                data[i] = 0.5f * std::sin(6.2831853f * 220.0f * static_cast<float>(i % 48000) / 48000.0f);
            CHECK(rig.engine->loadSample(0, data.data(), static_cast<int>(data.size())));
        }
        if (type == InstrumentType::SOUNDFONT)
            CHECK(rig.host.load_soundfont(0, g_sounds + "/Soundfonts/Factory.sf2"));
        if (type == InstrumentType::BOOM) CHECK(rig.engine->loadDrumBank(g_sounds + "/Samples/Factory/BOOM"));
        rig.host.push_globals();
        rig.engine->resetEffectState();         // two runs of one song are then the same samples
        for (int i = 0; i < 20; ++i) block();   // the device runs before PLAY: the gates have settled
    }

    void block() {
        float out[BLOCK * 2];
        rig.host.poll();
        rig.engine->processLiveBlock(out, BLOCK, 2, static_cast<float>(AudioEngine::SAMPLE_RATE));
    }

    float input(int bus) const {
        float peak = 0.0f;
        for (int c = 0; c < 2; ++c) {
            const float* in = rig.engine->busInput(bus, c);
            CHECK(in);
            for (int i = 0; i < BLOCK; ++i) peak = std::max(peak, std::fabs(in[i]));
        }
        return peak;
    }

    void mute(bool on) {   // as R+B does
        rig.host.edit_project().tracks[0].mute = on;
        rig.host.push_globals();
    }
};

struct Peaks {
    float bus[3] = {};
};

// The loudest each bus was fed from `from` to `to` seconds after PLAY. `muteAt` >= 0 presses MUTE then.
static Peaks play(const Project& p, double from, double to, double muteAt = -1.0) {
    Live live(p);
    live.rig.host.play_song(0);
    Peaks peaks;
    for (int n = 0;; ++n) {
        const double t = static_cast<double>(n) * BLOCK / AudioEngine::SAMPLE_RATE;
        if (t >= to) break;
        if (muteAt >= 0 && t >= muteAt) {
            live.mute(true);
            muteAt = -1.0;
        }
        live.block();
        if (t >= from)
            for (int b = 0; b < 3; ++b) peaks.bus[b] = std::max(peaks.bus[b], live.input(BUSES[b]));
    }
    return peaks;
}

static int g_failures = 0;

static void report(const char* kind, const char* what, const Peaks& p, bool wantSound) {
    bool ok = true;
    for (float v : p.bus) ok = ok && (wantSound ? v > 1e-4f : v == 0.0f);
    std::printf("%-9s %-34s REV %.6f  DEL %.6f  BUS3 %.6f  %s\n", kind, what, p.bus[0], p.bus[1], p.bus[2],
                ok ? "ok" : "FAIL");
    if (!ok) ++g_failures;
}

static void test_mute() {
    constexpr double MUTE_AT = 0.05;
    constexpr double CLOSED  = MUTE_AT + 0.02;   // the gate takes 256 frames
    for (InstrumentType type : KINDS) {
        const char* kind = kind_name(type);
        const Project p = song(type);
        report(kind, "playing", play(p, 0.0, 3.5), true);
        report(kind, "playing, after the mute point", play(p, CLOSED, 0.2), true);
        Project muted = p;
        muted.tracks[0].mute = true;
        report(kind, "muted before the note", play(muted, 0.0, 3.5), false);
        report(kind, "muted while the note sounds", play(p, CLOSED, 3.5, MUTE_AT), false);
    }
}

// Every sample every bus was fed, `seconds` from PLAY.
static std::vector<float> feed(const Project& p, double seconds) {
    Live live(p);
    live.rig.host.play_song(0);
    std::vector<float> out;
    for (int n = 0; static_cast<double>(n) * BLOCK < seconds * AudioEngine::SAMPLE_RATE; ++n) {
        live.block();
        for (int bus : BUSES)
            for (int c = 0; c < 2; ++c) {
                const float* in = live.rig.engine->busInput(bus, c);
                out.insert(out.end(), in, in + BLOCK);
            }
    }
    return out;
}

static float loudest(const std::vector<float>& v) {
    float peak = 0.0f;
    for (float x : v) peak = std::max(peak, std::fabs(x));
    return peak;
}

// The largest |a - b × gain|, in parts of b's peak.
static float off_by(const std::vector<float>& a, const std::vector<float>& b, float gain) {
    CHECK(a.size() == b.size() && loudest(b) > 1e-3f);
    float worst = 0.0f;
    for (size_t i = 0; i < a.size(); ++i) worst = std::max(worst, std::fabs(a[i] - b[i] * gain));
    return worst / loudest(b);
}

static void expect(const char* kind, const char* what, bool ok, float value) {
    std::printf("%-9s %-44s %.9f  %s\n", kind, what, value, ok ? "ok" : "FAIL");
    if (!ok) ++g_failures;
}

static Project track1(Project p, bool post, int volume) {
    set_track_send_post(p, 0, post);
    p.tracks[0].volume = volume;
    return p;
}

static void test_tap() {
    constexpr double SECONDS = 1.3;   // two notes
    for (InstrumentType type : KINDS) {
        const char* kind = kind_name(type);
        const Project p = song(type);
        feed(p, SECONDS);   // a process's first MONO or SoundFont note differs from its later ones
        const std::vector<float> pre = feed(p, SECONDS);
        expect(kind, "two runs are the same samples", feed(p, SECONDS) == pre, loudest(pre));
        float d = off_by(feed(track1(p, false, 0x40), SECONDS), pre, 1.0f);
        expect(kind, "PRE, volume 40: as volume FF", d == 0.0f, d);
        d = off_by(feed(track1(p, false, 0x00), SECONDS), pre, 1.0f);
        expect(kind, "PRE, volume 00: as volume FF", d == 0.0f, d);
        d = off_by(feed(track1(p, true, 0xFF), SECONDS), pre, 1.0f);
        expect(kind, "POST, volume FF: as PRE", d == 0.0f, d);
        d = off_by(feed(track1(p, true, 0x80), SECONDS), pre, hex_to_float(0x80));
        expect(kind, "POST, volume 80: PRE times 80/FF", d < 1e-5f, d);
        d = loudest(feed(track1(p, true, 0x00), SECONDS));
        expect(kind, "POST, volume 00: nothing", d == 0.0f, d);
        Project muted = track1(p, true, 0xFF);
        muted.tracks[0].mute = true;
        d = loudest(feed(muted, SECONDS));
        expect(kind, "POST, muted: nothing", d == 0.0f, d);

        // VTR 00 on the second note's step: the song's own fader moves, and the note it cuts keeps the old one.
        Project vtr = track1(p, true, 0xFF);
        fx_slot_ref(vtr.phrases[0].steps[4], 1) = FxSlot{FX_VTR, 0x00};
        report(kind, "POST, after VTR 00", play(vtr, 1.05, 2.5), false);
        set_track_send_post(vtr, 0, false);
        report(kind, "PRE, after VTR 00", play(vtr, 1.05, 2.5), true);
    }
}

// A fader move on a POST track, and PRE ↔ POST itself, glide over one block: no step.
static void test_glide() {
    const Project p = song(InstrumentType::SAMPLER);
    for (int which = 0; which < 2; ++which) {
        Live live(track1(p, which == 0, which == 0 ? 0xFF : 0x00));
        live.rig.host.play_song(0);
        for (int i = 0; i < 40; ++i) live.block();
        const float before = live.input(BUS_REV);
        Project& edit = live.rig.host.edit_project();
        if (which == 0) edit.tracks[0].volume = 0x00;          // the fader, on a POST track
        else            set_track_send_post(edit, 0, true);    // PRE → POST under a fader at 00
        live.rig.host.push_globals();
        live.block();
        const float* in = live.rig.engine->busInput(BUS_REV, 0);
        float head = 0.0f, tail = 0.0f, step = 0.0f;
        for (int i = 0; i < BLOCK; ++i) {
            if (i < 64) head = std::max(head, std::fabs(in[i]));
            if (i >= BLOCK - 4) tail = std::max(tail, std::fabs(in[i]));
            if (i) step = std::max(step, std::fabs(in[i] - in[i - 1]));
        }
        const char* what = which == 0 ? "fader FF to 00" : "PRE to POST at 00";
        expect(what, "starts loud", head > 0.5f * before, head);
        expect(what, "ends silent", tail < 0.05f * before, tail);
        expect(what, "no step (a 220 Hz sine moves 0.03 a sample)", step < 0.05f * before, step);
        live.block();
        expect(what, "then nothing", live.input(BUS_REV) == 0.0f, live.input(BUS_REV));
    }
}

// An audition borrows its track's fader, and with it POST.
static void test_preview() {
    float fed[2];
    for (int post = 0; post < 2; ++post) {
        Live live(track1(song(InstrumentType::SAMPLER), post != 0, 0x80));
        live.rig.host.set_preview_track(0);
        live.rig.host.preview_instrument(0);
        fed[post] = 0.0f;
        for (int i = 0; i < 40; ++i) {
            live.block();
            fed[post] = std::max(fed[post], live.input(BUS_REV));
        }
    }
    const float ratio = fed[1] / fed[0];
    expect("preview", "POST / PRE at volume 80", std::fabs(ratio - hex_to_float(0x80)) < 0.002f, ratio);
}

// The export's reverb and delay stems (the added bus has no stem).
static void test_export() {
    const Project p = song(InstrumentType::MONO);
    for (int mode : {9, 10}) {
        Rig rig;
        const std::string pre = rig.render(p, mode);
        CHECK(audible(pre));
        expect("export", "PRE, volume 40: the same bytes", rig.render(track1(p, false, 0x40), mode) == pre, mode);
        expect("export", "POST, volume FF: the same bytes", rig.render(track1(p, true, 0xFF), mode) == pre, mode);
        expect("export", "POST, volume 00: silent", !audible(rig.render(track1(p, true, 0x00), mode)), mode);
    }
}

static void test_file() {
    Project fresh;
    new_project(fresh);
    for (int t = 0; t < 8; ++t) CHECK(track_send_post(fresh, t));   // a new song is POST on every track

    Project plain = make_default_project();
    for (Track& t : plain.tracks) t.sendPost = false;
    const std::string before = serialize_project(plain);
    CHECK(before.find("sendPost") == std::string::npos);   // PRE writes nothing: an old song keeps its bytes

    Rig old;   // a file without the key, a short track list, and no track list are all PRE
    for (const char* file : {"{}", "{\"tracks\":[]}", "{\"tracks\":[{\"id\":0}]}"}) {
        CHECK(old.host.push_project(file));
        for (int t = 0; t < 8; ++t) CHECK(!track_send_post(old.host.project(), t));
    }

    Project p = plain;
    CHECK(!track_send_post(p, 0));
    set_track_send_post(p, 2, true);
    set_track_send_post(p, -1, true);   // no such track: nothing happens
    set_track_send_post(p, 8, true);
    CHECK(track_send_post(p, 2) && !track_send_post(p, 1) && !track_send_post(p, -1) && !track_send_post(p, 8));
    const std::string saved = serialize_project(p);
    CHECK(saved.find("\"sendPost\":true") != std::string::npos);

    Rig rig;
    CHECK(rig.host.push_project(saved));
    for (int t = 0; t < 8; ++t) CHECK(track_send_post(rig.host.project(), t) == (t == 2));
    CHECK(serialize_project(rig.host.project()) == saved);
    CHECK(rig.host.push_project(before));   // and loading a file without the key is PRE again
    for (int t = 0; t < 8; ++t) CHECK(!track_send_post(rig.host.project(), t));
    std::printf("save and load ok\n");
}

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: send_test <sounds folder>\n");
        return 2;
    }
    g_sounds = argv[1];
    test_mute();
    test_tap();
    test_glide();
    test_preview();
    test_export();
    test_file();
    if (g_failures) {
        std::printf("%d FAILED\n", g_failures);
        return 1;
    }
    std::printf("send_test: all passed\n");
    return 0;
}
