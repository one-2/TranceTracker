// octa_test <demo.ptp> <sounds dir> [screenshot dir] — TOP PANEL OCTA: one scope for each track with notes
// in the song, in place before the song plays and while it plays; a preview moves none of them.
#include "common.h"

#include "songcore/project_ops.h"
#include "ui/canvas.h"
#include "ui/engine_feed.h"
#include "ui/layout.h"

using namespace songcore;
namespace ui = pt::ui;

namespace {

ui::TrackerLayout g_layout;
ui::Canvas        g_canvas;

std::vector<uint32_t> draw(const ui::AppState& s) {
    g_canvas.begin_frame(0);
    g_layout.draw(g_canvas, s);
    return std::vector<uint32_t>(g_canvas.pixels(), g_canvas.pixels() + ui::DESIGN_W * ui::DESIGN_H);
}

// The top panel's pixels alone.
std::vector<uint32_t> strip(const ui::AppState& s) {
    const std::vector<uint32_t> all = draw(s);
    std::vector<uint32_t> out;
    for (int y = ui::SCREEN_SPACER; y < ui::SCREEN_SPACER + ui::OscilloscopeModule::HEIGHT; ++y)
        for (int x = ui::SIDE_SPACER; x < ui::SIDE_SPACER + ui::OscilloscopeModule::WIDTH; ++x)
            out.push_back(all[static_cast<size_t>(y * ui::DESIGN_W + x)]);
    return out;
}

// The lanes a strip of silent scopes shows: the runs of lane colour along its top line.
int lanes(const ui::AppState& s) {
    const std::vector<uint32_t> px = strip(s);
    int n = 0;
    for (int x = 0; x < ui::OscilloscopeModule::WIDTH; ++x)
        if (px[static_cast<size_t>(x)] == s.theme.vizBackground &&
            (x == 0 || px[static_cast<size_t>(x - 1)] != s.theme.vizBackground))
            ++n;
    return n;
}

void place(Project& p, int track, int row, int id, const PhraseStep& step) {
    std::vector<int>& refs = p.tracks[static_cast<size_t>(track)].chainRefs;
    if (static_cast<int>(refs.size()) <= row) refs.resize(static_cast<size_t>(row) + 1, -1);
    refs[static_cast<size_t>(row)] = id;
    p.chains[static_cast<size_t>(id)].phraseRefs[0] = id;
    p.phrases[static_cast<size_t>(id)].steps[3] = step;
}

void screenshot(const std::string& dir, const char* name, const ui::AppState& s) {
    if (dir.empty()) return;
    std::ofstream f(dir + "/" + name + ".ppm", std::ios::binary);
    f << "P6\n" << ui::DESIGN_W << " " << ui::DESIGN_H << "\n255\n";
    for (const uint32_t c : draw(s)) {
        const char rgb[3] = {static_cast<char>(c >> 16), static_cast<char>(c >> 8), static_cast<char>(c)};
        f.write(rgb, 3);
    }
}

void which_tracks() {
    Project p = make_default_project();
    CHECK(song_note_tracks(p) == 0);

    PhraseStep note;
    note.note = Note::C4();
    place(p, 5, 40, 2, note);   // far down the song: still there from the start
    place(p, 0, 0, 1, note);
    CHECK(song_note_tracks(p) == ((1 << 0) | (1 << 5)));

    PhraseStep off;
    off.note = Note::OFF();
    place(p, 2, 0, 3, off);     // lets go of nothing: no notes
    CHECK(song_note_tracks(p) == ((1 << 0) | (1 << 5)));

    PhraseStep hit;
    hit.hits = 1;               // BOOM: drums beside no note
    place(p, 6, 0, 4, hit);
    CHECK(song_note_tracks(p) == ((1 << 0) | (1 << 5) | (1 << 6)));

    p.phrases[9].steps[0].note = Note::C4();   // in no chain of the song
    p.tracks[3].mute = true;
    CHECK(song_note_tracks(p) == ((1 << 0) | (1 << 5) | (1 << 6)));
    place(p, 3, 0, 5, note);    // muted still counts: unmuting moves nothing
    CHECK(song_note_tracks(p) == ((1 << 0) | (1 << 3) | (1 << 5) | (1 << 6)));

    p.phrases[2].steps[3] = PhraseStep();   // the note is deleted while editing
    CHECK(song_note_tracks(p) == ((1 << 0) | (1 << 3) | (1 << 6)));
}

void the_panel() {
    Project p = make_default_project();
    PhraseStep note;
    note.note = Note::C4();
    place(p, 0, 0, 1, note);
    place(p, 2, 0, 2, note);
    place(p, 5, 9, 3, note);

    std::vector<float> waves(ui::TRACK_WAVEFORM_COUNT * ui::WAVEFORM_SIZE, 0.0f);
    ui::AppState s;
    s.project        = &p;
    s.theme          = ui::theme_default();
    s.trackWaveforms = waves.data();
    CHECK(s.theme.visualizerType == ui::VisualizerType::OCTA);
    s.theme.vizBackground = 0xFF102030;   // the default draws the gaps in the lanes' own colour

    const std::vector<uint32_t> stopped = strip(s);
    CHECK(lanes(s) == 3);
    s.isPlaying = true;
    for (int mask : {0x01, 0x05, 0x25, 0x00}) {   // what has played so far
        s.trackMask = mask;
        CHECK(strip(s) == stopped);
    }

    // A preview while stopped draws over the lanes; each lane keeps its place.
    s.isPlaying         = false;
    s.previewLaneActive = true;
    for (int i = 0; i < ui::WAVEFORM_SIZE; ++i)
        waves[static_cast<size_t>(ui::PREVIEW_LANE * ui::WAVEFORM_SIZE + i)] = 0.2f;
    const std::vector<uint32_t> preview = strip(s);
    CHECK(preview != stopped);
    for (size_t i = 0; i < preview.size(); ++i)
        CHECK(preview[i] == stopped[i] || preview[i] == s.theme.vizWave);
    s.isPlaying = true;
    CHECK(strip(s) == stopped);

    // The stream page's fixed set.
    s.previewLaneActive = false;
    s.octaTracks        = 0xFF;
    CHECK(lanes(s) == 8);
    s.octaTracks = 0;

    // A song with no notes: the tracks that play.
    Project empty = make_default_project();
    s.project     = &empty;
    s.trackMask   = 0x03;
    CHECK(lanes(s) == 2);

    // OCTA.F draws all eight, whatever the song holds.
    s.project = &p;
    s.theme.visualizerType = ui::VisualizerType::OCTA_FULL;
    CHECK(lanes(s) == 8);
}

// The demo song before and while it plays, as the app feeds the screen.
void the_demo(const char* demo, const char* sounds, const std::string& shots) {
    Rig rig;
    rig.host.set_app_root(sounds);
    rig.open(demo);
    ui::EngineFeed feed;
    ui::AppState   s;
    s.project       = &rig.host.edit_project();
    s.theme         = ui::theme_default();
    s.currentScreen = ui::ScreenType::SONG;

    long long now = 0;
    feed.poll(*rig.engine, rig.host, s, now += 16);
    CHECK(song_note_tracks(*s.project) == 0xFF);
    ui::AppState marked = s;
    marked.theme.vizBackground = 0xFF102030;
    CHECK(lanes(marked) == 8);
    screenshot(shots, "octa-demo-before", s);

    rig.host.play_song(0);
    float out[2 * 256];
    for (int block = 0; block < 2000; ++block) {   // about 10 s
        rig.host.poll();
        rig.engine->renderOffline(256, out, 48000);
        if (block % 4 == 0) feed.poll(*rig.engine, rig.host, s, now += 21);
    }
    s.isPlaying = rig.host.is_playing();
    s.trackMask = rig.host.track_mask();
    CHECK(s.isPlaying);
    screenshot(shots, "octa-demo-playing", s);
}

}  // namespace

int main(int argc, char** argv) {
    CHECK(argc >= 3);
    which_tracks();
    the_panel();
    the_demo(argv[1], argv[2], argc > 3 ? argv[3] : "");
    std::printf("ok: OCTA draws one scope for each track with notes, before and during play\n");
    return 0;
}
