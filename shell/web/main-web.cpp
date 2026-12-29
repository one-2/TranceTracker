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

// Copies the file at `path` to a free Projects/<name>[-n].ptp. True when `path` may be overwritten or
// deleted: there is no file, it equals `seed`, or the copy is written.
bool keep_copy(ui::FileSystem& fs, const std::string& path, const std::string& name, const std::string& seed) {
    if (!fs.file_exists(path)) return true;
    std::string content;
    if (!fs.read_file(path, content)) return false;
    if (content == seed) return true;
    std::string copy = fs.projects_directory() + "/" + name + ".ptp";
    for (int n = 2; fs.file_exists(copy); ++n)
        copy = fs.projects_directory() + "/" + name + "-" + std::to_string(n) + ".ptp";
    if (!fs.write_file(copy, content)) return false;
    std::printf("demo:    old work kept as %s\n", copy.c_str());
    return true;
}

// The bundled demo, as Projects/DEMO.ptp. When the bundled file changes (the stamp differs), a returning
// visitor gets it too: the old DEMO.ptp and the autosave are kept as other projects, and no recovery
// question stands in front of the new song.
void install_demo(ui::FileSystem& fs, const std::string& demo) {
    const std::string stamp = std::string(kAppRoot) + "/demo.seed";
    std::string       seed, installed;
    if (!fs.read_file("/demo.ptp", seed)) return;
    if (fs.read_file(stamp, installed) && installed == seed && fs.file_exists(demo)) return;

    const std::string autosave = fs.autosave_file_path();
    if (keep_copy(fs, autosave, "RECOVERED", seed) && fs.file_exists(autosave)) fs.delete_path(autosave);
    if (keep_copy(fs, demo, "DEMO-OLD", seed) && fs.write_file(demo, seed) && fs.write_file(stamp, seed))
        std::printf("demo:    new demo installed\n");
}

}  // namespace

extern "C" {

// The page calls these as it is hidden and shown. Hiding is the browser's "the app may be killed":
// app.cpp's background watcher writes the autosave and settings at once. A playing song goes on.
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
    cfg.factorySoundsDir = "/factory-sounds";   // preloaded by web.cmake

    // The demo song: installed when new, then opened from the user's copy.
    const std::string demo = filesystem.projects_directory() + "/DEMO.ptp";
    install_demo(filesystem, demo);
    if (filesystem.read_file(demo, cfg.projectBlob)) cfg.projectPath = demo;
    cfg.mediaBaseDir = filesystem.projects_directory();

    cfg.caps         = ui::PlatformCaps::sdl(/*debug_build=*/false);
    cfg.caps.midi    = false;   // no backend in this build
    cfg.caps.appExit = false;   // a page has no launcher to return to

    // A hidden tab keeps its audio, so the song goes on. The browser slows its timers to about 1 s.
    cfg.background.serviceStarted = [] { return true; };
    cfg.background.aheadMs        = 2000;

    const int rc = ptshell::run(cfg);

    SDL_Quit();
    return rc;
}
