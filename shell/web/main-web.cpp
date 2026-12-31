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
#include "demo-song.h"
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
// app.cpp's background watcher writes the autosave and settings at once. A playing song goes on.
EMSCRIPTEN_KEEPALIVE void ptweb_hide() { push_app_event(SDL_APP_WILLENTERBACKGROUND); }
EMSCRIPTEN_KEEPALIVE void ptweb_show() { push_app_event(SDL_APP_DIDENTERFOREGROUND); }
// A fader of the page moved: 0..255 from the bottom.
EMSCRIPTEN_KEEPALIVE void ptweb_fader(int fader, int pos) {
    SDL_Event e{};
    e.type       = SDL_USEREVENT;
    e.user.code  = ptshell::FADER_EVENT;
    e.user.data1 = reinterpret_cast<void*>(static_cast<intptr_t>(fader));
    e.user.data2 = reinterpret_cast<void*>(static_cast<intptr_t>(pos));
    SDL_PushEvent(&e);
}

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
    cfg.factorySoundsDir = "/factory-sounds";   // preloaded by web.cmake

    // The demo song (web.cmake preloads it): installed when new, then opened from the user's copy.
    const ptshell::DemoSong demo = ptshell::install_demo_song(filesystem, [&](const std::string&, std::string& bytes) {
        return filesystem.read_file("/demo.ptp", bytes);
    });
    if (demo.fresh) ptshell::demo_keep_unsaved(filesystem);
    if (filesystem.read_file(demo.path, cfg.projectBlob)) cfg.projectPath = demo.path;
    cfg.mediaBaseDir = filesystem.projects_directory();

    cfg.caps         = ui::PlatformCaps::sdl(/*debug_build=*/false);
    cfg.caps.midi    = false;   // no backend in this build
    cfg.caps.appExit = false;   // a page has no launcher to return to

    // A hidden tab keeps its audio, so the song goes on. The browser slows its timers to about 1 s.
    cfg.background.serviceStarted = [] { return true; };
    cfg.background.aheadMs        = 2000;

    // The page draws the faders: what each moves, its value, and where to pick it up.
    cfg.showFader = [](int fader, const pt::ui::SliderFace& f) {
        EM_ASM({ window.ptFader($0, $1, UTF8ToString($2), UTF8ToString($3), $4); }, fader, f.mapped ? 1 : 0,
               f.name.c_str(), f.value.c_str(), f.pickup);
    };

    const int rc = ptshell::run(cfg);

    SDL_Quit();
    return rc;
}
