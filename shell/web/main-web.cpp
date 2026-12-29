// The browser entry point: main.cpp without the command line, the signals, the log tee and MIDI.
// The rest is app.cpp. Files live under /pt, which pre.js keeps in IndexedDB.

// <cmath> before <SDL.h> — see sdl-audio-engine.h.
#include <cmath>

#define SDL_MAIN_HANDLED
#include <SDL.h>
#include <emscripten/emscripten.h>

#include "audio-engine.h"
#include "ui/platform_caps.h"
#include "ui/std_filesystem.h"

#include "app.h"
#include "sdl/sdl-audio-engine.h"

#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>

namespace ui = pt::ui;

namespace {

constexpr const char* kAppRoot = "/pt/PocketTracker";

void push_app_event(Uint32 type) {
    SDL_Event e{};
    e.type = type;
    SDL_PushEvent(&e);
}

}  // namespace

extern "C" {

// The page calls these as it is hidden and shown. Hiding is the browser's "the app may be killed":
// app.cpp's background watcher stops the song and writes the autosave and settings at once.
EMSCRIPTEN_KEEPALIVE void ptweb_hide() { push_app_event(SDL_APP_WILLENTERBACKGROUND); }
EMSCRIPTEN_KEEPALIVE void ptweb_show() { push_app_event(SDL_APP_DIDENTERFOREGROUND); }

}  // extern "C"

int main(int, char**) {
    std::setvbuf(stdout, nullptr, _IOLBF, 0);

    // The audio callback shares the browser's main thread with drawing: a larger buffer.
    setenv("POCKETTRACKER_AUDIO_FRAMES", "2048", 0);
    // No threads: the frame loop releases the MIDI queue (there is no MIDI port here).
    setenv("POCKETTRACKER_MIDI_SENDER", "0", 1);

    SDL_SetMainReady();
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER) != 0) {
        std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }

    auto engine = std::make_unique<AudioEngine>();

    SdlAudioEngine audio(engine.get());
    const bool audioOpen = audio.openStream();
    if (!audioOpen) std::printf("audio:   NO OUTPUT DEVICE - starting silent\n");

    ui::StdFileSystem filesystem(kAppRoot);

    ptshell::AppConfig cfg;
    cfg.engine     = engine.get();
    cfg.audio      = &audio;
    cfg.audioOpen  = audioOpen;
    cfg.appRoot    = kAppRoot;
    cfg.filesystem = &filesystem;

    // The demo song: copied in when absent, then opened from the user's copy.
    const std::string demo = filesystem.projects_directory() + "/DEMO.ptp";
    std::string       seed;
    if (!filesystem.file_exists(demo) && filesystem.read_file("/demo.ptp", seed))
        filesystem.write_file(demo, seed);
    if (filesystem.read_file(demo, cfg.projectBlob)) cfg.projectPath = demo;
    cfg.mediaBaseDir = filesystem.projects_directory();

    cfg.caps         = ui::PlatformCaps::sdl(/*debug_build=*/false);
    cfg.caps.midi    = false;   // no backend in this build
    cfg.caps.appExit = false;   // a page has no launcher to return to

    const int rc = ptshell::run(cfg);

    SDL_Quit();
    return rc;
}
