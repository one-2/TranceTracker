// buffer_test [out_dir] — SETTINGS > BUFFER without a sound device: the SDL backend on SDL's dummy
// audio driver, the fall back to AUTO, settings.json, and the row. With `out_dir`, PPM pictures of it.
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>

#include "audio-buffer.h"
#include "common.h"
#include "sdl/sdl-audio-engine.h"
#include "ui/dispatch/dispatch_common.h"
#include "ui/layout.h"
#include "ui/settings_store.h"
#include "ui/std_filesystem.h"

using namespace pt::ui;
using ptshell::BufferOpen;

// A backend that takes no size but the ones it is told to.
struct Fake : AudioBackend {
    int  asked = 0, refuse = -1, opens = 0;
    bool device = true, settable = true;
    bool openStream() override { ++opens; return device && asked != refuse; }
    void closeStream() override {}
    void resumeStream() override {}
    void setPaused(bool) override {}
    int  sampleRate() const override { return 48000; }
    OutputLatency outputLatency() const override { return {asked ? asked : 512, false}; }
    bool bufferSettable() const override { return settable; }
    void setBufferFrames(int frames) override { asked = frames; }
    int  bufferFrames() const override { return asked ? asked : 512; }
};

static void fall_back() {
    Fake f;
    int  frames = 256;
    CHECK(ptshell::open_with_buffer(f, frames) == BufferOpen::OK && frames == 256 && f.asked == 256);
    CHECK(ptshell::buffer_text(f, frames) == "5 MS");
    CHECK(ptshell::buffer_text(f, 128) == "256 5 MS");
    f.refuse = 128;
    frames   = 128;
    CHECK(ptshell::open_with_buffer(f, frames) == BufferOpen::REFUSED && frames == 0 && f.asked == 0);
    CHECK(ptshell::buffer_text(f, frames) == "512 11 MS");
    // No device at all: nothing was refused, and the choice stands.
    f.device = false;
    frames   = 1024;
    CHECK(ptshell::open_with_buffer(f, frames) == BufferOpen::FAILED && frames == 1024);
    // Where the size cannot be set (ASIO), a failed open is one try.
    f.settable = false;
    f.opens    = 0;
    CHECK(ptshell::open_with_buffer(f, frames) == BufferOpen::FAILED && frames == 1024 && f.opens == 1);
}

static void sdl_backend() {
    auto           engine = std::make_unique<AudioEngine>();
    SdlAudioEngine audio(engine.get());
    CHECK(audio.bufferSettable());

    int frames = 0;
    CHECK(ptshell::open_with_buffer(audio, frames) == BufferOpen::OK);
    CHECK(audio.bufferFrames() == 512);   // AUTO
    for (const int size : AUDIO_BUFFER_SIZES) {
        if (size == 0) continue;
        audio.closeStream();
        frames = size;
        CHECK(ptshell::open_with_buffer(audio, frames) == BufferOpen::OK && frames == size);
        CHECK(audio.bufferFrames() == size && audio.outputLatency().frames == size);
        // The engine is the same one and its clock goes on: playback survives the reopen.
        const int64_t before = engine->getCurrentFrame();
        for (int i = 0; i < 100 && engine->getCurrentFrame() < before + 2 * size; ++i) SDL_Delay(10);
        CHECK(engine->getCurrentFrame() >= before + 2 * size);
    }
    // The browser's AUTO.
    audio.closeStream();
    audio.set_auto_frames(2048);
    frames = 0;
    CHECK(ptshell::open_with_buffer(audio, frames) == BufferOpen::OK && audio.bufferFrames() == 2048);
    // The developer override beats the row.
    audio.closeStream();
    SDL_setenv("POCKETTRACKER_AUDIO_FRAMES", "64", 1);
    frames = 1024;
    CHECK(ptshell::open_with_buffer(audio, frames) == BufferOpen::OK && audio.bufferFrames() == 64);
    SDL_setenv("POCKETTRACKER_AUDIO_FRAMES", "", 1);
}

static void saved() {
    StdFileSystem  fs{"buffer_home"};
    const Theme    plain = theme_classic();
    Theme          theme = plain;
    SettingsValues v;
    CHECK(v.audioBuffer == 0);
    v.audioBuffer = 1024;
    CHECK(save_settings(fs, v, theme));
    SettingsValues back;
    CHECK(load_settings(fs, back, theme) && back.audioBuffer == 1024);
    // An old file, and a size the row does not offer, are AUTO.
    for (const char* file : {"{\"metronome\": true}", "{\"audio_buffer\": 300}", "{\"audio_buffer\": 99999}"}) {
        CHECK(fs.write_file(fs.settings_path(), file));
        SettingsValues old;
        CHECK(load_settings(fs, old, theme) && old.audioBuffer == 0);
    }
}

static std::string outDir;

static void row() {
    auto                   engine = std::make_unique<AudioEngine>();
    songcore::SongcoreHost host{engine.get(), AudioEngine::SAMPLE_RATE};
    StdFileSystem          files{"buffer_home"};
    AppState               s;
    s.project = &host.edit_project();
    s.caps    = PlatformCaps::sdl(false);
    CHECK(!settings_row_visible(SettingsRow::BUFFER, s.caps));   // until the backend says it can
    s.caps.audioBuffer = true;
    InputDispatcher d(s, host, files);
    s.currentScreen  = ScreenType::SETTINGS;
    s.settingsCursor = {static_cast<int>(SettingsRow::BUFFER), 1};

    TrackerLayout layout;
    Canvas        canvas;
    const auto shot = [&](const char* name) {
        canvas.begin_frame(0);
        layout.draw(canvas, s);
        if (outDir.empty()) return;
        std::ofstream f(outDir + "/" + name + ".ppm", std::ios::binary);
        f << "P6\n" << DESIGN_W << " " << DESIGN_H << "\n255\n";
        for (int i = 0; i < DESIGN_W * DESIGN_H; ++i) {
            const uint32_t px = canvas.pixels()[i];
            const char rgb[3] = {static_cast<char>(px >> 16), static_cast<char>(px >> 8), static_cast<char>(px)};
            f.write(rgb, 3);
        }
    };
    s.audioBufferText = "512 11 MS";
    shot("settings-buffer-auto");
    s.settings.audioBuffer = 2048;
    s.audioBufferText      = "46 MS";
    shot("settings-buffer-2048");
}

int main(int argc, char** argv) {
    if (argc > 1) outDir = argv[1];
    SDL_setenv("SDL_AUDIODRIVER", "dummy", 1);
    SDL_setenv("POCKETTRACKER_AUDIO_FRAMES", "", 1);
    fall_back();
    sdl_backend();
    saved();
    row();
    std::filesystem::remove_all("buffer_home");
    SDL_Quit();
    std::printf("buffer_test: ok\n");
    return 0;
}
