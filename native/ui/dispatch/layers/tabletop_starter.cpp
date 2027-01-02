// TABLETOP's first opening on a new install: a ready table with a trance loop, and the manual. Only on
// a blank document, so no song of the user's is touched. ⚠️ No chiptune: BOOM plays recordings of a
// TR-808, ACID and MONO are filtered saws.

#include "ui/dispatch/tabletop_controller.h"

#include "songcore/drum_steps.h"
#include "songcore/project_io.h"
#include "songcore/project_ops.h"
#include "tabletop/pattern_view.h"
#include "tabletop/rig.h"
#include "tabletop/synth.h"

namespace pt::ui {

namespace tt = pt::tabletop;

void TabletopController::tabletop_first_steps() {
    if (!app_.offer_starter()) return;
    const std::string seen = files_.parent_path(files_.settings_path()) + "/starter.seen";
    if (files_.file_exists(seen)) return;
    files_.write_file(seen, "1\n");   // the first opening only, whatever the song

    songcore::Project blank;
    songcore::new_project(blank);
    if (!s_.projectPath.empty() ||
        songcore::serialize_project(host_.project()) != songcore::serialize_project(blank))
        return;

    Project& p = host_.edit_project();
    p.tempo    = 138;
    tt::Rig rig;
    for (const tt::DeviceKind kind : {tt::DeviceKind::DRUM, tt::DeviceKind::ACID, tt::DeviceKind::MONO}) {
        if (tt::place_device(p, rig, kind) != tt::PlaceError::NONE) return;
        tt::Device&        d    = rig.device[rig.count - 1];
        const tt::KindDef& def  = tt::kind_def(kind);
        const int          slot = tt::free_instrument(p, rig);
        host_.set_instrument_type(slot, def.type, /*keepSettings=*/true);
        p.instruments[static_cast<size_t>(slot)].name = def.name;
        d.instrument = slot;
    }
    const auto instrument = [&](int device) -> songcore::Instrument& {
        return p.instruments[static_cast<size_t>(rig.device[device].instrument)];
    };
    const auto params = [&](int device, std::initializer_list<std::pair<const char*, int>> set) {
        auto& patch = instrument(device).va[tt::engine_of(rig.device[device].kind)->key()].params;
        for (const auto& [name, value] : set) patch[name] = value;
    };
    params(1, {{"CUTOFF", 0x40}, {"RESO", 0xA8}, {"ENVMOD", 0x78}, {"DECAY", 0x60}, {"ACCENT", 0xA0}});
    instrument(1).delaySend  = 0x60;
    instrument(1).reverbSend = 0x30;
    params(2, {{"SUB", 0x20}, {"CUTOFF", 0x44}, {"RESO", 0x30}, {"ENV", 0x50}, {"DECAY", 0x48}});
    p.tracks[static_cast<size_t>(rig.device[1].tracks[0])].volume = 0xA0;
    p.tracks[static_cast<size_t>(rig.device[2].tracks[0])].volume = 0xC0;

    const auto step = [&](int device, int at) { return tt::make_step(p, rig.device[device].tracks[0], 0, at); };
    // The kick on every beat, the open hat between, the clap on 2 and 4.
    namespace drums = synth::drums;
    for (int at = 0; at < tt::BLOCK; ++at) {
        const int mask = (at % 4 == 0 ? 1 << drums::BD : 0) | (at % 4 == 2 ? 1 << drums::OH : 0) |
                         (at % 8 == 4 ? 1 << drums::CP : 0) | (at % 2 ? 1 << drums::CH : 0);
        if (mask) songcore::drum_step_set(*step(0, at), rig.device[0].instrument, mask);
    }
    const auto note = [&](int device, int at, int midi, bool accent = false, bool slide = false) {
        songcore::PhraseStep* s = step(device, at);
        s->note       = songcore::note_from_midi(midi);
        s->instrument = rig.device[device].instrument;
        songcore::new_note_volume(instrument(device), *s);
        if (accent) s->volume = tt::ACCENT_ON;
        if (slide) tt::set_slide(*s, true);
    };
    constexpr int FIS = 42;   // F# 2
    // ACID: the demo song's first figure.
    constexpr struct { int at, up; bool accent, slide; } ACID[] = {
        {0, 0, true, false},  {2, 12, false, true}, {3, 0, false, false}, {5, 7, true, false},
        {6, 10, false, true}, {7, 12, false, false}, {9, 0, false, false}, {10, 12, true, false},
        {11, 3, false, true}, {13, 7, false, false}, {14, 0, true, false}, {15, 10, false, true}};
    for (const auto& a : ACID) note(1, a.at, FIS + a.up, a.accent, a.slide);
    for (const int rest : {1, 4, 8, 12}) step(1, rest)->note = songcore::Note::OFF();
    // MONO: three 16ths after each kick.
    for (int at = 0; at < tt::BLOCK; ++at) {
        if (at % 4 == 0) step(2, at)->note = songcore::Note::OFF();
        else note(2, at, FIS - 12);
    }

    p.tabletop = tt::to_layout(rig);
    for (int i = 0; i < rig.count; ++i) host_.push_instrument(rig.device[i].instrument);
    host_.push_params();
    mark_modified();
    s_.tabletop.manual = 0;
}

}  // namespace pt::ui
