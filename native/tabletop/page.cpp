// TABLETOP as the shared code sees it (ui/page.h): what is drawn, the guide's topics, the map.

#include "ui/page.h"

#include "tabletop/crate.h"
#include "tabletop/draw.h"
#include "tabletop/front.h"
#include "ui/app_state.h"
#include "ui/tabletop_map.h"

namespace pt::ui {

namespace {

// A sequencer's screen on a part with no cable, or the MIDI page with no sequencer: most of their
// buttons have nothing to act on, so they have entries of their own. NONE elsewhere.
HelpTopic tabletop_unwired(const pt::tabletop::State& t) {
    namespace tt = pt::tabletop;
    if (t.screen == tt::Screen::CABLES && t.cablePage == 1 && tt::seq_count(t.rig) == 0)
        return HelpTopic::TT_MIDI_NONE;
    if (t.screen == tt::Screen::SEQ && t.rig.seq[t.seq].part[t.seqView[t.seq].part] < 0)
        return t.seq == static_cast<int>(tt::SeqKind::MINIKEY) ||
                       t.seq == static_cast<int>(tt::SeqKind::KNOB_ROW) ? HelpTopic::TT_MINI_NO_CABLE
               : t.seq == static_cast<int>(tt::SeqKind::ORBIT) ? HelpTopic::TT_ORBIT_NO_CABLE
                                                              : HelpTopic::TT_SEQ_NO_CABLE;
    return HelpTopic::NONE;
}

// TABLETOP: the shelf of an insert jack and the screen of the box in one. Without a song, only the shelf.
HelpTopic tabletop_insert(const pt::tabletop::State& t, const songcore::Project* project) {
    namespace tt = pt::tabletop;
    if (t.screen == tt::Screen::SHELF && t.insertFor >= 0) return HelpTopic::TT_SHELF_INSERT;
    if (t.screen != tt::Screen::INSERT || !project) return HelpTopic::NONE;
    const int type = tt::insert_at(*project, t.rig, t.insertAt).type;
    if (!songcore::insert_type(type)) return HelpTopic::NONE;
    return static_cast<HelpTopic>(static_cast<int>(HelpTopic::TT_INS_COMP) + type - songcore::INSERT_COMP);
}

// TABLETOP: the place under the table's cursor, or the row of a panel.
HelpTopic tabletop_topic(const pt::tabletop::State& t, const songcore::Project* project) {
    namespace tt = pt::tabletop;
    if (t.screen == tt::Screen::RACK) {
        if (t.rack < songcore::BUS_EXTRA_FIRST) return HelpTopic::TT_RACK_FIXED;
        return project && songcore::bus_exists(*project, t.rack) ? HelpTopic::TT_RACK_BOX
                                                                 : HelpTopic::TT_RACK_EMPTY;
    }
    if (const HelpTopic insert = tabletop_insert(t, project); insert != HelpTopic::NONE) return insert;
    if (t.screen == tt::Screen::BOX) {
        if (t.boxRow != 0) return HelpTopic::TT_BOX_SEND;
        if (project && tt::box_is_defeat(*project, t.rack, t.boxKnob)) return HelpTopic::TT_BOX_DEFEAT;
        if (project && songcore::bus_exists(*project, t.rack) && tt::box_eq_band(*project, t.rack, t.boxKnob) >= 0)
            return HelpTopic::TT_BOX_EQ;
        return project && songcore::bus_exists(*project, t.rack) && tt::box_is_drive(*project, t.rack, t.boxKnob)
                   ? HelpTopic::TT_BOX_DRIVE
                   : HelpTopic::TT_BOX_KNOB;
    }
    if (t.screen == tt::Screen::MACRO && t.device < t.rig.count) {
        const int count = t.rig.device[t.device].macro[t.view[t.device].macro].count;
        if (t.macroRow == 0) return HelpTopic::TT_MACRO_TURN;
        if (t.macroRow > count) return HelpTopic::TT_MACRO_ADD;
        return t.macroCol == 0 ? HelpTopic::TT_MACRO_KNOB : HelpTopic::TT_MACRO_RANGE;
    }
    if (t.screen == tt::Screen::SHELF)
        return t.tab == tt::SHELF_BOXES ? HelpTopic::TT_SHELF_BOXES : HelpTopic::SCREEN_TT_SHELF;
    if (const HelpTopic unwired = tabletop_unwired(t); unwired != HelpTopic::NONE) return unwired;
    if (t.screen == tt::Screen::CABLES && t.cablePage == 1)
        return t.midiHeld < 0 ? HelpTopic::SCREEN_TT_MIDI : HelpTopic::TT_MIDI_HELD;
    if (t.screen == tt::Screen::CABLES && t.live())
        return t.held < 0 ? HelpTopic::SCREEN_TT_LIVE_CABLES : HelpTopic::TT_LIVE_CABLE_HELD;
    if (t.screen == tt::Screen::CABLES) return t.held < 0 ? HelpTopic::SCREEN_TT_CABLES : HelpTopic::TT_CABLE_HELD;
    if (t.screen == tt::Screen::SEQ) {
        const tt::SeqView& sv     = t.seqView[t.seq];
        const int          device = t.rig.seq[t.seq].part[sv.part];
        switch (sv.row) {
            case tt::SeqRow::PATTERN:
                if (device >= 0 && t.view[device].slot == tt::SLOT_REC) return HelpTopic::TT_REC;
                if (device >= 0 && t.view[device].slot == tt::SLOT_SWING) return HelpTopic::TT_SWING;
                if (device >= 0 && t.view[device].slot == tt::SLOT_CLICK) return HelpTopic::TT_CLICK;
                return device >= 0 && t.view[device].slot == tt::SLOT_LENGTH ? HelpTopic::TT_SEQ_LENGTH
                                                                             : HelpTopic::TT_SEQ_PATTERN;
            case tt::SeqRow::PARTS: return HelpTopic::TT_SEQ_PART;
            case tt::SeqRow::KNOBS:
                if (t.seq == static_cast<int>(tt::SeqKind::ORBIT))
                    return sv.knob == static_cast<int>(tt::OrbitColumn::VOICE) ? HelpTopic::TT_ORBIT_VOICE
                                                                              : HelpTopic::TT_ORBIT_KNOB;
                if (t.seq != static_cast<int>(tt::SeqKind::MINIKEY)) return HelpTopic::TT_SEQ_KNOB;
                if (sv.knob == static_cast<int>(tt::MiniKnob::TYPE)) return HelpTopic::TT_MINI_TYPE;
                return t.arp ? HelpTopic::TT_ARP_KNOB : HelpTopic::TT_SEQ_KNOB;
            case tt::SeqRow::KEYS:
                if (!t.arp) return HelpTopic::TT_MINI_KEY;
                return sv.key == tt::KEY_WRITE ? HelpTopic::TT_ARP_WRITE : HelpTopic::TT_ARP_KEY;
            case tt::SeqRow::CHORD: return HelpTopic::TT_SEQ_CHORD;
            case tt::SeqRow::STEPS:
                return t.seq == static_cast<int>(tt::SeqKind::KNOB_ROW) ? HelpTopic::TT_KNOBROW_STEP
                                                                       : HelpTopic::TT_SEQ_STEP;
        }
    }
    if (t.screen == tt::Screen::TABLE || (t.screen == tt::Screen::DEVICE && !t.panel())) {
        switch (tt::table_item(t.rig, t.cell)) {
            case tt::Item::DEVICE: return HelpTopic::TT_TABLE_DEVICE;
            case tt::Item::SEQ:    return HelpTopic::TT_TABLE_SEQ;
            case tt::Item::MIXER:  return t.live() ? HelpTopic::TT_TABLE_LIVE : HelpTopic::TT_TABLE_MIXER;
            case tt::Item::ADD:    break;
        }
        return HelpTopic::TT_TABLE_ADD;
    }
    // The insert jack of a strip, on either mixer.
    if (t.desk() && project && t.on_insert_row())
        return tt::insert_at(*project, t.rig, t.insert_here()).type == songcore::INSERT_NONE ? HelpTopic::TT_JACK_EMPTY
                                                                                            : HelpTopic::TT_JACK_BOX;
    // A return's strip or MIX (tabletop/returns.h), on either mixer.
    if (t.desk() && project && (tt::on_returns_page(t.strip) || (!t.live() && t.strip == tt::STRIP_MIX))) {
        const int         bus = tt::strip_bus(t.strip);
        const tt::DeskRow row = t.desk_row();
        switch (row) {
            case tt::DeskRow::HI:
            case tt::DeskRow::MID:
            case tt::DeskRow::LOW:
                return tt::eq_locked(*project, tt::EqRefs{tt::strip_eq_ref(*project, bus)}) < 0
                           ? HelpTopic::TT_STRIP_EQ
                           : HelpTopic::TT_STRIP_NONE;
            case tt::DeskRow::REV:
            case tt::DeskRow::DEL:
                return tt::strip_send(*project, bus, row == tt::DeskRow::REV ? songcore::BUS_REV : songcore::BUS_DEL) < 0
                           ? HelpTopic::TT_STRIP_NONE
                           : HelpTopic::TT_STRIP_SEND;
            case tt::DeskRow::DRIVE:  return bus < 0 ? HelpTopic::TT_DESK_MIX_DRIVE : HelpTopic::TT_STRIP_DRIVE;
            case tt::DeskRow::PAN:    return HelpTopic::TT_STRIP_PAN;
            case tt::DeskRow::FILTER: return HelpTopic::TT_STRIP_FILTER;
            case tt::DeskRow::FADER:  return bus < 0 ? HelpTopic::TT_STRIP_MIX_FADER : HelpTopic::TT_STRIP_FADER;
            case tt::DeskRow::SEND:   return HelpTopic::TT_STRIP_POST;
            case tt::DeskRow::MUTE:   return bus < 0 ? HelpTopic::TT_DESK_TAPE : HelpTopic::TT_STRIP_MUTE;
            case tt::DeskRow::TRIM:   break;   // desk_row gives no TRIM here
            case tt::DeskRow::INSERT: break;   // above
        }
    }
    // A knob's place with no knob: most of its buttons would have nothing to turn.
    if (t.desk() && project) {
        const int row = t.live() ? static_cast<int>(t.liveRow) : static_cast<int>(t.desk_row());
        if (t.live() && t.channel < tt::LIVE_MIX && row <= static_cast<int>(tt::LiveRow::FILTER)) {
            const bool held = t.liveRow == tt::LiveRow::FILTER && t.rig.filter[t.channel] != tt::FILTER_MID;
            if (!held && !tt::has_knob(*project, tt::channel_instruments(*project, t.rig, t.channel),
                                       tt::live_knob(t.liveRow)))
                return HelpTopic::TT_LIVE_NO_KNOB;
        }
        if (!t.live() && t.strip < tt::STRIPS && row < tt::KNOB_COUNT &&
            !tt::has_knob(*project, tt::strip_sounds(*project, t.rig, t.strip_track()), tt::desk_knob(t.desk_row())))
            return HelpTopic::TT_DESK_NO_KNOB;
    }
    if (t.desk() && t.live()) {
        if (t.channel == tt::LIVE_MIX) {
            switch (t.mixRow) {
                case tt::MixRow::TYPE:  return HelpTopic::TT_LIVE_TYPE;
                case tt::MixRow::DEPTH: return HelpTopic::TT_LIVE_DEPTH;
                case tt::MixRow::ECHO:  return HelpTopic::TT_LIVE_ECHO;
                case tt::MixRow::FADER: return HelpTopic::TT_LIVE_MASTER;
                case tt::MixRow::TAPE:  return HelpTopic::TT_LIVE_TAPE;
                case tt::MixRow::DRIVE: return HelpTopic::TT_LIVE_MIX_DRIVE;
                case tt::MixRow::INSERT: break;   // above
            }
        }
        switch (t.liveRow) {
            case tt::LiveRow::TRIM:   return HelpTopic::TT_LIVE_TRIM;
            case tt::LiveRow::HI:
            case tt::LiveRow::MID:
            case tt::LiveRow::LOW:    return HelpTopic::TT_LIVE_EQ;
            case tt::LiveRow::REV:
            case tt::LiveRow::DEL:    return HelpTopic::TT_LIVE_REV;
            case tt::LiveRow::FILTER: return HelpTopic::TT_LIVE_FILTER;
            case tt::LiveRow::FADER:  return HelpTopic::TT_LIVE_FADER;
            case tt::LiveRow::SEND:   return HelpTopic::TT_LIVE_SEND;
            case tt::LiveRow::MUTE:   return HelpTopic::TT_LIVE_MUTE;
            case tt::LiveRow::DRIVE:  return HelpTopic::TT_LIVE_DRIVE;
            case tt::LiveRow::INSERT: break;   // above
        }
    }
    if (t.desk()) {
        switch (t.desk_row()) {
            case tt::DeskRow::TRIM:   return HelpTopic::TT_DESK_TRIM;
            case tt::DeskRow::HI:
            case tt::DeskRow::MID:
            case tt::DeskRow::LOW:    return HelpTopic::TT_DESK_EQ;
            case tt::DeskRow::REV:
            case tt::DeskRow::DEL:
            case tt::DeskRow::PAN:    return HelpTopic::TT_DESK_KNOB;
            case tt::DeskRow::FILTER: return HelpTopic::TT_DESK_FILTER;
            case tt::DeskRow::FADER:  return HelpTopic::TT_DESK_FADER;
            case tt::DeskRow::SEND:   return HelpTopic::TT_DESK_SEND;
            case tt::DeskRow::DRIVE:
                return t.strip == tt::STRIP_MIX ? HelpTopic::TT_DESK_MIX_DRIVE : HelpTopic::TT_DESK_DRIVE;
            case tt::DeskRow::MUTE:
                return t.strip == tt::STRIP_MIX ? HelpTopic::TT_DESK_TAPE : HelpTopic::TT_DESK_MUTE;
            case tt::DeskRow::INSERT: break;   // above
        }
    }
    if (t.cursor().row == tt::Row::RESET) return HelpTopic::TT_RESET;
    if (t.rig.device[t.device].kind == tt::DeviceKind::CRATE) {
        switch (t.cursor().row) {
            case tt::Row::PADS:   return HelpTopic::TT_CRATE_PAD;
            case tt::Row::STEPS:  return HelpTopic::TT_CRATE_STEP;
            case tt::Row::ACCENT: return HelpTopic::TT_CRATE_ACCENT;
            case tt::Row::KNOBS: {
                const auto knob = static_cast<tt::CrateKnob>(t.cursor().knob);
                return knob == tt::CrateKnob::TUNE     ? HelpTopic::TT_CRATE_TUNE
                       : knob == tt::CrateKnob::SAMPLE ? HelpTopic::TT_CRATE_SAMPLE
                       : knob == tt::CrateKnob::KIT    ? HelpTopic::TT_CRATE_KIT
                                                       : HelpTopic::TT_CRATE_KNOB;
            }
            default: break;   // the pattern and its length, as on every panel
        }
    }
    switch (t.cursor().row) {
        case tt::Row::RESET:  return HelpTopic::TT_RESET;
        case tt::Row::PATCH:  return HelpTopic::TT_PATCH;
        case tt::Row::PATTERN:
            if (t.cursor().slot == tt::SLOT_REC) return HelpTopic::TT_REC;
            if (t.cursor().slot == tt::SLOT_OVERDUB) return HelpTopic::TT_OVERDUB;
            if (t.cursor().slot == tt::SLOT_SWING) return HelpTopic::TT_SWING;
            if (t.cursor().slot == tt::SLOT_CLICK) return HelpTopic::TT_CLICK;
            return t.cursor().slot == tt::SLOT_LENGTH ? HelpTopic::TT_LENGTH : HelpTopic::TT_PATTERN;
        case tt::Row::PADS:   return t.cursor().ac ? HelpTopic::TT_DRUM_ACCENT : HelpTopic::TT_DRUM_PAD;
        case tt::Row::KNOBS: {
            if (t.rig.device[t.device].kind != tt::DeviceKind::DRUM) return HelpTopic::TT_KNOB;
            int index = 0;
            switch (tt::boom_knob(tt::boom_column(t.cursor()), t.cursor().knob, index)) {
                case DrumKnob::TONE:   return HelpTopic::TT_DRUM_TONE;
                case DrumKnob::SWITCH: return HelpTopic::TT_DRUM_SWITCH;
                default:               return t.cursor().ac ? HelpTopic::TT_DRUM_ACCENT_LEVEL : HelpTopic::TT_DRUM_LEVEL;
            }
        }
        case tt::Row::MACRO:  return HelpTopic::TT_MACRO;
        case tt::Row::CHORD:  return HelpTopic::TT_CHORD;
        case tt::Row::ACCENT: return HelpTopic::TT_ACCENT;
        case tt::Row::SLIDE:  return HelpTopic::TT_SLIDE;
        case tt::Row::LANE:   return HelpTopic::TT_LANE_LEN;
        case tt::Row::AUTO:   return t.editing_lane() ? HelpTopic::TT_AUTO_EDIT : HelpTopic::TT_AUTO;
        case tt::Row::STEPS:  break;
    }
    if (t.rig.device[t.device].kind != tt::DeviceKind::DRUM) return HelpTopic::TT_NOTE_STEP;
    return t.cursor().ac ? HelpTopic::TT_DRUM_ACCENT_STEP : HelpTopic::TT_DRUM_STEP;
}

HelpTopic tabletop_screen(const pt::tabletop::State& t) {
    namespace tt = pt::tabletop;
    if (t.screen == tt::Screen::RACK) return HelpTopic::SCREEN_TT_RACK;
    if (const HelpTopic insert = tabletop_insert(t, nullptr); insert != HelpTopic::NONE) return insert;
    if (t.screen == tt::Screen::BOX) return HelpTopic::SCREEN_TT_BOX;
    if (t.screen == tt::Screen::SHELF)
        return t.tab == tt::SHELF_BOXES ? HelpTopic::TT_SHELF_BOXES : HelpTopic::SCREEN_TT_SHELF;
    if (const HelpTopic unwired = tabletop_unwired(t); unwired != HelpTopic::NONE) return unwired;
    if (t.screen == tt::Screen::CABLES)
        return t.cablePage == 1 ? HelpTopic::SCREEN_TT_MIDI
               : t.live()       ? HelpTopic::SCREEN_TT_LIVE_CABLES
                                : HelpTopic::SCREEN_TT_CABLES;
    if (t.screen == tt::Screen::SEQ && t.seq == static_cast<int>(tt::SeqKind::ORBIT))
        return HelpTopic::SCREEN_TT_ORBIT;
    if (t.screen == tt::Screen::SEQ && t.seq == static_cast<int>(tt::SeqKind::KNOB_ROW))
        return HelpTopic::SCREEN_TT_KNOBROW;
    if (t.screen == tt::Screen::SEQ)
        return t.seq == static_cast<int>(tt::SeqKind::MINIKEY) ? HelpTopic::SCREEN_TT_MINIKEY
                                                              : HelpTopic::SCREEN_TT_QUADKEY;
    if (t.desk() && tt::on_returns_page(t.strip)) return HelpTopic::SCREEN_TT_RETURNS;
    if (t.desk()) return t.live() ? HelpTopic::SCREEN_TT_LIVE : HelpTopic::SCREEN_TT_DESK;
    if (!t.panel()) return HelpTopic::SCREEN_TT_TABLE;
    if (t.rig.device[t.device].kind == tt::DeviceKind::CRATE) return HelpTopic::SCREEN_TT_CRATE;
    return t.rig.device[t.device].kind == tt::DeviceKind::DRUM ? HelpTopic::SCREEN_TT_DRUM
                                                              : HelpTopic::SCREEN_TT_SYNTH;
}

class TabletopPage final : public Page {
  public:
    pt::tabletop::State state{};

