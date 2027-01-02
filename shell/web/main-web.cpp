// The browser entry point: main.cpp without the command line, the signals, the log tee and MIDI.
// The rest is app.cpp. Files live under /pt, which pre.js keeps in IndexedDB.

// <cmath> before <SDL.h> — see sdl-audio-engine.h.
#include <cmath>

#define SDL_MAIN_HANDLED
#include <SDL.h>
#include <emscripten/emscripten.h>

#include "audio-engine.h"
#include "ui/perf_log.h"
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

// A take or a render, out of the page's files and into the browser's downloads.
EM_JS(void, ptweb_download, (const char* path), {
    const file = UTF8ToString(path);
    const link = document.createElement('a');
    link.href = URL.createObjectURL(new Blob([FS.readFile(file)],
        {type: file.endsWith('.mp3') ? 'audio/mpeg' : 'audio/wav'}));
    link.download = file.slice(file.lastIndexOf('/') + 1);
    link.click();
    setTimeout(() => URL.revokeObjectURL(link.href), 60000);
});

// The performance log's POST (ui/perf_log.h). text/plain keeps it a request the browser sends without
// asking first; the server must still answer with CORS headers, or the batch counts as not sent.
EM_JS(void, ptweb_perf_post, (const char* url, const char* body), {
    Module['ptPerf'] = 0;
    try {
        fetch(UTF8ToString(url), {
            method: 'POST', body: UTF8ToString(body), headers: {'Content-Type': 'text/plain'},
            credentials: 'omit', referrerPolicy: 'no-referrer', signal: AbortSignal.timeout ? AbortSignal.timeout(20000) : undefined
        }).then(function (r) { Module['ptPerf'] = r.ok ? 1 : -1; }, function () { Module['ptPerf'] = -1; });
    } catch (e) {
        Module['ptPerf'] = -1;
    }
});
EM_JS(int, ptweb_perf_result, (), { return Module['ptPerf'] | 0; });

// The kind of system only: the browser's full name says more than the log needs.
EM_JS(int, ptweb_system, (), {
    var a = navigator.userAgent;
    var all = [/Android/, /iPhone/, /iPad/, /Windows/, /Macintosh/, /Linux/];
    for (var i = 0; i < all.length; i++)
        if (all[i].test(a)) return i;
    return -1;
});

namespace {

constexpr const char* kAppRoot = "/pt/PocketTracker";

ptshell::MediaRequest g_mediaRequest = ptshell::MediaRequest::NONE;

void push_app_event(Uint32 type) {
    SDL_Event e{};
    e.type = type;
    SDL_PushEvent(&e);
}

class WebPerfSender : public ui::PerfSender {
  public:
    void post(const std::string& url, const std::string& body) override {
        ptweb_perf_post(url.c_str(), body.c_str());
    }
    int result() override { return ptweb_perf_result(); }
};

}  // namespace

extern "C" {

// The page calls these as it is hidden and shown. Hiding is the browser's "the app may be killed":
// app.cpp's background watcher writes the autosave and settings at once. A playing song goes on.
EMSCRIPTEN_KEEPALIVE void ptweb_hide() { push_app_event(SDL_APP_WILLENTERBACKGROUND); }
EMSCRIPTEN_KEEPALIVE void ptweb_show() { push_app_event(SDL_APP_DIDENTERFOREGROUND); }
// The browser's media control (media.js): true = play, false = stop.
EMSCRIPTEN_KEEPALIVE void ptweb_media(int play) {
    g_mediaRequest = play ? ptshell::MediaRequest::PLAY : ptshell::MediaRequest::STOP;
}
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

    // No threads: the frame loop releases the MIDI queue (there is no MIDI port here).
    setenv("POCKETTRACKER_MIDI_SENDER", "0", 1);

    SDL_SetMainReady();
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER) != 0) {
        std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }

    auto engine = std::make_unique<AudioEngine>();

    SdlAudioEngine audio(engine.get());
    // The audio callback shares the browser's main thread with drawing: a larger buffer.
    audio.set_auto_frames(2048);
    const bool audioOpen = audio.openStream();
    if (!audioOpen) std::printf("audio:   NO OUTPUT DEVICE - starting silent\n");

    ui::StdFileSystem filesystem(kAppRoot);

    ptshell::AppConfig cfg;
    cfg.engine     = engine.get();
    cfg.audio      = &audio;
    cfg.audioOpen  = audioOpen;
    cfg.appRoot    = kAppRoot;
    cfg.filesystem = &filesystem;
    cfg.shareFiles = [](const std::vector<std::string>& paths) {
        for (const std::string& path : paths) ptweb_download(path.c_str());
    };
    cfg.factorySoundsDir = "/factory-sounds";   // preloaded by web.cmake

    WebPerfSender perfSender;
    const char* systems[] = {"Android", "iPhone", "iPad", "Windows", "Mac", "Linux"};
    const int   system    = ptweb_system();
    cfg.perfSender   = &perfSender;
    cfg.perfPath     = std::string(kAppRoot) + "/perf-log.jsonl";
    cfg.perfPlatform = "web";
    cfg.perfDevice   = system >= 0 ? systems[system] : "";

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
    // The song is the browser's media from START to STOP (media.js).
    cfg.background.publishPlaying = [](bool playing) { EM_ASM({ window.ptPlaying($0); }, playing ? 1 : 0); };
    cfg.background.takeRequest    = [] {
        const ptshell::MediaRequest r = g_mediaRequest;
        g_mediaRequest = ptshell::MediaRequest::NONE;
        return r;
    };

    // The page draws the faders: what each moves, its value, and where to pick it up.
    cfg.showFader = [](int fader, const pt::ui::SliderFace& f) {
        EM_ASM({ window.ptFader($0, $1, UTF8ToString($2), UTF8ToString($3), $4); }, fader, f.mapped ? 1 : 0,
               f.name.c_str(), f.value.c_str(), f.pickup);
    };

    const int rc = ptshell::run(cfg);

    SDL_Quit();
    return rc;
}
