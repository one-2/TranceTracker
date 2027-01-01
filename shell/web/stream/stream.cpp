// The stream page's program (docs/STREAM.md): trance-radio's generator plays, and the tracker's own UI
// code draws its project. No SDL, no dispatcher, no files: there is nothing that input could reach.
#include <cmath>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#include <malloc.h>
#define STREAM_EXPORT extern "C" EMSCRIPTEN_KEEPALIVE
#else
#define STREAM_EXPORT extern "C"
#endif

#include "core/radio.h"
#include "songcore/project_io.h"
#include "ui/canvas.h"
#include "ui/engine_feed.h"
#include "ui/layout.h"

namespace ui = pt::ui;

namespace {

// Radio keeps its host and engine private, and trance-radio is used as it is. An explicit template
// instantiation may name a private member: standard C++, no patch.
template <class Tag, typename Tag::type Member>
struct Expose {
    friend typename Tag::type reach(Tag) { return Member; }
};
struct HostOf {
    using type = std::unique_ptr<songcore::SongcoreHost> radio::Radio::*;
    friend type reach(HostOf);
};
struct EngineOf {
    using type = std::unique_ptr<AudioEngine> radio::Radio::*;
    friend type reach(EngineOf);
};
template struct Expose<HostOf, &radio::Radio::host_>;
template struct Expose<EngineOf, &radio::Radio::engine_>;

constexpr int FRAMES          = 8 * radio::BLOCK;   // 2048: the page's buffer
constexpr int UNITS_PER_STYLE = 8;                  // 64 bars, about 2 minutes
constexpr int VIEW_SECONDS    = 12;

constexpr ui::ScreenType VIEWS[] = {ui::ScreenType::SONG, ui::ScreenType::PHRASE, ui::ScreenType::MIXER,
                                    ui::ScreenType::INSTRUMENT};
constexpr int VIEW_COUNT = static_cast<int>(sizeof(VIEWS) / sizeof(VIEWS[0]));

struct Stream {
    std::unique_ptr<radio::Radio> radio;
    ui::AppState                  state;
    ui::TrackerLayout             layout;
    ui::EngineFeed                feed;
    ui::Canvas                    canvas;
    uint64_t                      frames     = 0;   // rendered: the views' clock
    uint64_t                      styleSince = 0;
    int                           style      = 0;
    int                           view       = -1;
    int                           visit      = 0;   // counts view changes
    int                           track      = 0;   // the track that PHRASE and INSTRUMENT follow
};

std::unique_ptr<Stream> g;
float                   g_audio[FRAMES * 2];
uint8_t                 g_rgba[ui::DESIGN_W * ui::DESIGN_H * 4];
std::string             g_reply;

songcore::SongcoreHost& host() { return *((*g->radio).*reach(HostOf{})); }
AudioEngine&            engine() { return *((*g->radio).*reach(EngineOf{})); }

// The next track, after the last one followed, that plays notes now. The last one when none does.
int next_track() {
    const songcore::Project& p = host().project();
    for (int i = 1; i <= radio::TRACKS; ++i) {
        const int t  = (g->track + i) % radio::TRACKS;
        const int id = host().playheads(t).phraseId;
        if (id < 0) continue;
        for (const songcore::PhraseStep& s : p.phrases[static_cast<size_t>(id)].steps)
            if (songcore::step_has_note(s)) return t;
    }
    return g->track;
}

// Puts the screen's pointers on what `track` plays.
void follow() {
    ui::AppState&                    s = g->state;
    const songcore::PlaybackPosition p = host().playheads(g->track);
    // The SONG cursor's columns are 1-8 for tracks 0-7.
    s.songCursor.column = g->track + 1;
    if (p.songRow >= 0) {
        s.songCursor.row = p.songRow;
        ui::scroll_song_to_row(s, p.songRow);
    }
    if (p.chainId >= 0) s.currentChain = p.chainId;
    if (p.chainRow >= 0) s.chainCursor.row = p.chainRow;
    if (p.phraseId < 0) return;
    s.currentPhrase = p.phraseId;
    for (const songcore::PhraseStep& step : host().project().phrases[static_cast<size_t>(p.phraseId)].steps)
        if (songcore::step_has_note(step)) {
            s.currentInstrument = step.instrument;
            break;
        }
}

}  // namespace

