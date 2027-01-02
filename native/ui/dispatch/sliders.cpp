// The two faders on the case. Hold R and move one: it moves the parameter under the cursor from then
// on. Hold L and move one: it is free again. A fader picks its value up: it writes nothing until it
// passes where the parameter stands, so the value never jumps.

#include "ui/dispatch/dispatch_common.h"

#include "songcore/param_lock.h"
#include "tabletop/boxes.h"
#include "tabletop/front.h"
#include "tabletop/live.h"
#include "tabletop/strip.h"
#include "ui/instrument_row_layout.h"
#include "ui/mixer_cell_layout.h"
#include "ui/modules/rack.h"

namespace pt::ui {

namespace tt = pt::tabletop;
using songcore::SliderKind;
using songcore::SliderMap;

namespace {

constexpr int MIX_STRIP = 8;

// The cell of a module's cursor, when a fader can sweep it.
bool sweeps(const CursorContext& c) {
    return c.is_editable() && c.capabilities.canIncrement && !c.capabilities.isEmpty && c.maxValue > c.minValue;
}

bool instrument_cell_sweeps(InstrumentCell cell) {
    // A choice of file, preset or note is picked, not swept.
    return cell != InstrumentCell::ROOT && cell != InstrumentCell::PATCH && cell != InstrumentCell::FM_PATCH &&
           cell != InstrumentCell::VA_PRESET && cell != InstrumentCell::MACRO_MODEL && cell != InstrumentCell::EQ &&
           cell != InstrumentCell::TYPE;
}

}  // namespace

// ─── The cell a fader is on ──────────────────────────────────────────────────────────────────────

InputDispatcher::SliderCell InputDispatcher::slider_cell(const SliderMap& m) {
    SliderCell          out;
    const Project&      p = host_.project();
    const auto          instrument = [&](int id) { return id >= 0 && id < static_cast<int>(p.instruments.size()); };
    const auto          set = [&](const std::string& name, int value, int lo, int hi) {
        out = SliderCell{true, value, lo, hi, name};
    };
    const auto context = [&](const std::string& name, const CursorContext& c) {
        if (sweeps(c)) set(name, c.currentValue, c.minValue, c.maxValue);
    };

    switch (m.kind) {
        case SliderKind::NONE: break;

        case SliderKind::DEST: {
            const songcore::MapDest*    d = songcore::map_dest(static_cast<uint8_t>(m.a));
            const songcore::MidiMapping mm{0, static_cast<uint8_t>(m.a), static_cast<uint8_t>(m.b), 0, 255};
            if (!d || !songcore::map_dest_present(p, mm)) break;
            std::string name = d->name;
            if (d->scope == songcore::MapScope::TRACK) name = "T" + std::to_string(m.b + 1) + " VOL";
            if (d->scope == songcore::MapScope::INSTRUMENT) name = songcore::hex2(m.b) + " " + name;
            set(name, songcore::read_mapped(p, mm), d->min, d->max);
            break;
        }

        case SliderKind::PANEL: {
            if (!instrument(m.a)) break;
            const songcore::Instrument& ins = p.instruments[static_cast<size_t>(m.a)];
            const int                   va  = songcore::va_engine_index(ins.instrumentType);
            const RackControl*          c   = rack_key_control(m.key);
            if (va < 0 || !c) break;
            const RackPanel& panel = rack_panel(va);
            for (int i = 0; i < panel.controlCount; ++i)
                if (rack_key(va, i) == m.key)
                    context(songcore::hex2(m.a) + " " + panel.controls[i].label, pt::ui::rack_context(ins, i));
            break;
        }

        case SliderKind::INSTRUMENT: {
            if (!instrument(m.a)) break;
            const songcore::Instrument& ins = p.instruments[static_cast<size_t>(m.a)];
            if (m.key != std::to_string(static_cast<int>(ins.instrumentType))) break;
            if (!instrument_cell_sweeps(instrument_cell_at(ins.instrumentType, m.b, m.c))) break;
            InstrumentEditorState is{ins};
            is.cursorRow    = m.b;
            is.cursorColumn = m.c;
            const InstrumentCell at   = instrument_cell_at(ins.instrumentType, m.b, m.c);
            std::string          name = instrument_cell_name(at);
            const int            va   = songcore::va_engine_index(ins.instrumentType);
            if (at == InstrumentCell::VA_PARAM && va >= 0)
                name = synth::va::engine(va).params[instrument_row(ins.instrumentType, m.b).ccSlot].name;
            context(songcore::hex2(m.a) + " " + name, instrument_.cursor_context(is));
            break;
        }

        case SliderKind::MIXER: {
            const MixerCell cell = mixer_cell_at(m.a, m.b);
            if (cell == MixerCell::NONE || cell == MixerCell::MASTER_EQ) break;
            MixerState ms{p};
            ms.mixerMasterRow = m.a;
            ms.cursorColumn   = m.b;
            context("BUS " + std::to_string(m.b + 1) + " WET", mixer_.cursor_context(ms));
            break;
        }

        case SliderKind::EFFECT: {
            if (effects_is_bus_row(m.a) && !songcore::bus_exists(p, effects_row_bus(m.a))) break;
            if (!instrument(m.b)) break;
            EffectState es{p};
            es.cursorRow  = m.a;
            es.instrument = m.b;
            const std::string bus = effects_is_bus_row(m.a) ? tt::box_name(p, effects_row_bus(m.a)) : "FX";
            context(bus + " SET", effects_.cursor_context(es));
            break;
        }

        case SliderKind::MODS: {
            if (!instrument(m.a) || m.c < 0 || m.c > 3) break;
            ModulationState ms{p.instruments[static_cast<size_t>(m.a)]};
            ms.cursorRow  = m.b;
            ms.cursorPair = m.c / 2;
            ms.cursorSide = m.c % 2;
            context(songcore::hex2(m.a) + " MOD" + std::to_string(m.c + 1), mods_.cursor_context(ms));
            break;
        }

        case SliderKind::EQ: {
            if (m.a < 0 || m.a >= static_cast<int>(p.eqPresets.size())) break;
            EqState es{p};
            es.slotIndex = m.a;
            es.cursorRow = m.b;
            static const char* PARTS[4] = {"TYPE", "FREQ", "GAIN", "Q"};
            context("EQ " + songcore::hex2(m.a) + " " + PARTS[m.b & 3], eq_.cursor_context(es));
            break;
        }

        case SliderKind::DRUM: {
            if (!instrument(m.a) || m.b < 0 || m.b >= DRUM_ROWS) break;
            const synth::drums::Patch& patch = p.instruments[static_cast<size_t>(m.a)].drum;
            if (m.b == 0) {   // the accent row
                if (m.c == DRUM_COL_LEVEL) set("ACCENT LV", patch.accent, 0, 255);
                break;
            }
            const int                  v     = m.b - 1;
            const std::string          name  = std::string(synth::drums::DEFS[v].name) + " ";
            int                        k     = 0;
            switch (drum_knob_at(v, m.c, k)) {
                case DrumKnob::LEVEL: set(name + "LV", patch.level[v], 0, 255); break;
                case DrumKnob::TONE:
                    set(name + synth::drums::DEFS[v].knob[k], patch.knob[v][k], 0, synth::drums::STEPS - 1);
                    break;
                case DrumKnob::SWITCH: set(name + "SW", patch.other >> v & 1, 0, 1); break;
                case DrumKnob::NONE: break;
            }
            break;
        }

        case SliderKind::TT_KNOB: {
            const tt::Rig rig = slider_rig();
            if (m.a < 0 || m.a >= rig.count || !tt::has_knob(rig.device[m.a], m.b)) break;
            const tt::Device&          d = rig.device[m.a];
            const songcore::Instrument fresh;
            const auto ins = [&](int id) -> const songcore::Instrument& {
                return instrument(id) ? p.instruments[static_cast<size_t>(id)] : fresh;
            };
            const std::string owner = std::string(tt::kind_def(d.kind).name) + " ";
            if (d.kind == tt::DeviceKind::CRATE) {
                const int          pad  = m.b / tt::KNOB_PER_PAD;
                const tt::CrateKnob knob = static_cast<tt::CrateKnob>(m.b % tt::KNOB_PER_PAD);
                const bool         tune = knob == tt::CrateKnob::TUNE;
                set("PAD" + std::to_string(pad + 1) + " " + tt::CRATE_KNOB_NAMES[static_cast<int>(knob)],
                    tt::crate_value(ins(d.pads[pad]), knob), tune ? -tt::CRATE_TUNE : 0, tune ? tt::CRATE_TUNE : 0xFF);
            } else if (m.b >= tt::KNOB_MACRO) {
                const tt::Macro& macro = d.macro[m.b - tt::KNOB_MACRO];
                if (macro.count > 0) set(owner + "M" + std::to_string(m.b - tt::KNOB_MACRO + 1), macro.value, 0, 255);
            } else {
                const tt::Knob k = tt::knob_at(ins(d.instrument), d.kind, m.b);
                if (k.value >= 0) set(owner + k.name, k.value, std::min(k.def, 0), k.top);
            }
            break;
        }

        case SliderKind::TT_DESK: {
            const tt::Rig     rig = slider_rig();
            const tt::DeskRow row = static_cast<tt::DeskRow>(m.b);
            if (m.a >= MIX_STRIP) {   // MIX, or a return's strip (tabletop/returns.h)
                const int bus = tt::strip_bus(m.a);
                if (bus >= 0 && !songcore::bus_exists(p, bus)) break;
                Project&          song = const_cast<Project&>(p);   // the accessors hand out references; read only
                const std::string name = (bus < 0 ? std::string("MIX") : tt::strip_box_name(p, bus)) + " ";
                const int         k    = static_cast<int>(row);
                if (row == tt::DeskRow::DRIVE) {
                    set(name + "DRIV", tt::strip_drive(song, bus), 0, 255);
                } else if (row == tt::DeskRow::FADER) {
                    set(bus < 0 ? std::string("MIX") : name + "VOL", tt::strip_fader(song, bus), 0, 255);
                } else if (k > 0 && k <= static_cast<int>(tt::DeskRow::LOW)) {
                    const int* slot = tt::strip_eq_ref(p, bus);
                    if (tt::eq_locked(p, tt::EqRefs{slot}) < 0)
                        set(name + tt::KNOB_NAMES[k], tt::eq_slot_gain(p, *slot, tt::eq_band_of(tt::desk_knob(row))), 0,
                            tt::EQ_TOP);
                } else if (row == tt::DeskRow::PAN) {
                    set(name + "PAN", tt::strip_pan(song, bus), 0, 255);
                } else if (row == tt::DeskRow::FILTER) {
                    set(name + "FILT", tt::strip_filter(song, bus), 0, 255);
                } else if (bus >= 0 && (row == tt::DeskRow::REV || row == tt::DeskRow::DEL)) {
                    const int send = tt::strip_send(p, bus, row == tt::DeskRow::REV ? songcore::BUS_REV : songcore::BUS_DEL);
                    if (send >= 0) set(name + tt::KNOB_NAMES[k], send, 0, 255);
                }
                break;
            }
            if (m.a < 0 || m.a >= static_cast<int>(p.tracks.size())) break;
            const std::string name = "T" + std::to_string(m.a + 1) + " ";
            if (row == tt::DeskRow::DRIVE) {
                set(name + "DRIV", p.tracks[static_cast<size_t>(m.a)].drive, 0, 255);
                break;
            }
            if (row > tt::DeskRow::FADER) break;
            if (row == tt::DeskRow::FADER) {
                set(name + "VOL", p.tracks[static_cast<size_t>(m.a)].volume, 0, 255);
                break;
            }
            strip_cell(rig, tt::strip_sounds(p, rig, m.a), tt::desk_knob(row), name, out);
            break;
        }

        case SliderKind::TT_LIVE: {
            const tt::Rig rig = slider_rig();
            if (m.a == tt::LIVE_MIX) {
                switch (static_cast<tt::MixRow>(m.b)) {
                    case tt::MixRow::DEPTH: set("MIX DEPTH", p.masterBusFx == 0 ? p.ottDepth : p.dustDepth, 0, 255); break;
                    case tt::MixRow::ECHO: set("MIX ECHO", p.delay.feedback, 0, 255); break;
                    case tt::MixRow::FADER: set("MIX", p.masterVolume, 0, 255); break;
                    case tt::MixRow::DRIVE: set("MIX DRIV", p.masterDrive, 0, 255); break;
                    case tt::MixRow::TYPE:
                    case tt::MixRow::TAPE:
                    case tt::MixRow::INSERT: break;   // no value to hold
                }
                break;
            }
            const tt::LiveRow row = static_cast<tt::LiveRow>(m.b);
            if (m.a < 0 || m.a >= tt::CHANNELS) break;
            const std::string name = std::string(tt::CHANNEL_NAMES[m.a]) + " ";
            if (row == tt::LiveRow::DRIVE) {
                set(name + "DRIV", rig.drive[m.a], 0, 255);
                break;
            }
            if (row > tt::LiveRow::FADER) break;
            if (row == tt::LiveRow::FILTER) {
                set(name + "FILT", rig.filter[m.a], 0, 255);
            } else if (row == tt::LiveRow::FADER) {
                const unsigned tracks = tt::channel_tracks(p, rig, m.a);
                if (tracks) set(name + "VOL", tt::group_level(p, tracks), 0, 255);
            } else {
                strip_cell(rig, tt::channel_instruments(p, rig, m.a), tt::live_knob(row), name, out);
            }
            break;
        }

        case SliderKind::TT_BOX: {
            if (m.a < 0 || m.a >= tt::RACK_SLOTS || !songcore::bus_exists(p, m.a)) break;
            const std::string box = tt::box_name(p, m.a) + " ";
            if (m.b == 0) {
                if (m.c < 0 || m.c >= tt::box_knobs(p, m.a) || tt::box_is_defeat(p, m.a, m.c)) break;   // a button
                // An input EQ the knobs may not write has no slider.
                if (tt::box_eq_band(p, m.a, m.c) >= 0 && tt::eq_locked(p, tt::EqRefs{tt::box_eq_ref(p, m.a)}) >= 0) break;
                set(box + tt::box_knob_name(p, m.a, m.c), tt::box_value(p, m.a, m.c), 0,
                    tt::box_knob_count(p, m.a, m.c) - 1);
            } else {
                const tt::Rig rig = slider_rig();
                if (m.c < 0 || m.c >= rig.count) break;
                const int send = tt::device_send(p, rig.device[m.c], m.a);
                if (send >= 0) set(box + tt::kind_def(rig.device[m.c].kind).name, send, 0, 255);
            }
            break;
        }
    }
    return out;
}

// The table as it stands: the popup's own while it is up, else the song's.
tt::Rig InputDispatcher::slider_rig() const {
    if (s_.tabletop.open) return s_.tabletop.rig;
    tt::Rig rig = tt::song_rig(host_.project());
    tt::check_macros(rig);
    return rig;
}

// TRIM, EQ, the sends, PAN and FILT of a mixer channel.
void InputDispatcher::strip_cell(const tt::Rig& rig, const std::vector<int>& sounds, tt::StripKnob knob,
                                 const std::string& name, SliderCell& out) const {
    const Project& p = host_.project();
    if (!tt::has_knob(p, sounds, knob)) return;
    const int id = tt::knob_sounds(p, sounds, knob).front();
    const std::string label = name + tt::KNOB_NAMES[static_cast<int>(knob)];
    if (tt::is_eq_knob(knob))
        out = SliderCell{true, tt::eq_gain(p, id, tt::eq_band_of(knob)), 0, tt::EQ_TOP, label};
    else if (knob == tt::StripKnob::FILTER)
        out = SliderCell{true, tt::filter_knob(p, rig, id), 0, 0xFF, label};
    else
        out = SliderCell{true, *tt::knob_cell(p.instruments[static_cast<size_t>(id)], knob), 0, 0xFF, label};
}

// ─── The value written ───────────────────────────────────────────────────────────────────────────

void InputDispatcher::slider_write(const SliderMap& m, const SliderCell& cell, int value) {
    const InputAction set = InputAction::set_value(value);
    const auto        instrument = [&](int id) -> Instrument& {
        return host_.edit_project().instruments[static_cast<size_t>(id)];
    };
    const int by = value - cell.value;

    switch (m.kind) {
        case SliderKind::NONE: return;

        case SliderKind::DEST:
            host_.apply_mapped(songcore::MidiMapping{0, static_cast<uint8_t>(m.a), static_cast<uint8_t>(m.b), 0, 255},
                               value);
            break;

        case SliderKind::PANEL: {
            const int va = songcore::va_engine_index(host_.project().instruments[static_cast<size_t>(m.a)].instrumentType);
            for (int i = 0; va >= 0 && i < rack_panel(va).controlCount; ++i)
                if (rack_key(va, i) == m.key) pt::ui::rack_edit(instrument(m.a), i, set);
            host_.push_instrument(m.a);
            break;
        }

        case SliderKind::INSTRUMENT:
            instrument_.handle_input(instrument(m.a), m.b, m.c, set);
            host_.push_instrument(m.a);
            break;

        case SliderKind::MIXER:
            mixer_.handle_input(host_.edit_project(), m.a, m.b, set);
            host_.push_globals();
            break;

        case SliderKind::EFFECT: {
            const EffectInputResult r = effects_.handle_input(host_.edit_project(), m.a, set, m.b);
            if (r.instrument >= 0) host_.push_instrument(r.instrument);
            host_.push_globals();
            break;
        }

        case SliderKind::MODS:
            mods_.handle_input(instrument(m.a), m.c, m.b, set);
            host_.push_instrument(m.a);
            break;

        case SliderKind::EQ: {
            eq_.handle_input(host_.edit_project(), m.a, m.b, set);
            const songcore::EqBand& b =
                host_.project().eqPresets[static_cast<size_t>(m.a)].bands[static_cast<size_t>(m.b / 4)];
            host_.set_eq_band(m.a, m.b / 4, b.type, b.freq, b.gain, b.q);
            break;
        }

        case SliderKind::DRUM: {
            synth::drums::Patch& patch = instrument(m.a).drum;
            if (m.b == 0) {
                patch.accent = static_cast<uint8_t>(value);
                host_.push_instrument(m.a);
                break;
            }
            const int            v     = m.b - 1;
            int                  k     = 0;
            switch (drum_knob_at(v, m.c, k)) {
                case DrumKnob::LEVEL: patch.level[v] = static_cast<uint8_t>(value); break;
                case DrumKnob::TONE: patch.knob[v][k] = static_cast<uint8_t>(value); break;
                case DrumKnob::SWITCH:
                    patch.other = static_cast<uint16_t>((patch.other & ~(1u << v)) | (value ? 1u << v : 0u));
                    break;
                case DrumKnob::NONE: return;
            }
            host_.push_instrument(m.a);
            break;
        }

        // The table's own turns, so a fader does what the knob on the screen does.
        case SliderKind::TT_KNOB:
        case SliderKind::TT_DESK:
        case SliderKind::TT_LIVE:
        case SliderKind::TT_BOX:
            slider_write_table(m, cell, value, by);
            return;
    }
    mark_dirty_and_arm_autosave();
}

void InputDispatcher::slider_write_table(const SliderMap& m, const SliderCell& cell, int value, int by) {
    tt::State& t = s_.tabletop;
    if (!t.open) t.rig = slider_rig();

    if (m.kind == SliderKind::TT_KNOB) {
        const tt::DeviceKind kind = t.rig.device[m.a].kind;
        if (kind == tt::DeviceKind::CRATE)
            tabletopController_.tabletop_turn_crate(m.a, m.b / tt::KNOB_PER_PAD,
                                                    static_cast<tt::CrateKnob>(m.b % tt::KNOB_PER_PAD), by, 0,
                                                    /*reset=*/false);
        else if (m.b >= tt::KNOB_MACRO)
            tabletopController_.tabletop_macro_turn(m.a, m.b - tt::KNOB_MACRO, by, /*reset=*/false);
        else
            tabletopController_.tabletop_turn_knob(m.a, m.b, by, /*reset=*/false, /*to=*/value);
        if (!t.open) {   // with TABLETOP shut the knob is kept at once
            tabletopController_.tabletop_remember();
            t.used = -1;
        }
        return;
    }

    // The mixers and the boxes turn what is under their cursor: put it there, and back.
    const int      strip = t.strip, channel = t.channel, rack = t.rack, boxRow = t.boxRow, boxKnob = t.boxKnob,
              sendKnob = t.sendKnob;
    const tt::DeskRow deskRow = t.deskRow;
    const tt::LiveRow liveRow = t.liveRow;
    const tt::MixRow  mixRow  = t.mixRow;
    const auto        turn    = [&](int step) {
        if (m.kind == SliderKind::TT_DESK) tabletopController_.tabletop_desk_turn(step, false);
        else if (m.kind == SliderKind::TT_LIVE) tabletopController_.tabletop_live_turn(step, false);
        else tabletopController_.tabletop_box_turn(step, false);
    };
    bool there = true;
    if (m.kind == SliderKind::TT_DESK) {
        t.strip = m.a >= MIX_STRIP ? m.a : tt::STRIP_MIX;
        for (int i = 0; m.a < MIX_STRIP && i < tt::STRIPS; ++i)
            if (t.rig.input[i] == m.a) t.strip = i;
        there     = m.a >= MIX_STRIP || t.strip != tt::STRIP_MIX;
        t.deskRow = static_cast<tt::DeskRow>(m.b);
    } else if (m.kind == SliderKind::TT_LIVE) {
        t.channel = m.a;
        t.liveRow = static_cast<tt::LiveRow>(m.b);
        t.mixRow  = static_cast<tt::MixRow>(m.b);
    } else {
        t.rack   = m.a;
        t.boxRow = m.b;
        (m.b == 0 ? t.boxKnob : t.sendKnob) = m.c;
    }
    // An EQ knob turns in dB, 15 at most a turn; FILT stops in its middle on the way across.
    const bool eq = (m.kind == SliderKind::TT_DESK && m.b <= static_cast<int>(tt::DeskRow::LOW) && m.b > 0) ||
                    (m.kind == SliderKind::TT_LIVE && m.a != tt::LIVE_MIX &&
                     m.b <= static_cast<int>(tt::LiveRow::LOW) && m.b > 0) ||
                    (m.kind == SliderKind::TT_BOX && m.b == 0 &&
                     tt::box_eq_band(host_.project(), m.a, m.c) >= 0);
    for (int i = 0, now = cell.value; there && i < 4 && now != value; ++i) {
        int step = value - now;
        if (eq) step = std::clamp((step + (step > 0 ? tt::EQ_PER_DB / 2 : -tt::EQ_PER_DB / 2)) / tt::EQ_PER_DB, -15, 15);
        if (step == 0) break;
        turn(step);
        const int was = now;
        now           = slider_cell(m).value;
        if (now == was) break;
    }
    t.strip = strip, t.channel = channel, t.rack = rack, t.boxRow = boxRow, t.boxKnob = boxKnob;
    t.sendKnob = sendKnob, t.deskRow = deskRow, t.liveRow = liveRow, t.mixRow = mixRow;
}

// ─── What is under the cursor ────────────────────────────────────────────────────────────────────

SliderMap InputDispatcher::slider_target_here() const {
    const Project& p = *s_.project;
    const auto     make = [](SliderKind kind, int a, int b = 0, int c = 0, std::string key = "") {
        return SliderMap{kind, a, b, c, std::move(key)};
    };
    const auto dest = [&](const songcore::MapTarget& t) { return make(SliderKind::DEST, static_cast<int>(t.id), t.scope); };

    if (send_editor_on_top()) {
        if (const songcore::MapTarget t = map_target(); t.named()) return dest(t);
        return make(SliderKind::EFFECT, s_.sendEditor.cursorRow, s_.currentInstrument);
    }
    if (s_.eq.isOpen) return make(SliderKind::EQ, s_.eq.slotIndex, s_.eq.cursorRow);

    if (const OverlayRow* top = top_overlay(s_); top && top->id == Overlay::PAGE) {
        const tt::State& t = s_.tabletop;
        if (t.screen == tt::Screen::MACRO && t.device < t.rig.count) {
            const tt::Macro& macro = t.rig.device[t.device].macro[t.cursor().macro];
            const int        at    = t.macroRow - 1;
            return make(SliderKind::TT_KNOB, t.device,
                        at >= 0 && at < macro.count ? macro.target[at].knob : tt::KNOB_MACRO + t.cursor().macro);
        }
        if (t.panel()) {
            const tt::Device&     d = t.rig.device[t.device];
            const tt::DeviceView& v = t.cursor();
            if (v.row == tt::Row::MACRO) return make(SliderKind::TT_KNOB, t.device, tt::KNOB_MACRO + v.macro);
            if (v.row != tt::Row::KNOBS && !t.editing_lane()) return {};
            if (d.kind == tt::DeviceKind::DRUM)   // -1: no turn has made the instrument yet (slider_move)
                return make(SliderKind::DRUM, d.instrument, v.ac ? 0 : tt::PAD_VOICE[v.pad] + 1,
                            v.knob == 0 ? DRUM_COL_LEVEL : DRUM_COL_KNOB + v.knob - 1);
            if (d.kind != tt::DeviceKind::CRATE) return make(SliderKind::TT_KNOB, t.device, v.knob);
            if (v.knob >= static_cast<int>(tt::CrateKnob::SAMPLE)) return {};
            return make(SliderKind::TT_KNOB, t.device, v.pad * tt::KNOB_PER_PAD + v.knob);
        }
        if (t.screen == tt::Screen::BOX) return make(SliderKind::TT_BOX, t.rack, t.boxRow, t.boxRow ? t.sendKnob : t.boxKnob);
        if (t.desk() && t.live() && !tt::on_returns_page(t.strip)) {
            if (t.channel == tt::LIVE_MIX) return make(SliderKind::TT_LIVE, t.channel, static_cast<int>(t.mixRow));
            return make(SliderKind::TT_LIVE, t.channel, static_cast<int>(t.liveRow));
        }
        if (t.desk())
            return make(SliderKind::TT_DESK,
                        tt::is_mix_strip(t.strip)  ? MIX_STRIP
                        : t.strip >= tt::STRIPS    ? t.strip   // a return's
                                                   : t.strip_track(),
                        static_cast<int>(t.desk_row()));
        return {};
    }
    if (modal_backdrop_active(s_) || top_overlay(s_)) return {};

    if (const songcore::MapTarget t = map_target(); t.named()) return dest(t);
    const int id = s_.currentInstrument;
    switch (s_.currentScreen) {
        case ScreenType::INSTRUMENT: {
            const Instrument& ins = p.instruments[static_cast<size_t>(id)];
            return make(SliderKind::INSTRUMENT, id, s_.instrumentCursor.row, s_.instrumentCursor.column,
                        std::to_string(static_cast<int>(ins.instrumentType)));
        }
        case ScreenType::INST_POOL: {
            using songcore::MapDestId;
            const MapDestId column[] = {MapDestId::NONE, MapDestId::INS_VOL, MapDestId::INS_REV, MapDestId::INS_DLY};
            if (s_.poolCursorColumn < 1 || s_.poolCursorColumn > 3) return {};
            return make(SliderKind::DEST, static_cast<int>(column[s_.poolCursorColumn]), id);
        }
        case ScreenType::RACK: {
            const int va = songcore::va_engine_index(p.instruments[static_cast<size_t>(id)].instrumentType);
            if (va < 0 || s_.rack.button >= 0 || s_.rack.step >= 0) return {};
            return make(SliderKind::PANEL, id, 0, 0, rack_key(va, s_.rackCursor[va]));
        }
        case ScreenType::MIXER: return make(SliderKind::MIXER, s_.mixerMasterRow, s_.mixerCursorColumn);
        case ScreenType::EFFECTS: return make(SliderKind::EFFECT, s_.effectsCursorRow, id);
        case ScreenType::MODS: return make(SliderKind::MODS, id, s_.modCursorRow, s_.modCursorPair * 2 + s_.modCursorSide);
        case ScreenType::BOOM: return make(SliderKind::DRUM, id, s_.drumCursor.row, s_.drumCursor.column);
        default: return {};
    }
}

// ─── A fader moved ───────────────────────────────────────────────────────────────────────────────

void InputDispatcher::slider_move(int i, int pos) {
    if (i < 0 || i >= songcore::SLIDERS) return;
    SliderState& st  = s_.sliders;
    const int    old = st.pos[i];
    pos              = std::clamp(pos, 0, SLIDER_TOP);
    if (pos == old) return;
    st.pos[i] = pos;

    const std::string who = "SLIDER " + std::to_string(i + 1);
    const SliderMap   m   = host_.project().sliders[i];

    if (s_.rHeld) {
        // BOOM's knobs on the table, before a turn has made its instrument: mapping one makes it.
        if (s_.tabletop.open && s_.tabletop.panel() && s_.tabletop.cursor().row == tt::Row::KNOBS &&
            s_.tabletop.rig.device[s_.tabletop.device].kind == tt::DeviceKind::DRUM)
            tabletopController_.tabletop_instrument();
        const SliderMap target = slider_target_here();
        if (target.kind == SliderKind::NONE || !slider_cell(target).ok) {
            set_status(s_, "NOTHING HERE TO MAP", false);
            return;
        }
        st.engaged[i] = false;
        if (target == m) return;
        // The table's targets name its devices, so the song keeps the table with them.
        if (s_.tabletop.open && target.kind >= SliderKind::TT_KNOB) tabletopController_.tabletop_save_layout();
        host_.edit_project().sliders[i] = target;
        set_status(s_, who + ": " + slider_cell(target).name, true);
        mark_dirty_and_arm_autosave();
        return;
    }
    if (s_.lHeld) {
        if (m.kind == SliderKind::NONE) return;
        host_.edit_project().sliders[i] = SliderMap{};
        st.engaged[i] = false;
        set_status(s_, who + " IS FREE", true);
        mark_dirty_and_arm_autosave();
        return;
    }
    if (m.kind == SliderKind::NONE) {
        set_status(s_, who + ": HOLD R TO MAP", false);
        return;
    }
    SliderCell cell = slider_cell(m);
    if (!cell.ok) {
        set_status(s_, who + " HAS NO KNOB", false);
        return;
    }
    if (st.held[i] != m || cell.value != st.last[i]) st.engaged[i] = false;
    const int at = slider_place(cell);
    if (!st.engaged[i])
        st.engaged[i] = at >= std::min(old, pos) - SLIDER_PICKUP && at <= std::max(old, pos) + SLIDER_PICKUP;
    if (!st.engaged[i]) {
        set_status(s_, who + ": MOVE " + (pos < at ? "UP" : "DOWN") + " TO " + songcore::hex2(cell.value), false);
        return;
    }
    const int want = cell.lo + (pos * (cell.hi - cell.lo) + SLIDER_TOP / 2) / SLIDER_TOP;
    // While a knob lane records, the step may hold another value than the knob.
    const bool lane = m.kind == SliderKind::TT_KNOB && tabletopController_.tabletop_lane_records(m.a);
    if (want != cell.value || lane) slider_write(m, cell, want);
    cell       = slider_cell(m);
    st.last[i] = cell.value;
    st.held[i] = m;
    if (cell.ok) set_status(s_, cell.name + " " + slider_text(cell.value), true);
}

// Where a fader stands on the cell's value.
int InputDispatcher::slider_place(const SliderCell& cell) {
    const int span = cell.hi - cell.lo;
    return span <= 0 ? 0 : (std::clamp(cell.value - cell.lo, 0, span) * SLIDER_TOP + span / 2) / span;
}

std::string InputDispatcher::slider_text(int value) {
    return value < 0 ? "-" + std::to_string(-value) : songcore::hex2(value);
}

SliderFace InputDispatcher::slider_face(int i) {
    SliderFace face;
    const SliderState& st = s_.sliders;
    const SliderMap&   m  = host_.project().sliders[i];
    face.pos    = st.pos[i];
    face.mapped = m.kind != SliderKind::NONE;
    if (!face.mapped) return face;
    const SliderCell cell = slider_cell(m);
    if (!cell.ok) return face;
    face.name  = cell.name;
    face.value = slider_text(cell.value);
    const int at = slider_place(cell);
    const bool has = (st.engaged[i] && st.held[i] == m && st.last[i] == cell.value) ||
                     std::abs(at - st.pos[i]) <= SLIDER_PICKUP;
    if (!has) face.pickup = at;
    return face;
}

// A device left the table: the faders on it are free, the ones on later devices follow them down.
void InputDispatcher::sliders_drop_device(int device) {
    for (int i = 0; i < songcore::SLIDERS; ++i) {
        const SliderMap m = host_.project().sliders[i];
        int             SliderMap::*at = m.kind == SliderKind::TT_KNOB ? &SliderMap::a
                                         : m.kind == SliderKind::TT_BOX && m.b == 1 ? &SliderMap::c
                                                                                    : nullptr;
        if (!at || m.*at < device) continue;
        SliderMap& own = host_.edit_project().sliders[i];
        if (own.*at == device) own = SliderMap{};
        else --(own.*at);
    }
}

}  // namespace pt::ui