    std::unique_ptr<Page> clone() const override { return std::make_unique<TabletopPage>(*this); }
    void assign(const Page& from) override { state = static_cast<const TabletopPage&>(from).state; }

    bool        open() const override { return state.open; }
    bool        meters() const override { return state.open && state.desk(); }
    bool        manual_up() const override { return state.open && state.manual >= 0; }   // it prints its buttons
    const char* name() const override { return "TABLETOP"; }

    // The moves above TABLETOP are its map's (dispatch/chords.cpp).
    const char* moves_above(ScreenType screen) const override {
        if (state.away && screen == ScreenType::PROJECT) return "↑SETTINGS ↓TABLETOP";
        if (state.away && screen == ScreenType::SETTINGS) return "↓PROJECT";
        return nullptr;
    }
    bool letters_above() const override { return state.away; }

    void new_song() override {
        state.rec.forget();
        for (auto& pattern : state.knobNote)
            for (int& note : pattern) note = 0;   // the takes were of the last song
    }

    void draw(Canvas& c, const AppState& s) const override {
        pt::tabletop::draw(c, {*s.project, state, s.theme, s.playheads, s.isPlaying, s.liveQueue, s.blinkPhaseMs,
                               s.trackPeaks, s.masterPeaks, s.caps.midi, s.caps.busBudget,
                               s.tapeOn ? s.tapeSeconds : -1, s.settings.metronomeEnabled,
                               s.sendPeaks, s.busPeaks});
    }
    HelpTopic  help_topic(const AppState& s) const override { return tabletop_topic(state, s.project); }
    HelpTopic  help_screen(const AppState&) const override { return tabletop_screen(state); }
    MapLetters map_letters(const AppState& s) const override { return tabletop_map(s); }
};

}  // namespace

std::unique_ptr<Page> make_tabletop_page() { return std::make_unique<TabletopPage>(); }

}  // namespace pt::ui

namespace pt::tabletop {

State& state_of(pt::ui::Page& page) { return static_cast<pt::ui::TabletopPage&>(page).state; }

}  // namespace pt::tabletop