// Returns the frames of one stream_render(), or 0 when a built-in profile is wrong.
STREAM_EXPORT int stream_start(unsigned seed) {
    std::string error;
    if (!radio::check_profiles(error)) {
        std::fprintf(stderr, "%s\n", error.c_str());
        return 0;
    }
    g        = std::make_unique<Stream>();
    g->style = static_cast<int>(seed % radio::profiles().size());
    g->radio = std::make_unique<radio::Radio>(seed, "/", g->style);
    g->state.project = &host().edit_project();
    g->state.octaTracks = (1 << radio::TRACKS) - 1;   // the radio rewrites its song while it plays
    return FRAMES;
}

// The next FRAMES of interleaved stereo float at 48 kHz. Changes the style every UNITS_PER_STYLE units.
STREAM_EXPORT float* stream_render() {
    g->radio->render(g_audio, FRAMES);
    g->frames += FRAMES;
    if (g->radio->units_started() >= g->styleSince + UNITS_PER_STYLE) {
        g->styleSince = g->radio->units_started();
        g->style      = (g->style + 1) % static_cast<int>(radio::profiles().size());
        g->radio->command("{\"cmd\":\"set_profile\",\"name\":\"" +
                          radio::profiles()[static_cast<size_t>(g->style)].name + "\"}");
    }
    return g_audio;
}

// The tracker's screen now, as 640×480 RGBA.
STREAM_EXPORT uint8_t* stream_draw(double nowMs) {
    ui::AppState&         s    = g->state;
    songcore::SongcoreHost& h  = host();
    const long long       now  = static_cast<long long>(nowMs);
    const uint64_t        turn = g->frames / (static_cast<uint64_t>(VIEW_SECONDS) * radio::RATE);
    const int             view = static_cast<int>(turn % VIEW_COUNT);
    if (view != g->view) {
        g->view         = view;
        s.currentScreen = VIEWS[view];
        if (VIEWS[view] == ui::ScreenType::PHRASE) g->track = next_track();
        ++g->visit;
    }

    // As app.cpp's draw_frame.
    s.isPlaying = h.is_playing();
    for (int t = 0; t < radio::TRACKS; ++t) {
        const songcore::PlaybackPosition p = h.playheads(t);
        s.playheads[t] = {p.songRow, p.chainId, p.chainRow, p.phraseId, p.phraseStep, p.laneCount};
    }
    s.blinkPhaseMs = static_cast<int>(now % 1000);
    s.trackMask    = h.track_mask();
    follow();
    g->feed.poll(engine(), h, s, now);
    g->canvas.begin_frame(now);
    g->layout.draw(g->canvas, s);

    const uint32_t* px = g->canvas.pixels();
    for (int i = 0; i < ui::DESIGN_W * ui::DESIGN_H; ++i) {
        g_rgba[i * 4]     = static_cast<uint8_t>(px[i] >> 16);
        g_rgba[i * 4 + 1] = static_cast<uint8_t>(px[i] >> 8);
        g_rgba[i * 4 + 2] = static_cast<uint8_t>(px[i]);
        g_rgba[i * 4 + 3] = 0xFF;
    }
    return g_rgba;
}

// trance-radio's state (style, section, bar, units_started) as JSON.
STREAM_EXPORT const char* stream_state() {
    g_reply = g->radio->state_json();
    return g_reply.c_str();
}

// For the test. The view on screen, a hash of the project as a .ptp, and the heap bytes in use.
STREAM_EXPORT int stream_view() { return g->view; }

STREAM_EXPORT unsigned stream_project_hash() {
    uint32_t h = 2166136261u;   // FNV-1a
    for (const char c : songcore::serialize_project(host().project()))
        h = (h ^ static_cast<uint8_t>(c)) * 16777619u;
    return h;
}

#ifdef __EMSCRIPTEN__
STREAM_EXPORT unsigned stream_heap_used() { return static_cast<unsigned>(mallinfo().uordblks); }
int main() { return 0; }
#endif
