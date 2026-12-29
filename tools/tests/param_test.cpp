// Parameter changes on a phrase step (songcore/param_lock.h): what a take writes, what undo gives back,
// what a project saves, and what plays. Takes run on the button mapper and the live engine.
//   param_test <old_project.ptp>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <map>

#include "common.h"

#include "songcore/param_lock.h"
#include "ui/button_mapper.h"
#include "ui/engine_feed.h"
#include "ui/input_dispatcher.h"
#include "ui/layout.h"
#include "ui/modules/rack.h"
#include "ui/std_filesystem.h"

using namespace pt::ui;
using songcore::InstrumentType;
using songcore::Project;
using songcore::serialize_project;
namespace fsys = std::filesystem;

namespace {

constexpr int RATE  = AudioEngine::SAMPLE_RATE;
constexpr int BLOCK = 256;

// One app: the host, the screen state and the buttons.
struct App {
    std::unique_ptr<AudioEngine> engine = std::make_unique<AudioEngine>();
    songcore::SongcoreHost host{engine.get(), RATE};
    AppState               s;
    StdFileSystem          fs{(fsys::temp_directory_path() / "pt_param_test").string()};
    EngineFeed             feed;
    std::unique_ptr<InputDispatcher> d;
    MapperState ms;
    ButtonMods  held;
    uint64_t    now = 100000;
    std::vector<float> heard;   // everything rendered, left channel

    // Track 1: song row 0 → chain 00 → phrase 00, a C-4 on an ACID synth at every row of `notes`.
    explicit App(std::initializer_list<int> notes = {0, 4, 8, 12}) {
        host.new_project();
        s.project = &host.edit_project();
        s.caps    = PlatformCaps::android(true);
        d         = std::make_unique<InputDispatcher>(s, host, fs);
        p().tracks[0].chainRefs     = {0};
        p().chains[0].phraseRefs[0] = 0;
        for (int row : notes) note(row, 0);
        synth(0);
        host.push_params();
    }

    Project& p() { return host.edit_project(); }
    songcore::Phrase& phrase() { return p().phrases[0]; }

    void note(int row, int instrument) {
        songcore::PhraseStep& st = phrase().steps[static_cast<size_t>(row)];
        st.note       = songcore::Note{0, 4};
        st.instrument = instrument;
        st.volume     = 0x60;
    }
    void synth(int id, InstrumentType type = InstrumentType::ACID) {
        host.set_instrument_type(id, type, false);
        const int va = songcore::va_engine_index(type);
        songcore::va_apply_preset(p().instruments[static_cast<size_t>(id)], synth::va::engine(va), 0);
        host.push_instrument(id);
    }

    void frame() {
        d->set_now(static_cast<long long>(now));
        host.poll();
        feed.poll(*engine, host, s, static_cast<long long>(now));
        d->poll_param_record();
        // What the shell copies to the screen state (shell/app.cpp).
        s.isPlaying = host.is_playing();
        for (int t = 0; t < 8; ++t) {
            const songcore::PlaybackPosition at = host.playheads(t);
            s.playheads[t] = {at.songRow, at.chainId, at.chainRow, at.phraseId, at.phraseStep};
        }
    }
    void block() {
        frame();
        float out[BLOCK * 2];
        engine->processLiveBlock(out, BLOCK, 2, static_cast<float>(RATE));
        for (int i = 0; i < BLOCK; ++i) heard.push_back(out[i * 2]);
    }
    int step() { return host.playheads(0).phraseStep; }
    // Play on until the playhead stands on `row`.
    void to_step(int row) {
        for (int i = 0; i < 2000 && step() != row; ++i) block();
        CHECK(step() == row);
    }

    void event(Button b, bool down) {
        bool* f = b == Button::A ? &held.a : b == Button::B ? &held.b : b == Button::L_SHIFT ? &held.l
                : b == Button::R_SHIFT ? &held.r : b == Button::SELECT ? &held.select : nullptr;
        if (f) *f = down;
        now += 20;
        frame();
        handle_button(ButtonEvent{b, down ? ButtonAction::PRESSED : ButtonAction::RELEASED, held}, *d, ms, now);
    }
    void tap(Button b) { event(b, true); event(b, false); }
    void chord(Button mod, Button b) { event(mod, true); tap(b); event(mod, false); }
    void a() { now += 1000; tap(Button::A); }
    void turn(Button way) { now += 1000; chord(Button::A, way); }

