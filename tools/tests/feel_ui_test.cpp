// feel_ui_test [out_dir] — the MIDI FEEL screen by its buttons: every gesture the
// labels and the help name does what they say. With `out_dir`, writes PPM pictures of the screen.
#include <cstring>
#include <memory>

#include "common.h"
#include "ui/dispatch/dispatch_common.h"
#include "ui/layout.h"
#include "ui/modules/midi_feel_editor.h"
#include "ui/std_filesystem.h"

using namespace pt::ui;
using songcore::FeelDevice;
using songcore::Note;

static std::string outDir;

static songcore::Project song() {
    songcore::Project p = songcore::make_default_project();
    const char* names[] = {"KICK", "SNARE", "HAT", "BASS", "STAB"};
    for (int t = 0; t < 5; ++t) {
        p.instruments[static_cast<size_t>(t)].name = names[t];
        for (int s = 0; s < 16; s += (t == 2 ? 2 : 4)) {
            songcore::PhraseStep& st = p.phrases[static_cast<size_t>(t)].steps[static_cast<size_t>(s)];
            st.note = Note::C4();
            st.instrument = t;
        }
        p.chains[static_cast<size_t>(t)].phraseRefs[0] = t;
        songcore::Track& track = p.tracks[static_cast<size_t>(t)];
        if (track.chainRefs.empty()) track.chainRefs.assign(1, -1);
        track.chainRefs[0] = t;
    }
    return p;
}

struct Ui {
    std::unique_ptr<AudioEngine> engine = std::make_unique<AudioEngine>();
    songcore::SongcoreHost       host{engine.get(), AudioEngine::SAMPLE_RATE};
    StdFileSystem                files{"feel_ui_home"};
    AppState                     s;
    std::unique_ptr<InputDispatcher> d;
    TrackerLayout                layout;
    Canvas                       canvas;

    Ui() {
        CHECK(host.push_project(songcore::serialize_project(song())));
        s.project = &host.edit_project();
        s.caps    = PlatformCaps::sdl(false);
        d         = std::make_unique<InputDispatcher>(s, host, files);
    }
    songcore::MidiFeel& feel() { return host.edit_project().midiFeel; }

    void shot(const char* name) {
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
    }
    int row_of(int instrument) {
        const auto& devs = feel().devices;
        for (size_t i = 0; i < devs.size(); ++i)
            if (devs[i].instrument == instrument) return feel_row_of_device(feel(), static_cast<int>(i));
        CHECK(!"not patched");
        return 0;
    }
    int rows() { return static_cast<int>(feel_rows(feel()).size()); }
    std::vector<int> order() {
        std::vector<int> v;
        for (const FeelDevice& dev : feel().devices) v.push_back(dev.output * 100 + dev.instrument);
        return v;
    }
    void to_row(int row) {
        for (int i = 0; i < 40 && s.feelCursor.row != row; ++i) d->on_dpad_down();
        CHECK(s.feelCursor.row == row);
    }
    void to_column(int column) {
        for (int i = 0; i < 4 && s.feelCursor.column > column; ++i) d->on_dpad_left();
        for (int i = 0; i < 4 && s.feelCursor.column < column; ++i) d->on_dpad_right();
        CHECK(s.feelCursor.column == column);
    }
};

