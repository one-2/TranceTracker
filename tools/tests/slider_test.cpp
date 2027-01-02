// The two faders on the case: hold R to map, hold L to free, the pick-up, what each writes, and the
// song's file. On the real buttons; a fader is moved as the shell moves it.
#include "common.h"

#include "songcore/project_io.h"
#include "tabletop/front.h"
#include "tabletop/rig.h"
#include "tabletop/state.h"
#include "ui/button_mapper.h"
#include "ui/input_dispatcher.h"
#include "ui/std_filesystem.h"

using namespace pt::ui;
using songcore::InstrumentType;
using songcore::Project;
using songcore::SliderKind;
using songcore::SliderMap;
namespace tt = pt::tabletop;

namespace {

struct App {
    Rig                              r;
    AppState                         s;
    StdFileSystem                    fs{"."};
    std::unique_ptr<InputDispatcher> d;
    MapperState                      ms;
    ButtonMods                       held;
    uint64_t                         now = 100000;

    App() {
        r.host.new_project();
        r.host.push_params();
        s.project = &r.host.edit_project();
        s.caps    = PlatformCaps::android(true);
        d         = std::make_unique<InputDispatcher>(s, r.host, fs);
    }
    Project& p() { return r.host.edit_project(); }
    void     event(Button b, bool down) {
        bool* f = b == Button::A ? &held.a : b == Button::B ? &held.b : b == Button::L_SHIFT ? &held.l
                : b == Button::R_SHIFT ? &held.r : nullptr;
        if (f) *f = down;
        now += 20;
        d->set_now(static_cast<long long>(now));
        r.host.poll();
        handle_button(ButtonEvent{b, down ? ButtonAction::PRESSED : ButtonAction::RELEASED, held}, *d, ms, now);
    }
    void tap(Button b) { event(b, true); event(b, false); }
    void a() { now += 1000; tap(Button::A); }
    // R or L held while fader `i` moves a step.
    void with(Button b, int i) {
        event(b, true);
        const int at = s.sliders.pos[i];
        d->slider_move(i, at > 100 ? at - 1 : at + 1);
        event(b, false);
    }
    void map(int i) { with(Button::R_SHIFT, i); }
    void free(int i) { with(Button::L_SHIFT, i); }
    // Down to the bottom and up to the top, which passes any value: the fader has it.
    void sweep(int i) {
        d->slider_move(i, 0);
        d->slider_move(i, SLIDER_TOP);
    }
    SliderMap map_of(int i) { return p().sliders[i]; }
    Project   reread() { return songcore::parse_project(nlohmann::json::parse(songcore::serialize_project(p()))); }
};

void test_mixer_and_pickup() {
    App a;
    a.s.currentScreen     = ScreenType::MIXER;
    a.s.mixerCursorColumn = 2;
    a.p().tracks[2].volume = 0x80;

    // Unmapped: moving writes nothing.
    const std::string before = songcore::serialize_project(a.p());
    a.sweep(0);
    CHECK(songcore::serialize_project(a.p()) == before && before.find("\"sliders\"") == std::string::npos);

    a.map(0);
    CHECK(a.map_of(0).kind == SliderKind::DEST && a.p().tracks[2].volume == 0x80);
    CHECK(a.d->slider_face(0).name == "T3 VOL" && a.d->slider_face(0).value == "80");

    // Pick-up: nothing until the fader passes the value, then it follows.
    a.s.sliders.pos[0] = 0;
    a.d->slider_move(0, 40);
    CHECK(a.p().tracks[2].volume == 0x80 && a.d->slider_face(0).pickup == 128);
    CHECK(a.s.statusMessage == "SLIDER 1: MOVE UP TO 80");
    a.d->slider_move(0, 200);
    CHECK(a.p().tracks[2].volume == 200 && a.d->slider_face(0).pickup == -1);
    a.d->slider_move(0, 10);
    CHECK(a.p().tracks[2].volume == 10);
    // Changed elsewhere: picked up again, not yanked.
    a.p().tracks[2].volume = 220;
    a.d->slider_move(0, 20);
    CHECK(a.p().tracks[2].volume == 220);
    a.d->slider_move(0, 230);
    CHECK(a.p().tracks[2].volume == 230);
    a.d->slider_move(0, SLIDER_TOP);
    CHECK(a.p().tracks[2].volume == 0xFF);
    a.d->slider_move(0, 0);
    CHECK(a.p().tracks[2].volume == 0);

    // Saved and read back.
    CHECK(a.reread().sliders[0] == a.map_of(0) && a.reread().sliders[1].kind == SliderKind::NONE);

    a.free(0);
    CHECK(a.map_of(0).kind == SliderKind::NONE && a.p().tracks[2].volume == 0);
    CHECK(songcore::serialize_project(a.p()).find("\"sliders\"") == std::string::npos);
    std::printf("ok: a mixer fader is mapped, picked up, written, saved and freed\n");
}

void test_instrument_and_rack() {
    App a;
    a.r.host.set_instrument_type(0, InstrumentType::ACID, false);
    a.s.currentScreen = ScreenType::RACK;
    a.map(1);
    CHECK(a.map_of(1).kind == SliderKind::PANEL);
    const int va = songcore::va_engine_index(InstrumentType::ACID);
    const auto value = [&] { return songcore::va_value(a.p().instruments[0], synth::va::engine(va), 0); };
    const std::string name = a.d->slider_face(1).name;
    a.sweep(1);
    const int top = value();
    a.d->slider_move(1, 0);
    CHECK(value() != top && !name.empty());
    CHECK(a.reread().sliders[1] == a.map_of(1));

    // INSTRUMENT: a row of a sampler that is no MIDI destination (START).
    a.r.host.set_instrument_type(1, InstrumentType::SAMPLER, false);
    a.s.currentInstrument = 1;
    a.s.currentScreen     = ScreenType::INSTRUMENT;
    for (int row = 0; row < 24; ++row) {
        a.s.instrumentCursor = {row, 0};
        for (int col = 0; col < 3; ++col) {
            a.s.instrumentCursor.column = col;
            a.map(0);
            if (a.map_of(0).kind == SliderKind::INSTRUMENT) break;
        }
        if (a.map_of(0).kind == SliderKind::INSTRUMENT) break;
    }
    CHECK(a.map_of(0).kind == SliderKind::INSTRUMENT);
    const std::string was = songcore::serialize_project(a.p());
    a.sweep(0);
    a.d->slider_move(0, 77);
    CHECK(songcore::serialize_project(a.p()) != was);
    CHECK(a.reread().sliders[0] == a.map_of(0));
    // The instrument changes type: the fader has no knob, and writes nothing.
    a.r.host.set_instrument_type(1, InstrumentType::MONO, false);
    const std::string mono = songcore::serialize_project(a.p());
    a.sweep(0);
    CHECK(songcore::serialize_project(a.p()) == mono && a.d->slider_face(0).name.empty() && a.d->slider_face(0).mapped);
    std::printf("ok: a synth panel's control and an INSTRUMENT value are mapped and written\n");
}

void test_table() {
    App a;
    a.s.currentScreen = ScreenType::PROJECT;
    a.s.projectCursor = {static_cast<int>(ProjectRow::TABLETOP), 1};
    a.a();
    CHECK(a.s.tabletop.open);
    tt::State& t = a.s.tabletop;
    // A device's knob: the panel of the second device, its first knob.
    int device = -1;
    for (int i = 0; i < t.rig.count && device < 0; ++i)
        if (t.rig.device[i].kind == tt::DeviceKind::MONO) device = i;
    CHECK(device >= 0);
    t.cell = t.device = device;
    a.a();
    CHECK(t.panel());
    t.cursor().row  = tt::Row::KNOBS;
    t.cursor().knob = 0;
    a.map(0);
    CHECK(a.map_of(0).kind == SliderKind::TT_KNOB && a.map_of(0).a == device && a.p().tabletop.present);
    a.sweep(0);
    const std::string top = a.d->slider_face(0).value;
    a.d->slider_move(0, 0);
    CHECK(t.rig.device[device].instrument >= 0 && a.d->slider_face(0).value != top);

    // DESK 8: a strip's EQ, which is in dB, and its FILT; then the MIX fader.
    while (t.screen != tt::Screen::TABLE) a.tap(Button::B);
    a.event(Button::R_SHIFT, true);
    a.tap(Button::DPAD_DOWN);
    a.event(Button::R_SHIFT, false);
    CHECK(t.desk());
    for (int i = 0; i < tt::STRIPS; ++i)
        if (t.rig.input[i] == t.rig.device[device].tracks[0]) t.strip = i;
    t.deskRow = tt::DeskRow::HI;
    a.map(1);
    CHECK(a.map_of(1).kind == SliderKind::TT_DESK);
    a.sweep(1);
    CHECK(a.d->slider_face(1).value == songcore::hex2(tt::EQ_TOP));
    a.d->slider_move(1, 0);
    CHECK(a.d->slider_face(1).value == "00");

    t.deskRow = tt::DeskRow::FILTER;
    a.map(1);
    a.sweep(1);
    CHECK(a.d->slider_face(1).value == "FF");
    a.d->slider_move(1, 0);
    CHECK(a.d->slider_face(1).value == "00");

    // The faders work with the table closed, and are saved.
    while (t.open) a.tap(Button::B);
    a.d->slider_move(0, SLIDER_TOP);
    a.sweep(0);
    CHECK(a.d->slider_face(0).value == top);
    const Project saved = a.reread();
    for (int i = 0; i < songcore::SLIDERS; ++i) CHECK(saved.sliders[i] == a.map_of(i));

    // A device taken off frees its fader; a later one's follows it down.
    a.s.currentScreen = ScreenType::PROJECT;
    a.a();
    CHECK(t.open);
    a.p().sliders[1] = SliderMap{SliderKind::TT_KNOB, device + 1, 0, 0, ""};
    t.cell = device;
    a.event(Button::A, true);
    a.tap(Button::B);
    a.event(Button::A, false);
    CHECK(a.map_of(0).kind == SliderKind::NONE && a.map_of(1).a == device);
    std::printf("ok: the table's knobs and mixer are mapped, saved and follow their devices\n");
}

// A song with the three front knobs that the faders replace, or with three faders: the first two stay.
void test_old_song() {
    App a;
    Project p = a.p();
    auto    j = nlohmann::json::parse(songcore::serialize_project(p));
    j["tabletop"] = {{"devices", nlohmann::json::array()}, {"front", {1, 2, 3, 100, 4, 5}}};
    const Project old = songcore::parse_project(j);
    CHECK((old.sliders[0] == SliderMap{SliderKind::TT_KNOB, 1, 2, 0, ""}));
    CHECK((old.sliders[1] == SliderMap{SliderKind::TT_KNOB, 3, tt::KNOB_MACRO, 0, ""}));
    const std::string again = songcore::serialize_project(old);
    CHECK(again.find("\"front\"") == std::string::npos);
    CHECK(songcore::parse_project(nlohmann::json::parse(again)).sliders[1] == old.sliders[1]);

    // A saved setup with three faders.
    j["sliders"] = {{{"kind", 9}, {"a", 1}}, {{"kind", 9}, {"a", 2}}, {{"kind", 9}, {"a", 3}}};
    const Project three = songcore::parse_project(j);
    CHECK(three.sliders[0].a == 1 && three.sliders[1].a == 2);
    const auto saved = nlohmann::json::parse(songcore::serialize_project(three));
    CHECK(saved.at("sliders").size() == 2 && saved.at("sliders")[1].at("a") == 2);

    // Nonsense in the file maps nothing that can write.
    j["sliders"] = {{{"kind", 99}}, {{"kind", 1}, {"a", 200}, {"b", 7}}, {{"kind", 9}, {"a", 40}}};
    a.p() = songcore::parse_project(j);
    CHECK(a.p().sliders[0].kind == SliderKind::NONE);
    const std::string before = songcore::serialize_project(a.p());
    for (int i = 0; i < songcore::SLIDERS; ++i) a.sweep(i);
    CHECK(songcore::serialize_project(a.p()) == before);
    std::printf("ok: a song's front knobs are its faders now; a bad file writes nothing\n");
}

}  // namespace

int main() {
    test_mixer_and_pickup();
    test_instrument_and_rack();
    test_table();
    test_old_song();
    return 0;
}
