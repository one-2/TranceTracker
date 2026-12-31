#pragma once

// The mixer strips of the send returns and of MIX. A return's strip writes its bus, MIX's the song's
// master values. In the signal's order: DRIVE, HI MID LOW, FILT, the PRE sends, the fader, PAN, the
// POST sends. MIX has no sends. Nothing here draws.

#include <algorithm>
#include <string>
#include <vector>

#include "songcore/bus_fx.h"
#include "tabletop/strip.h"

namespace pt::tabletop {

// Where the mixer's cursor is (State::strip). A page is eight strips and MIX: the channels (0..7, then
// STRIP_MIX), then the returns (STRIP_RETURN + bus, then STRIP_MIX_RETURNS, the same MIX).
inline constexpr int STRIP_RETURN      = 9;
inline constexpr int STRIP_MIX_RETURNS = STRIP_RETURN + songcore::BUS_COUNT;

inline bool on_returns_page(int strip) { return strip >= STRIP_RETURN; }
inline bool is_mix_strip(int strip) { return strip == 8 || strip == STRIP_MIX_RETURNS; }
// The bus of a return's strip, or -1.
inline int strip_bus(int strip) { return strip >= STRIP_RETURN && strip < STRIP_MIX_RETURNS ? strip - STRIP_RETURN : -1; }

// The strip `by` along, over the empty AUX.
inline int strip_step(const songcore::Project& p, int strip, int by) {
    do strip = (strip + by + STRIP_MIX_RETURNS + 1) % (STRIP_MIX_RETURNS + 1);
    while (strip_bus(strip) >= 0 && !songcore::bus_exists(p, strip_bus(strip)));
    return strip;
}

inline bool is_bus_send(StripKnob k) { return k == StripKnob::REV || k == StripKnob::DEL; }

// In the functions below, `bus` is a return's bus, or -1 for MIX.
inline const int* strip_eq_ref(const songcore::Project& p, int bus) {
    return bus < 0 ? &p.masterEqSlot : &p.fxSlots[static_cast<size_t>(bus)].eqSlot;
}
inline int* strip_eq_ref(songcore::Project& p, int bus) {
    return bus < 0 ? &p.masterEqSlot : &p.fxSlots[static_cast<size_t>(bus)].eqSlot;
}
inline int& strip_drive(songcore::Project& p, int bus) {
    return bus < 0 ? p.masterDrive : p.fxSlots[static_cast<size_t>(bus)].drive;
}
inline int& strip_filter(songcore::Project& p, int bus) {
    return bus < 0 ? p.masterFilter : p.fxSlots[static_cast<size_t>(bus)].filter;
}
inline int& strip_pan(songcore::Project& p, int bus) {
    return bus < 0 ? p.masterPan : p.fxSlots[static_cast<size_t>(bus)].pan;
}
// The return's level is its box's RET.
inline int& strip_fader(songcore::Project& p, int bus) {
    if (bus < 0) return p.masterVolume;
    if (bus == songcore::BUS_REV) return p.reverbWet;
    if (bus == songcore::BUS_DEL) return p.delayWet;
    return p.fxSlots[static_cast<size_t>(bus)].wet;
}
inline int strip_fader_default(int bus) { return bus < 0 ? 0xFF : 0x80; }
inline bool* strip_mute(songcore::Project& p, int bus) {
    return bus < 0 ? nullptr : songcore::mix_channel_mute(p, songcore::MIX_CH_REVERB + bus);
}
// What the return sends to REV (`to` 0) or DEL (1); -1 into itself.
inline int strip_send(const songcore::Project& p, int bus, int to) {
    if (bus == to) return -1;
    if (bus == songcore::BUS_DEL && to == songcore::BUS_REV) return p.delay.reverbSend;
    return p.fxSlots[static_cast<size_t>(bus)].send[static_cast<size_t>(to)];
}

struct StripTurned {
    bool             changed = false;
    std::vector<int> presets;   // the engine needs these EQ presets again
    std::string      refused;
};

// Knob `k`, or the fader (`k` = KNOB_COUNT), of a return's strip or MIX's: `by`, back to its default, or
// (`step`) an EQ band's next point.
inline StripTurned turn_strip(songcore::Project& p, int bus, int k, int by, bool reset, bool step) {
    StripTurned     out;
    const StripKnob knob = static_cast<StripKnob>(k);
    const bool      fader = k == KNOB_COUNT;
    if (!fader && is_eq_knob(knob)) {
        Turned t = turn_eq_refs(p, {strip_eq_ref(p, bus)}, eq_band_of(knob), by, reset, step);
        out.changed = t.any();
        out.presets = std::move(t.presets);
        out.refused = std::move(t.refused);
        return out;
    }
    if (step || (!fader && knob == StripKnob::TRIM) || (bus < 0 && !fader && is_bus_send(knob))) return out;
    if (!fader && is_bus_send(knob)) {
        const int to  = knob == StripKnob::REV ? songcore::BUS_REV : songcore::BUS_DEL;
        const int was = strip_send(p, bus, to);
        if (was < 0) {
            out.refused = "NOT INTO ITSELF";
            return out;
        }
        const int now = reset ? 0 : std::clamp(was + by, 0, 0xFF);
        if (now == was) return out;
        out.changed = songcore::set_bus_send(p, bus, to, now);
        if (!out.changed) out.refused = "THAT MAKES A LOOP";
        return out;
    }
    int& value = fader                       ? strip_fader(p, bus)
                 : knob == StripKnob::FILTER ? strip_filter(p, bus)
                                             : strip_pan(p, bus);
    const int def = fader ? strip_fader_default(bus) : songcore::KNOB_MID;
    const int now = reset                                ? def
                    : !fader && knob == StripKnob::FILTER ? filter_turn(value, by)
                                                         : std::clamp(value + by, 0, 0xFF);
    out.changed = now != value;
    value       = now;
    return out;
}

// A box's short name, 5 letters for a strip.
inline std::string strip_box_name(const songcore::Project& p, int bus) {
    if (bus == songcore::BUS_REV) return "REV";
    if (bus == songcore::BUS_DEL) return "DEL";
    const int type = p.fxSlots[static_cast<size_t>(bus)].type;
    if (type == songcore::BUS_REVERB) return "REVRB";
    if (type == songcore::BUS_DELAY) return "DELAY";
    const songcore::BusFxType* t = songcore::bus_fx_type(type);
    return std::string(t ? t->name : "BOX").substr(0, 5);
}

}  // namespace pt::tabletop