int main(int argc, char** argv) {
    if (argc > 1) outDir = argv[1];
    Ui u;

    // The footer says "on time" and "not delayed" only where no delay is on: HUMANISE delays EXTERNAL too.
    {
        songcore::Project p = song();
        p.instruments[0].instrumentType = songcore::InstrumentType::EXTERNAL;
        p.midiFeel.devices.push_back({});
        const auto footer = [&](bool feel, int humanise, int row) {
            p.midiFeel.on = feel;
            p.humanise    = humanise;
            MidiFeelState s{p};
            s.cursorRow    = row;
            s.cursorColumn = FEEL_COL_RESPONSE;
            return midi_feel_footer(s);
        };
        int box = 0;
        while (feel_rows(p.midiFeel)[static_cast<size_t>(box)].kind != FeelRow::Kind::DEVICE) ++box;
        CHECK(footer(false, 0, 0) == "FEEL OFF: NOTES ON TIME");
        CHECK(footer(false, 20, 0) == "FEEL OFF: HUMANISE STILL ON");
        CHECK(footer(true, 0, box) == "EXTERNAL: NOT DELAYED");
        CHECK(footer(true, 20, box) == "EXTERNAL: ONLY HUMANISE");
    }

    // PROJECT > HUMANISE: A+D-PAD steps OFF, 5, 10, 20, 30 MS.
    u.s.currentScreen = ScreenType::PROJECT;
    u.s.projectCursor = {static_cast<int>(ProjectRow::TRANSPOSE), 1};
    u.d->on_dpad_down();
    CHECK(u.s.projectCursor.row == static_cast<int>(ProjectRow::HUMANISE));
    songcore::Project& song = u.host.edit_project();
    CHECK(song.humanise == 0);
    u.shot("project-humanise-off");
    for (int want : {5, 10, 20, 30}) {
        u.d->on_a_right();
        CHECK(song.humanise == want);
    }
    u.d->on_a_right();             // past the end it wraps, as the other values do
    CHECK(song.humanise == 0);
    u.d->on_a_left();
    CHECK(song.humanise == 30);
    u.d->on_a_left();
    CHECK(song.humanise == 20);
    u.d->on_a_up();
    CHECK(song.humanise == 30);
    u.d->on_a_down();
    CHECK(song.humanise == 20);
    CHECK(u.s.project_dirty());
    u.shot("project-humanise-on");
    u.d->on_select();
    u.shot("project-humanise-help");
    u.d->on_help_dismiss();
    for (int i = 0; i < 3; ++i) u.d->on_a_left();
    CHECK(song.humanise == 0);
    CHECK(u.feel() == songcore::MidiFeel{});   // HUMANISE sets no rig

    // PROJECT > MIDI FEEL: A opens the screen, B comes back.
    u.s.currentScreen = ScreenType::PROJECT;
    u.s.projectCursor = {static_cast<int>(ProjectRow::FEEL), 1};
    u.shot("project");
    u.d->on_button_a();
    CHECK(u.s.currentScreen == ScreenType::MIDI_FEEL);
    u.d->on_button_b();
    CHECK(u.s.currentScreen == ScreenType::PROJECT);
    u.d->on_button_a();
    u.shot("feel-empty");
    CHECK(u.feel() == songcore::MidiFeel{});   // opening edits nothing

    // ADD patches the current instrument, else the first free one.
    for (int i = 0; i < 5; ++i) {
        u.to_row(u.rows() - 1);
        u.d->on_button_a();
    }
    CHECK(u.order() == (std::vector<int>{0, 1, 2, 3, 4}));

    // A+RIGHT switches FEEL on; the delays appear.
    u.to_row(0);
    u.to_column(FEEL_COL_ON);
    u.d->on_a_right();
    CHECK(u.feel().on);
    CHECK(u.s.feelStats[0].n == 4 && u.s.feelStats[2].n == 8);
    CHECK(u.s.feelStats[4].mean() > u.s.feelStats[0].mean() + 2.0);   // last on the cable

    // The settings, one A+D-PAD each.
    u.to_column(FEEL_COL_RUNNING);
    u.d->on_a_left();
    CHECK(!u.feel().runningStatus);
    u.d->on_a_right();
    u.to_column(FEEL_COL_SEED);
    u.d->on_a_right();
    u.d->on_a_up();
    CHECK(u.feel().seed == 17);
    u.to_row(1);
    u.to_column(FEEL_COL_JITTER);
    u.d->on_a_up();
    CHECK(u.feel().jitter == 15);
    u.d->on_a_down();
    u.to_column(FEEL_COL_THRU);
    u.d->on_a_right();
    u.d->on_a_up();
    CHECK(u.feel().thru == 104);
    u.d->on_a_down();
    u.d->on_a_left();
    CHECK(u.feel().thru == 3);

    u.to_row(u.row_of(4));
    u.to_column(FEEL_COL_PLUG);
    u.shot("feel-chain");

    // A takes the plug, the D-pad moves it, A drops it.
    u.d->on_button_a();
    CHECK(u.s.feelHeld >= 0);
    for (int i = 0; i < 4; ++i) u.d->on_dpad_up();
    CHECK(u.order() == (std::vector<int>{4, 0, 1, 2, 3}));
    CHECK(u.s.feelStats[0].mean() < u.s.feelStats[1].mean());   // STAB is first now
    u.shot("feel-held");
    u.d->on_button_a();
    CHECK(u.s.feelHeld < 0);
    CHECK(u.order() == (std::vector<int>{4, 0, 1, 2, 3}));

    // Past the end of a socket onto the next; B puts it back.
    u.to_row(u.row_of(3));
    u.d->on_button_a();
    u.d->on_dpad_down();
    CHECK(u.order() == (std::vector<int>{4, 0, 1, 2, 103}));
    u.d->on_dpad_down();
    CHECK(u.order() == (std::vector<int>{4, 0, 1, 2, 203}));
    u.d->on_button_b();
    CHECK(u.s.feelHeld < 0 && u.s.currentScreen == ScreenType::MIDI_FEEL);
    CHECK(u.order() == (std::vector<int>{4, 0, 1, 2, 3}));

    // The D-pad moves BASS and HAT onto socket B.
    u.to_row(u.row_of(3));
    u.d->on_button_a();
    u.d->on_dpad_down();
    u.d->on_button_a();
    u.to_row(u.row_of(2));
    u.d->on_button_a();
    u.d->on_dpad_down();
    u.d->on_button_a();
    CHECK(u.order() == (std::vector<int>{4, 0, 1, 102, 103}));

    // A+D-PAD on a socket's row switches it between a chain and a THRU box.
    int rowB = 0;
    const auto rows = feel_rows(u.feel());
    for (size_t i = 0; i < rows.size(); ++i)
        if (rows[i].kind == FeelRow::Kind::OUTPUT && rows[i].output == 1) rowB = static_cast<int>(i);
    u.to_row(FEEL_LIST_FIRST);
    u.d->on_a_right();
    CHECK(u.feel().parallel[0] && !u.feel().parallel[1]);
    // …and A+LEFT/RIGHT on the socket's row.
    u.to_row(rowB);
    u.d->on_a_right();
    CHECK(u.feel().parallel[1]);
    u.d->on_a_left();
    CHECK(!u.feel().parallel[1]);
    u.shot("feel-parallel-and-series");

    // RESP by 0.1 and 1.0; INSTR steps past patched instruments; A+B removes the box.
    u.to_row(u.row_of(0));
    u.to_column(FEEL_COL_RESPONSE);
    u.d->on_a_right();
    u.d->on_a_up();
    CHECK(u.feel().devices[1].response == 41);
    u.to_column(FEEL_COL_INST);
    u.d->on_a_right();   // 01..04 are patched
    CHECK(u.feel().devices[1].instrument == 5);
    u.d->on_a_left();
    CHECK(u.feel().devices[1].instrument == 0);
    u.d->on_a_b();
    CHECK(u.order() == (std::vector<int>{4, 1, 102, 103}));

    // START plays from 00 and stops.
    u.d->on_start();
    CHECK(u.host.is_playing());
    for (int i = 0; i < 4; ++i) u.host.poll();
    u.d->on_start();
    CHECK(!u.host.is_playing());

    // The guide and SELECT's page for a cell.
    u.to_row(u.row_of(1));
    u.to_column(FEEL_COL_PLUG);
    u.d->on_select();
    u.shot("feel-help-cable");
    u.d->on_help_dismiss();

    // A full rig: eight boxes, no ADD row.
    u.feel().devices.clear();
    for (int i = 0; i < 8; ++i) feel_add_device(u.host.edit_project(), i);
    CHECK(feel_add_device(u.host.edit_project(), 9) == -1);
    CHECK(u.rows() == FEEL_LIST_FIRST + 4 + 8);
    u.d->on_button_b();
    u.d->on_button_a();
    u.shot("feel-eight");

    std::puts("feel_ui_test: OK");
    return 0;
}
