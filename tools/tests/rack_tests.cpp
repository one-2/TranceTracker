// rack_tests — the synth panels (ui/modules/rack.h) that INSTRUMENT's drawing opens.
//
//   rack_tests               the checks
//   rack_tests --shots DIR   the checks, and the screens as PPM files in DIR
//   rack_tests --cost        the checks, and what the panels cost to draw on this machine
#include "common.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <set>

#include "ui/button_mapper.h"
#include "ui/help_text.h"
#include "ui/input_dispatcher.h"
#include "ui/layout.h"
#include "ui/modules/rack.h"
#include "ui/std_filesystem.h"

using namespace songcore;
namespace ui = pt::ui;
using ui::Button;

namespace {

const InstrumentType SYNTHS[] = {InstrumentType::ACID, InstrumentType::POLY, InstrumentType::MONO,
                                 InstrumentType::HOOVER};
const char* const SYNTH_FILES[] = {"acid", "poly", "mono", "fourth"};

int param_of(const synth::va::Engine& e, const char* name) {
    for (int i = 0; i < e.paramCount; ++i)
        if (std::strcmp(e.params[i].name, name) == 0) return i;
    return -1;
}

// Every parameter is on the panel, and its controls reach every value it takes.
void test_every_parameter() {
    for (int engine = 0; engine < synth::va::ENGINES; ++engine) {
        const synth::va::Engine& e = synth::va::engine(engine);
        const ui::RackPanel&     p = ui::rack_panel(engine);
        int inSections = 0;
        for (int i = 0; i < p.sectionCount; ++i) inSections += p.sections[i].count;
        CHECK(inSections == p.controlCount);
        for (int i = 0; i < p.controlCount; ++i) CHECK(param_of(e, p.controls[i].param) >= 0);

        for (int param = 0; param < e.paramCount; ++param) {
            const uint8_t top = e.params[param].top;
            std::set<int> wanted, reached = {e.params[param].def};
            for (int v = 0; v <= 0xFF; ++v)
                if (synth::va::takes(static_cast<uint8_t>(v), top)) wanted.insert(v);
            std::vector<int> open(reached.begin(), reached.end());
            bool             shown = false;
            while (!open.empty()) {
                const uint8_t byte = static_cast<uint8_t>(open.back());
                open.pop_back();
                for (int i = 0; i < p.controlCount; ++i) {
                    const ui::RackControl& c = p.controls[i];
                    if (std::strcmp(c.param, e.params[param].name) != 0) continue;
                    shown = true;
                    for (int v = 0; v < ui::rack_count(c, byte, top); ++v) {
                        const uint8_t next = ui::rack_set(c, byte, top, v);
                        CHECK(synth::va::takes(next, top));
                        CHECK(ui::rack_get(c, next, top) == v);   // the control shows what was set
                        if (reached.insert(next).second) open.push_back(next);
                    }
                }
            }
            CHECK(shown);
            CHECK(reached == wanted);
        }
    }

    // Controls that share a byte leave each other alone.
    const auto independent = [](int engine, const char* a, const char* b) {
        const synth::va::Engine& e = synth::va::engine(engine);
        const ui::RackPanel&     p = ui::rack_panel(engine);
        const ui::RackControl *x = nullptr, *y = nullptr;
        for (int i = 0; i < p.controlCount; ++i) {
            if (std::strcmp(p.controls[i].label, a) == 0 && !x) x = &p.controls[i];
            if (std::strcmp(p.controls[i].label, b) == 0) y = &p.controls[i];
        }
        CHECK(x && y && std::strcmp(x->param, y->param) == 0);
        const uint8_t top = e.params[param_of(e, x->param)].top;
        for (int byte = 0; byte <= 0xFF; ++byte) {
            const uint8_t from = static_cast<uint8_t>(byte);
            if (!synth::va::takes(from, top)) continue;
            for (int v = 0; v < ui::rack_count(*x, from, top); ++v)
                CHECK(ui::rack_get(*y, ui::rack_set(*x, from, top, v), top) == ui::rack_get(*y, from, top));
        }
    };
    independent(1, "PULSE", "SAW");
    independent(1, "SAW", "PULSE");
    independent(1, "HPF", "VCA");
    independent(1, "PULSE", "VCA");
    independent(2, "PULSE", "SAW");
    independent(2, "TRIG", "VCA");
    independent(2, "VCA", "TRIG");
    independent(2, "WAVE", "TRIG");
    independent(3, "PULSE", "INV");
    independent(3, "INV", "SAW");
    independent(3, "SUB", "VCA");
    independent(3, "VCA", "LVL");
    std::puts("ok: every parameter of the four engines is on its panel, whole");
}

// A held note, a legato one, a second key, then the release: what a control can act on. The first
// note is soft, so that ACID plays it without its accent.
std::vector<float> play(int engine, const std::vector<uint8_t>& values) {
    const synth::va::Engine& e = synth::va::engine(engine);
    auto                     voice = e.make();
    voice->prepare(48000.0f);
    voice->reset();
    for (int i = 0; i < e.paramCount; ++i) voice->set(i, values[static_cast<size_t>(i)]);
    std::vector<float> out;
    const auto         run = [&](int blocks, float note) {
        float block[256];
        for (int i = 0; i < blocks; ++i) {
            voice->render(block, 256, note);
            out.insert(out.end(), block, block + 256);
        }
    };
    voice->noteOn(40.0f, 80, false);
    run(120, 40.0f);
    voice->noteOn(52.0f, 127, true);
    run(60, 52.0f);
    voice->noteOn(47.0f, 127, false);
    run(120, 47.0f);
    voice->noteOff();
    run(200, 47.0f);
    return out;
}

// Nothing on a panel does nothing: with the other controls open, each one changes the sound, and each
// position of a switch sounds unlike the others.
void test_every_control_sounds() {
    // Each engine's base patch: everything that a control acts on is running.
    const std::vector<std::vector<uint8_t>> BASE = {
        {0x80, 0x70, 0xA0, 0x80, 0x80, 0x80, 0x80, 0x80, 0x20},
        {0x12, 0x80, 0x80, 0x20, 0x70, 0x40, 0xA0, 0x40, 0x80, 0x40, 0x30, 0x80, 0x30, 0x50, 0x20, 0x40},
        {0xAA, 0xA0, 0x40, 0x20, 0x60, 0x40, 0x60, 0x60, 0xA0, 0x80, 0x20, 0x60, 0x80, 0x40, 0x60, 0x00},
        {0x33, 0x33, 0x11, 0x40, 0x40, 0x50, 0x30, 0x55, 0x55, 0x20, 0x60, 0x30, 0x40, 0x30, 0x30, 0x30},
    };
    for (int engine = 0; engine < synth::va::ENGINES; ++engine) {
        const synth::va::Engine& e = synth::va::engine(engine);
        const ui::RackPanel&     p = ui::rack_panel(engine);
        CHECK(static_cast<int>(BASE[static_cast<size_t>(engine)].size()) == e.paramCount);
        for (int i = 0; i < p.controlCount; ++i) {
            const ui::RackControl& c     = p.controls[i];
            const int              param = param_of(e, c.param);
            std::vector<uint8_t>   patch = BASE[static_cast<size_t>(engine)];
            const uint8_t          top   = e.params[param].top;
            const int              count = ui::rack_count(c, patch[static_cast<size_t>(param)], top);
            std::vector<int>       tries = {0, count - 1};
            if (c.kind == ui::RackKind::SWITCH) {
                tries.clear();
                for (int v = 0; v < count; ++v) tries.push_back(v);
            }
            std::vector<std::vector<float>> heard;
            for (const int v : tries) {
                std::vector<uint8_t> now = patch;
                now[static_cast<size_t>(param)] = ui::rack_set(c, patch[static_cast<size_t>(param)], top, v);
                const auto sound = play(engine, now);
                for (const auto& other : heard) {
                    if (sound == other) {
                        std::fprintf(stderr, "%s %s: value %d sounds like another\n", e.name, c.label, v);
                        CHECK(sound != other);
                    }
                }
                heard.push_back(sound);
            }
        }
    }
    std::puts("ok: every control of every panel changes the sound");
}

// The D-pad reaches every control, and the controls stand clear of each other and of the screen's edges.
void test_layout() {
    for (int engine = 0; engine < synth::va::ENGINES; ++engine) {
        const ui::RackPanel& p = ui::rack_panel(engine);
        std::set<int>        seen = {0};
        std::vector<int>     open = {0};
        while (!open.empty()) {
            const int at = open.back();
            open.pop_back();
            const int moves[4][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
            for (const auto& m : moves) {
                const int          to   = ui::rack_move(engine, at, m[0], m[1]);
                const ui::RackRect from = ui::rack_cell(engine, at), there = ui::rack_cell(engine, to);
                CHECK(to >= 0 && to < p.controlCount);
                if (to != at && m[1] != 0) CHECK(there.y == from.y && (there.x - from.x) * m[1] > 0);
                if (to != at && m[0] != 0) CHECK(there.y != from.y);
                if (seen.insert(to).second) open.push_back(to);
            }
        }
        CHECK(static_cast<int>(seen.size()) == p.controlCount);

        for (int i = 0; i < p.controlCount; ++i) {
            const ui::RackRect a = ui::rack_cell(engine, i);
            CHECK(a.w >= 56 && a.h >= 90);
            CHECK(a.x >= 18 && a.x + a.w <= ui::DESIGN_W - 18 && a.y >= 50 && a.y + a.h <= 450);
            // Its word fits, with room before the next one's.
            ui::Canvas c;
            const int width = c.text_width(p.controls[i].label, ui::TextSize::SMALL);
            CHECK(width <= a.w);
            if (i + 1 < p.controlCount && ui::rack_cell(engine, i + 1).y == a.y) {
                const ui::RackRect next = ui::rack_cell(engine, i + 1);
                const int other = c.text_width(p.controls[i + 1].label, ui::TextSize::SMALL);
                CHECK((next.x + next.w / 2) - (a.x + a.w / 2) - (width + other) / 2 >= 6);
            }
            for (int j = i + 1; j < p.controlCount; ++j) {
                const ui::RackRect b = ui::rack_cell(engine, j);
                CHECK(a.x + a.w <= b.x || b.x + b.w <= a.x || a.y + a.h <= b.y || b.y + b.h <= a.y);
            }
        }
    }
    std::puts("ok: the D-pad reaches every control, and no two overlap");
}

struct Screen {
    ui::TrackerLayout layout;
    ui::Canvas        canvas;

    std::vector<uint32_t> draw(const ui::AppState& s) {
        layout.draw(canvas, s);
        return std::vector<uint32_t>(canvas.pixels(), canvas.pixels() + ui::DESIGN_W * ui::DESIGN_H);
    }
};

// Each control shows its value: at its lowest and highest the picture differs, inside its own cell.
void test_shows_values() {
    for (int engine = 0; engine < synth::va::ENGINES; ++engine) {
        const synth::va::Engine& e = synth::va::engine(engine);
        const ui::RackPanel&     p = ui::rack_panel(engine);
        for (const ui::Theme& theme : ui::theme_builtins()) {
            Project project = make_default_project();
            project.instruments[0].instrumentType = SYNTHS[engine];
            ui::AppState s;
            s.project       = &project;
            s.currentScreen = ui::ScreenType::RACK;
            s.theme         = theme;
            Screen screen;
            for (int i = 0; i < p.controlCount; ++i) {
                const ui::RackControl& c     = p.controls[i];
                const int              param = param_of(e, c.param);
                const uint8_t          def = e.params[param].def, top = e.params[param].top;
                const int              count = ui::rack_count(c, def, top);
                s.rackCursor[engine] = i;
                va_set(project.instruments[0], e, param, ui::rack_set(c, def, top, 0));
                const auto low = screen.draw(s);
                va_set(project.instruments[0], e, param, def);
                va_set(project.instruments[0], e, param, ui::rack_set(c, def, top, count - 1));
                const auto high = screen.draw(s);
                va_set(project.instruments[0], e, param, def);
                const ui::RackRect r = ui::rack_cell(engine, i);
                bool               differs = false;
                for (int y = r.y; y < r.y + r.h; ++y)
                    for (int x = r.x; x < r.x + r.w; ++x)
                        differs |= low[static_cast<size_t>(y * ui::DESIGN_W + x)] !=
                                   high[static_cast<size_t>(y * ui::DESIGN_W + x)];
                CHECK(differs);
            }
        }
    }
    std::puts("ok: every control shows its value, in every theme");
}

// The app, from the buttons.
struct App {
    Rig                 rig;
    ui::AppState        s;
    ui::StdFileSystem   fs{"rack_test_files"};
    ui::InputDispatcher dispatch{s, rig.host, fs};
    ui::MapperState     mapper;
    uint64_t            now = 1000;
    Screen              screen;

    explicit App(InstrumentType type) {
        Project p = make_default_project();
        p.instruments[0].instrumentType = type;
        const int va = va_engine_index(type);
        if (va >= 0) va_apply_preset(p.instruments[0], synth::va::engine(va), 1);
        rig.load(p);
        s.project       = &rig.host.edit_project();
        s.currentScreen = ui::ScreenType::INSTRUMENT;
        s.caps          = ui::PlatformCaps::sdl(false);
        dispatch.set_now(static_cast<long long>(now));
    }

    void event(Button b, ui::ButtonAction action, ui::ButtonMods m) {
        if (action == ui::ButtonAction::PRESSED) {
            if (b == Button::A) m.a = true;
            if (b == Button::B) m.b = true;
            if (b == Button::L_SHIFT) m.l = true;
            if (b == Button::R_SHIFT) m.r = true;
            if (b == Button::SELECT) m.select = true;
        }
        ui::handle_button({b, action, m}, dispatch, mapper, now);
    }
    // Press and release, far enough apart that two A's are not an A,A.
    void tap(Button b, ui::ButtonMods m = {}) {
        now += 1000;
        event(b, ui::ButtonAction::PRESSED, m);
        event(b, ui::ButtonAction::RELEASED, m);
        dispatch.set_now(static_cast<long long>(now));
    }
    void a_with(Button b) {
        ui::ButtonMods m;
        m.a = true;
        now += 1000;
        event(Button::A, ui::ButtonAction::PRESSED, {});
        event(b, ui::ButtonAction::PRESSED, m);
        event(b, ui::ButtonAction::RELEASED, m);
        event(Button::A, ui::ButtonAction::RELEASED, {});
    }
    Instrument& ins() { return rig.host.edit_project().instruments[0]; }
    ui::InstrumentCell cell() {
        return ui::instrument_cell_at(ins().instrumentType, s.instrumentCursor.row, s.instrumentCursor.column);
    }
    std::vector<float> blocks(int n) {
        std::vector<float> all;
        float              out[256 * 2];
        for (int i = 0; i < n; ++i) {
            rig.host.poll();
            rig.engine->processLiveBlock(out, 256, 2, 48000.0f);
            all.insert(all.end(), out, out + 512);
        }
        return all;
    }
};

void test_cursor_and_open() {
    for (const InstrumentType type : SYNTHS) {
        App app(type);
        const int engine = va_engine_index(type);
        const int params = synth::va::engine(engine).paramCount;
        const int first = 8, last = first + params - 1;

        // RIGHT from any parameter reaches the drawing; LEFT leaves it.
        for (int row = first; row <= last; ++row) {
            app.s.instrumentCursor = {row, 1};
            app.tap(Button::DPAD_RIGHT);
            CHECK(app.cell() == ui::InstrumentCell::RACK);
            app.tap(Button::DPAD_LEFT);
            CHECK(app.cell() == ui::InstrumentCell::VA_PARAM && app.s.instrumentCursor.row == row);
        }
        // Wherever the cursor stands on it, it is on screen, drawn or as the word RACK.
        for (int row = first; row <= last; ++row)
            for (const bool art : {true, false})
                CHECK(ui::InstrumentEditorModule::rack_box(type, row, art).w > 0);

        // Up and down leave it as one cell, above and below the parameters.
        app.s.instrumentCursor = {first + 3, 3};
        app.tap(Button::DPAD_UP);
        CHECK(app.cell() == ui::InstrumentCell::VA_PRESET);
        app.s.instrumentCursor = {first + 3, 3};
        app.tap(Button::DPAD_DOWN);
        CHECK(app.cell() == ui::InstrumentCell::FILTER);
        app.tap(Button::DPAD_UP);
        CHECK(app.cell() == ui::InstrumentCell::RACK);

        // B + D-pad from the drawing to an instrument that has none leaves the cursor on a cell.
        app.s.instrumentCursor = {first + 3, 3};
        ui::ButtonMods b;
        b.b = true;
        app.event(Button::B, ui::ButtonAction::PRESSED, {});
        app.event(Button::DPAD_RIGHT, ui::ButtonAction::PRESSED, b);
        app.event(Button::DPAD_RIGHT, ui::ButtonAction::RELEASED, b);
        app.event(Button::B, ui::ButtonAction::RELEASED, {});
        const auto other = app.rig.host.edit_project().instruments[static_cast<size_t>(app.s.currentInstrument)];
        CHECK(app.s.currentInstrument == 1);
        CHECK(ui::instrument_cell_at(other.instrumentType, app.s.instrumentCursor.row,
                                     app.s.instrumentCursor.column) != ui::InstrumentCell::NONE);
        app.s.currentInstrument = 0;
        app.s.instrumentCursor  = {first + 3, 3};

        // A + D-pad and A+B edit nothing there; A opens on its release.
        const auto before = app.ins().va;
        app.a_with(Button::DPAD_RIGHT);
        app.a_with(Button::B);
        CHECK(app.ins().va == before && app.s.currentScreen == ui::ScreenType::INSTRUMENT);
        const ui::InstrumentCursor at{app.s.instrumentCursor.row, app.s.instrumentCursor.column};
        app.event(Button::A, ui::ButtonAction::PRESSED, {});
        CHECK(app.s.currentScreen == ui::ScreenType::INSTRUMENT);
        app.event(Button::A, ui::ButtonAction::RELEASED, {});
        CHECK(app.s.currentScreen == ui::ScreenType::RACK);
        app.tap(Button::B);
        CHECK(app.s.currentScreen == ui::ScreenType::INSTRUMENT);
        CHECK(app.s.instrumentCursor.row == at.row && app.s.instrumentCursor.column == at.column);
    }
    std::puts("ok: the cursor reaches the drawing, A opens the rack, B comes back");
}

void test_edit() {
    for (const InstrumentType type : SYNTHS) {
        App       app(type);
        const int engine = va_engine_index(type);
        const synth::va::Engine& e = synth::va::engine(engine);
        const ui::RackPanel&     p = ui::rack_panel(engine);
        app.s.currentScreen = ui::ScreenType::RACK;
        for (int i = 0; i < p.controlCount; ++i) {
            const ui::RackControl& c     = p.controls[i];
            const int              param = param_of(e, c.param);
            const uint8_t          top   = e.params[param].top;
            app.s.rackCursor[engine] = i;
            const auto get = [&] { return ui::rack_get(c, static_cast<uint8_t>(va_value(app.ins(), e, param)), top); };
            const auto count = [&] {
                return ui::rack_count(c, static_cast<uint8_t>(va_value(app.ins(), e, param)), top);
            };
            app.a_with(Button::B);
            const int def = ui::rack_get(c, e.params[param].def, top);
            CHECK(get() == def);
            const int n    = count();
            const int big  = n > 16 ? 16 : n > 8 ? 4 : 1;
            const int projectBefore = static_cast<int>(app.s.projectVersion);
            app.a_with(Button::DPAD_RIGHT);
            CHECK(get() == (def + 1) % n);
            CHECK(static_cast<int>(app.s.projectVersion) > projectBefore);
            app.a_with(Button::DPAD_LEFT);
            CHECK(get() == def);
            app.a_with(Button::DPAD_UP);
            CHECK(get() == (def + big) % n);
            app.a_with(Button::DPAD_DOWN);
            CHECK(get() == def);
            app.a_with(Button::DPAD_DOWN);
            CHECK(get() == (def - big + n) % n);
            app.a_with(Button::B);
            CHECK(get() == def);
        }
        // The D-pad walks the panel, and nothing moves off it but B.
        app.s.rackCursor[engine] = 0;
        app.tap(Button::DPAD_RIGHT);
        CHECK(app.s.rackCursor[engine] == 1);
        app.tap(Button::DPAD_DOWN);
        CHECK(app.s.rackCursor[engine] == ui::rack_move(engine, 1, 1, 0));
        ui::ButtonMods r;
        r.r = true;
        for (const Button b : {Button::DPAD_UP, Button::DPAD_DOWN, Button::DPAD_LEFT, Button::DPAD_RIGHT}) {
            app.tap(b, r);
            CHECK(app.s.currentScreen == ui::ScreenType::RACK);
        }
        ui::ButtonMods l;
        l.l = true;
        app.tap(Button::B, l);
        app.tap(Button::A, l);
        CHECK(!app.s.selection.active && app.s.currentScreen == ui::ScreenType::RACK);
    }
    std::puts("ok: A + D-pad changes each control, A+B resets it, B alone leaves");
}

// START and A+START play the instrument, a plain press silences it, and an edit is heard at once.
void test_sound() {
    for (const InstrumentType type : SYNTHS) {
        const int engine = va_engine_index(type);
        int       cutoff = 0;
        while (std::strcmp(ui::rack_panel(engine).controls[cutoff].label, "CUTOFF") != 0 &&
               std::strcmp(ui::rack_panel(engine).controls[cutoff].label, "T1") != 0)
            ++cutoff;
        for (const bool withA : {false, true}) {
            App app(type);
            app.s.currentScreen     = ui::ScreenType::RACK;
            app.s.rackCursor[engine] = cutoff;
            app.blocks(4);
            if (withA) app.a_with(Button::START);
            else app.tap(Button::START);
            app.blocks(16);
            CHECK(app.rig.engine->getInstrumentNotes(0).any());
            CHECK(!app.rig.host.is_playing());
            app.tap(Button::DPAD_LEFT);
            app.blocks(400);
            CHECK(app.rig.engine->getInstrumentNotes(0).none());
        }
        // The same note with and without a turn of CUTOFF in the middle of it.
        std::vector<float> heard[2];
        for (const bool turn : {false, true}) {
            App app(type);
            app.s.currentScreen     = ui::ScreenType::RACK;
            app.s.rackCursor[engine] = cutoff;
            app.blocks(4);
            app.tap(Button::START);
            app.blocks(16);
            if (turn)
                for (int i = 0; i < 4; ++i) app.a_with(Button::DPAD_DOWN);
            CHECK(app.rig.engine->getInstrumentNotes(0).any());
            heard[turn] = app.blocks(32);
        }
        CHECK(heard[0] != heard[1]);

        // R+START plays and stops the song.
        App app(type);
        app.s.currentScreen = ui::ScreenType::RACK;
        ui::ButtonMods r;
        r.r = true;
        app.tap(Button::START, r);
        CHECK(app.rig.host.is_playing());
        app.tap(Button::START, r);
        CHECK(!app.rig.host.is_playing());
    }
    std::puts("ok: START plays the instrument, and a change is heard on the sounding note");
}

void test_help() {
    for (const InstrumentType type : SYNTHS) {
        App       app(type);
        const int engine = va_engine_index(type);
        const ui::RackPanel& p = ui::rack_panel(engine);

        app.s.instrumentCursor = {8, 3};
        app.tap(Button::SELECT);
        CHECK(app.s.helpFull && ui::help_topic(app.s) == ui::HelpTopic::INST_RACK);
        app.tap(Button::A);   // closes it, and does no more
        CHECK(!app.s.helpFull && app.s.currentScreen == ui::ScreenType::INSTRUMENT);

        app.s.currentScreen = ui::ScreenType::RACK;
        for (int i = 0; i < p.controlCount; ++i) {
            app.s.rackCursor[engine] = i;
            app.tap(Button::SELECT);
            CHECK(app.s.helpFull);
            CHECK(ui::help_topic(app.s) == p.controls[i].help);
            const ui::HelpEntry& h = ui::help_entry(p.controls[i].help);
            CHECK(h.line1[0] != '\0' && h.keys[0] != nullptr);
            // The step its keys line states is the step the control takes.
            const std::string keys = h.keys[0];
            const int         step = ui::rack_context(app.ins(), i).largeStep;
            if (keys.find("by 16") != std::string::npos) CHECK(step == 16);
            else if (keys.find("by 4") != std::string::npos) CHECK(step == 4);
            else if (keys.find("by 1") != std::string::npos || keys.find("pick") != std::string::npos) CHECK(step == 1);
            app.tap(Button::B);
            CHECK(!app.s.helpFull && app.s.currentScreen == ui::ScreenType::RACK);
        }
        CHECK(ui::help_screen(app.s) == ui::HelpTopic::SCREEN_RACK);
    }
    std::puts("ok: SELECT explains the drawing and every control");
}

void write_ppm(const std::string& path, const std::vector<uint32_t>& px) {
    std::ofstream f(path, std::ios::binary);
    f << "P6\n" << ui::DESIGN_W << " " << ui::DESIGN_H << "\n255\n";
    for (const uint32_t p : px) {
        const char rgb[3] = {static_cast<char>(p >> 16), static_cast<char>(p >> 8), static_cast<char>(p)};
        f.write(rgb, 3);
    }
}

void screenshots(const std::string& dir) {
    for (int engine = 0; engine < 4; ++engine) {
        for (const ui::Theme& theme : {ui::theme_blue(), ui::theme_phosphor()}) {
            App app(SYNTHS[engine]);
            app.s.theme         = theme;
            app.s.currentScreen = ui::ScreenType::RACK;
            app.s.rackCursor[engine] = engine == 0 ? 2 : engine == 1 ? 9 : engine == 2 ? 12 : 11;
            const std::string stem = dir + "/rack-" + SYNTH_FILES[engine] +
                                     (theme.name == "PHOSPHOR" ? "-green" : "-blue");
            write_ppm(stem + ".ppm", app.screen.draw(app.s));
            if (theme.name != "PHOSPHOR") continue;
            app.s.currentScreen     = ui::ScreenType::INSTRUMENT;
            app.s.instrumentCursor  = {9, 3};
            app.s.synthArtKeys      = 0;
            write_ppm(dir + "/instrument-" + SYNTH_FILES[engine] + "-cursor.ppm", app.screen.draw(app.s));
            app.s.settings.synthArt = false;
            write_ppm(dir + "/instrument-" + SYNTH_FILES[engine] + "-noart.ppm", app.screen.draw(app.s));
        }
    }
    // A switch under the cursor, another font and case, ONE HAND's locks, the help pages.
    App app(InstrumentType::MONO);
    app.s.theme          = ui::theme_blue();
    app.s.currentScreen  = ui::ScreenType::RACK;
    app.s.rackCursor[2]  = 9 + 7;   // TRIG's neighbours
    for (int i = 0; i < ui::rack_panel(2).controlCount; ++i)
        if (std::strcmp(ui::rack_panel(2).controls[i].label, "TRIG") == 0) app.s.rackCursor[2] = i;
    app.s.buttonsLocked = 0xFFFF;
    write_ppm(dir + "/rack-mono-switch-locks.ppm", app.screen.draw(app.s));
    app.s.buttonsLocked = 0;
    app.s.settings.fontName = "UNSCII";
    app.s.settings.textCase = 2;
    write_ppm(dir + "/rack-mono-unscii-title.ppm", app.screen.draw(app.s));
    app.s.settings.fontName = "5X5";
    app.s.settings.textCase = 0;
    app.s.helpFull          = true;
    write_ppm(dir + "/rack-help-trig.ppm", app.screen.draw(app.s));
    app.s.helpFull          = false;
    app.s.currentScreen     = ui::ScreenType::INSTRUMENT;
    app.s.instrumentCursor  = {9, 3};
    app.s.helpFull          = true;
    write_ppm(dir + "/instrument-help-rack.ppm", app.screen.draw(app.s));
}

void measure() {
    using namespace std::chrono;
    for (int engine = 0; engine < 4; ++engine) {
        App app(SYNTHS[engine]);
        app.s.currentScreen = ui::ScreenType::RACK;
        for (const ui::ScreenType screen : {ui::ScreenType::RACK, ui::ScreenType::INSTRUMENT}) {
            app.s.currentScreen = screen;
            std::vector<double> runs;
            for (int r = 0; r < 9; ++r) {
                const auto t0 = steady_clock::now();
                for (int i = 0; i < 1000; ++i) app.screen.layout.draw(app.screen.canvas, app.s);
                runs.push_back(duration_cast<duration<double, std::micro>>(steady_clock::now() - t0).count() / 1000);
            }
            std::sort(runs.begin(), runs.end());
            std::printf("cost: %-6s %-10s frame median %6.1f us, range %.1f..%.1f (9 runs of 1000)\n",
                        SYNTH_FILES[engine], screen == ui::ScreenType::RACK ? "rack" : "INSTRUMENT", runs[4],
                        runs[0], runs[8]);
        }
    }
}

}  // namespace

int main(int argc, char** argv) {
    test_every_parameter();
    test_every_control_sounds();
    test_layout();
    test_shows_values();
    test_cursor_and_open();
    test_edit();
    test_sound();
    test_help();
    if (argc > 2 && std::strcmp(argv[1], "--shots") == 0) screenshots(argv[2]);
    if (argc > 1 && std::strcmp(argv[1], "--cost") == 0) measure();
    return 0;
}