    // The panel of instrument `id`, the cursor on the control keyed `key`.
    void panel(int id = 0) {
        s.currentInstrument = id;
        s.rack              = {};
        s.currentScreen     = ScreenType::RACK;
    }
    void on_control(const std::string& key) {
        const auto& ins = p().instruments[static_cast<size_t>(s.currentInstrument)];
        const int   va  = songcore::va_engine_index(ins.instrumentType);
        for (int i = 0; i < rack_panel(va).controlCount; ++i)
            if (rack_key(va, i) == key) {
                s.rack.button    = -1;
                s.rackCursor[va] = i;
                return;
            }
        CHECK(!"no such control");
    }
    void press(RackButton b) {
        s.rack.button = static_cast<int>(b);
        a();
    }

    // The locks of phrase 00, row → key → value, rows without any left out.
    std::map<int, std::map<std::string, int>> locks() {
        std::map<int, std::map<std::string, int>> out;
        for (int i = 0; i < 16; ++i)
            if (!phrase().steps[static_cast<size_t>(i)].locks.empty())
                out[i] = phrase().steps[static_cast<size_t>(i)].locks;
        return out;
    }
};

const std::string CUTOFF = "ACID:CUTOFF", RESO = "ACID:RESO", DECAY = "ACID:DECAY";

// The project with every step change taken out: what a take must leave alone.
std::string without_locks(Project p) {
    for (songcore::Phrase& ph : p.phrases)
        for (songcore::PhraseStep& st : ph.steps) st.locks.clear();
    return serialize_project(p);
}

// ─── Takes ───────────────────────────────────────────────────────────────────────────────────────

void takes() {
    App app;
    app.panel();
    const std::string before = serialize_project(app.p());

    app.press(RackButton::REC);
    CHECK(app.s.rack.armed);
    app.press(RackButton::PLAY);
    CHECK(app.host.is_playing());

    app.to_step(3);
    CHECK(app.s.statusMessage == "RECORDING");
    app.on_control(CUTOFF);
    app.turn(Button::DPAD_UP);
    app.to_step(9);
    app.on_control(RESO);
    app.turn(Button::DPAD_LEFT);
    app.turn(Button::DPAD_LEFT);   // twice on one step: one value, one undo entry

    // Exactly those controls on exactly those steps; nothing else of the project moves.
    auto written = app.locks();
    CHECK(written.size() == 2);
    CHECK(written[3].size() == 1 && written[3].count(CUTOFF) == 1);
    CHECK(written[9].size() == 1 && written[9].count(RESO) == 1);
    CHECK(without_locks(app.p()) == before);

    // The take ends when the phrase comes round; a turn after that sets the instrument.
    app.to_step(15);
    CHECK(app.s.rack.armed);
    app.to_step(1);
    CHECK(!app.s.rack.armed && app.host.is_playing());
    const auto patch = app.p().instruments[0].va;
    app.turn(Button::DPAD_UP);
    CHECK(app.p().instruments[0].va != patch);
    CHECK(app.locks() == written);
    app.p().instruments[0].va = patch;
    app.press(RackButton::STOP);
    const std::string take1 = serialize_project(app.p());

    // A second take overwrites the moved control on the steps where it moved, and nothing else.
    app.press(RackButton::REC);
    app.press(RackButton::PLAY);
    app.to_step(3);
    app.on_control(CUTOFF);
    app.turn(Button::DPAD_RIGHT);
    app.to_step(11);
    app.on_control(DECAY);
    app.turn(Button::DPAD_UP);
    app.press(RackButton::STOP);
    CHECK(!app.s.rack.armed);
    auto second = app.locks();
    CHECK(second.size() == 3);
    CHECK(second[3].size() == 1 && second[3][CUTOFF] == written[3][CUTOFF] + 1);
    CHECK(second[9] == written[9]);
    CHECK(second[11].size() == 1 && second[11].count(DECAY) == 1);
    const std::string take2 = serialize_project(app.p());

    // Undo: one step, then whole takes, back to the first byte. Redo gives them again.
    app.press(RackButton::UNDO);
    CHECK(app.locks().size() == 2 && app.locks().count(11) == 0);
    app.press(RackButton::UNDO_TAKE);
    CHECK(serialize_project(app.p()) == take1);
    app.press(RackButton::UNDO_TAKE);
    CHECK(serialize_project(app.p()) == before);
    app.press(RackButton::REDO_TAKE);
    CHECK(serialize_project(app.p()) == take1);
    app.press(RackButton::REDO_TAKE);
    CHECK(serialize_project(app.p()) == take2);
    std::printf("takes: written, overwritten and undone\n");
}

void loop_and_arming() {
    // LOOP lit: the take goes on round the phrase.
    {
        App app;
        app.panel();
        app.press(RackButton::LOOP);
        CHECK(app.s.settings.recordLoop == 1);
        app.press(RackButton::REC);
        app.press(RackButton::PLAY);
        app.to_step(14);
        app.to_step(2);
        app.on_control(CUTOFF);
        app.turn(Button::DPAD_UP);
        CHECK(app.s.rack.armed && app.locks().count(2) == 1);
        app.press(RackButton::STOP);
        CHECK(!app.s.rack.armed);
    }
    // Only the instrument on the panel is armed.
    {
        App app({0});
        app.synth(1);
        app.note(8, 1);
        app.host.push_params();
        app.panel(0);
        app.press(RackButton::REC);
        app.press(RackButton::PLAY);
        const std::string before = serialize_project(app.p());
        app.to_step(10);   // instrument 01 plays
        app.on_control(CUTOFF);
        app.turn(Button::DPAD_UP);
        CHECK(serialize_project(app.p()) == before);
        // Off the panel: nothing stays armed.
        app.tap(Button::B);
        app.frame();
        CHECK(!app.s.rack.armed && app.s.currentScreen == ScreenType::INSTRUMENT);
    }
    // An instrument the phrase never plays takes nothing, and keeps its knobs.
    {
        App app;
        app.synth(2);
        app.panel(2);
        app.press(RackButton::REC);
        app.press(RackButton::PLAY);
        const std::string before = serialize_project(app.p());
        app.to_step(5);
        app.on_control(CUTOFF);
        app.turn(Button::DPAD_UP);
        CHECK(serialize_project(app.p()) == before);
    }
    std::printf("loop and arming\n");
}

// While a song plays, the panel's controls stand where the playing step has them.
void controls_move() {
    App app({0, 4, 8, 12});
    app.phrase().steps[4].locks[CUTOFF] = 0xF0;
    app.panel();
    app.on_control(RESO);   // the cursor's box off the control looked at
    TrackerLayout layout;
    Canvas        canvas;
    const auto    cell = [&](const std::string& key) {
        layout.draw(canvas, app.s);
        std::vector<uint32_t> out;
        for (int i = 0; i < rack_panel(0).controlCount; ++i)
            if (rack_key(0, i) == key) {
                const RackRect r = rack_cell(0, i);
                for (int y = r.y; y < r.y + r.h; ++y)
                    for (int x = r.x; x < r.x + r.w; ++x) out.push_back(canvas.pixels()[y * DESIGN_W + x]);
            }
        CHECK(!out.empty());
        return out;
    };
    const auto cutoffStill = cell(CUTOFF), decayStill = cell(DECAY);
    app.press(RackButton::PLAY);
    app.on_control(RESO);
    app.to_step(2);
    CHECK(cell(CUTOFF) == cutoffStill);
    app.to_step(5);
    CHECK(cell(CUTOFF) != cutoffStill);
    CHECK(cell(DECAY) == decayStill);
    app.press(RackButton::STOP);
    app.on_control(RESO);
    app.frame();
    CHECK(cell(CUTOFF) == cutoffStill);
    std::printf("playback moves the changed controls\n");
}

// ─── PARAM ───────────────────────────────────────────────────────────────────────────────────────

void param_screen() {
    App app;
    app.phrase().steps[0].locks[CUTOFF] = 0x20;
    app.phrase().steps[1].locks[RESO]   = 0x30;
    app.s.currentScreen = ScreenType::PARAM;
    app.s.paramCursor   = {0, 1};
    const std::string before = serialize_project(app.p());

    // Cut both, paste lower, clear one: each undone, byte for byte.
    app.chord(Button::L_SHIFT, Button::B);
    app.tap(Button::DPAD_DOWN);
    app.chord(Button::L_SHIFT, Button::A);
    CHECK(app.locks().empty());
    app.s.paramCursor.row = 7;
    app.now += 1000;
    app.chord(Button::L_SHIFT, Button::A);
    CHECK(app.locks().size() == 2 && app.locks().count(7) == 1 && app.locks().count(8) == 1);
    app.turn(Button::B);
    CHECK(app.locks().size() == 1);
    for (int i = 0; i < 3; ++i) {
        app.now += 1000;
        app.chord(Button::SELECT, Button::B);
    }
    CHECK(serialize_project(app.p()) == before);

    // The panel on a step edits the step, not the instrument, and one visit is one undo.
    app.s.paramCursor = {4, 1};
    const auto patch = app.p().instruments[0].va;
    app.a();
    CHECK(app.s.currentScreen == ScreenType::RACK && app.s.rack.step == 4);
    app.on_control(CUTOFF);
    app.turn(Button::DPAD_UP);
    app.on_control(DECAY);
    app.turn(Button::DPAD_UP);
    CHECK(app.locks()[4].size() == 2 && app.p().instruments[0].va == patch);
    app.tap(Button::B);
    CHECK(app.s.currentScreen == ScreenType::PARAM);
    app.now += 1000;
    app.chord(Button::SELECT, Button::B);
    CHECK(serialize_project(app.p()) == before);
    std::printf("PARAM: cut, paste, clear, panel and undo\n");
}

// ─── Files ───────────────────────────────────────────────────────────────────────────────────────

void files(const std::string& oldProject) {
    Rig rig;
    const Project     old   = rig.open(oldProject);
    const std::string saved = serialize_project(old);
    CHECK(saved.find("\"params\"") == std::string::npos);
    rig.load(old);
    CHECK(serialize_project(rig.host.project()) == saved);

    Project changed = old;
    changed.phrases[0].steps[3].locks = {{CUTOFF, 0x44}, {"POLY:SWITCH:0.4.1.4", 2}, {"LATER:KNOB", 9}};
    const std::string with = serialize_project(changed);
    CHECK(with != saved && with.find("\"params\"") != std::string::npos);
    rig.load(changed);
    CHECK(serialize_project(rig.host.project()) == with);
    CHECK(rig.host.project().phrases[0].steps[3].locks == changed.phrases[0].steps[3].locks);
    changed.phrases[0].steps[3].locks.clear();
    CHECK(serialize_project(changed) == saved);
    std::printf("files: no change saves the same bytes\n");
}

// ─── Sound ───────────────────────────────────────────────────────────────────────────────────────

void sound() {
    App app;
    app.synth(0);
    app.note(2, 0);
    const Project base = app.p();
    const auto    set_cutoff = [](Project p, int value) {
        songcore::va_set(p.instruments[0], synth::va::engine(0), 1, value);
        return p;
    };
    CHECK(std::string(synth::va::engine(0).params[1].name) == "CUTOFF");

    Rig rig;
    // A change on the first row is the same sound as the instrument set that way.
    Project locked = base;
    locked.phrases[0].steps[0].locks[CUTOFF] = 0xC0;
    const std::string plain = rig.render(base), lockedWav = rig.render(locked);
    CHECK(audible(plain) && plain != lockedWav);
    CHECK(lockedWav == rig.render(set_cutoff(base, 0xC0)));

    // A change on row 8 leaves what plays before it alone.
    Project later = base;
    later.phrases[0].steps[8].locks[CUTOFF] = 0xF0;
    const std::string laterWav = rig.render(later);
    const size_t      half     = 44 + (laterWav.size() - 44) * 3 / 10;
    CHECK(laterWav != plain && laterWav.compare(44, half - 44, plain, 44, half - 44) == 0);

    // Another engine's change does nothing.
    Project other = base;
    other.phrases[0].steps[0].locks["MONO:CUTOFF"] = 0x00;
    CHECK(rig.render(other) == plain);
    std::printf("sound: a change plays from its row on\n");
}

// How bright a stretch of sound is: the size of its sample-to-sample steps against its own size.
double brightness(const std::vector<float>& v, size_t from, size_t to) {
    double diff = 0, level = 0;
    for (size_t i = from + 1; i < to; ++i) {
        diff += std::fabs(v[i] - v[i - 1]);
        level += std::fabs(v[i]);
    }
    return level > 0 ? diff / level : 0;
}

// A knob turned during a take holds against the rows the sequencer had already sent ahead.
void held_knob() {
    const auto run = [](bool turnIt) {
        App app({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15});
        app.phrase().steps[0].locks[CUTOFF] = 0x10;
        app.panel();
        app.press(RackButton::REC);
        app.press(RackButton::PLAY);
        app.to_step(3);
        if (turnIt) {
            app.on_control(CUTOFF);
            for (int i = 0; i < 12; ++i) app.turn(Button::DPAD_UP);
            CHECK(app.locks()[3][CUTOFF] == 0xD0);
        }
        app.to_step(4);   // inside the sequencer's look-ahead at the time of the turn
        const size_t from = app.heard.size();
        app.to_step(5);
        return brightness(app.heard, from, app.heard.size());
    };
    const double dark = run(false), bright = run(true);
    std::printf("held knob: brightness of the next row %.3f, untouched %.3f\n", bright, dark);
    CHECK(bright > dark * 1.5);
}

}  // namespace

int main(int argc, char** argv) {
    CHECK(argc == 2);
    files(argv[1]);
    takes();
    loop_and_arming();
    controls_move();
    param_screen();
    sound();
    held_knob();
    return 0;
}
