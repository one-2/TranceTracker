#pragma once

// The effect boxes of the tabletop (docs/TABLETOP.md): the song's send buses. REV and DEL are always
// there; up to six more go on the mixer's AUX inputs. A box's knobs are its bus's own values, and a
// send is the value of the instruments of a device. Nothing here draws.

#include <algorithm>
#include <string>

#include "songcore/bus_fx.h"
#include "songcore/model.h"
#include "tabletop/rig.h"

namespace pt::tabletop {

inline constexpr int RACK_SLOTS = songcore::BUS_COUNT;   // by bus number: REV, DEL, AUX 1..6
inline constexpr int RACK_COLUMNS = 4;

// The boxes the shelf offers, and a few words on each. No PREAMP: every channel has DRIVE. An older
// song's PREAMP stays on the rack and sounds as it did.
inline constexpr int BOX_KINDS = 6;
inline constexpr int BOX_TYPE[BOX_KINDS] = {songcore::BUS_FILTER,  songcore::BUS_COMP,   songcore::BUS_CHORUS,
                                            songcore::BUS_FLANGER, songcore::BUS_MVERB,
                                            songcore::BUS_BBD};
inline constexpr const char* BOX_WORDS[BOX_KINDS] = {"LOW OR HIGH PASS", "EVENS THE LEVEL", "THICK AND WIDE",
                                                     "A JET SWEEP",      "MVERB: BIG REVERB",
                                                     "BBD: OLD ECHO"};

inline std::string box_name(const songcore::Project& p, int bus) {
    if (bus == songcore::BUS_REV) return "REV";
    if (bus == songcore::BUS_DEL) return "DEL";
    if (!songcore::bus_exists(p, bus)) return "";
    const int type = p.fxSlots[static_cast<size_t>(bus)].type;
    if (type == songcore::BUS_REVERB) return "REVERB";
    if (type == songcore::BUS_DELAY) return "DELAY";
    const songcore::BusFxType* t = songcore::bus_fx_type(type);
    return t ? t->name : "BOX";
}

// The first AUX with nothing on it, or -1.
inline int free_aux(const songcore::Project& p) {
    for (int bus = songcore::BUS_EXTRA_FIRST; bus < songcore::BUS_COUNT; ++bus)
        if (p.fxSlots[static_cast<size_t>(bus)].type == songcore::BUS_EMPTY) return bus;
    return -1;
}

// ─── The knobs ───────────────────────────────────────────────────────────────────────────────────
// The type's own, then DRIVE and RET: what the box gives back. A knob's number is what a saved slider
// names, so RET keeps the one after the type's and DRIVE is last; on the screen DRIVE stands before RET.

inline const songcore::BusFxType* box_fx(const songcore::Project& p, int bus) {
    if (bus < songcore::BUS_EXTRA_FIRST || !songcore::bus_exists(p, bus)) return nullptr;
    return songcore::bus_fx_type(p.fxSlots[static_cast<size_t>(bus)].type);
}

inline int box_knobs(const songcore::Project& p, int bus) {
    const songcore::BusFxType* t = box_fx(p, bus);
    return (t ? t->params : 0) + 2;
}

inline int  box_return(const songcore::Project& p, int bus) { return box_knobs(p, bus) - 2; }
inline bool box_is_return(const songcore::Project& p, int bus, int knob) { return knob == box_return(p, bus); }
inline bool box_is_drive(const songcore::Project& p, int bus, int knob) { return knob == box_return(p, bus) + 1; }

// The knob at a place on the screen, and the place of a knob: the same swap of the last two.
inline int box_knob_at(const songcore::Project& p, int bus, int place) {
    const int ret = box_return(p, bus);
    return place == ret ? ret + 1 : place == ret + 1 ? ret : place;
}

inline const char* box_knob_name(const songcore::Project& p, int bus, int knob) {
    if (box_is_drive(p, bus, knob)) return "DRIV";
    return box_is_return(p, bus, knob) ? "RET" : box_fx(p, bus)->param[knob].label;
}

// How many values the knob has.
inline int box_knob_count(const songcore::Project& p, int bus, int knob) {
    if (box_is_return(p, bus, knob) || box_is_drive(p, bus, knob)) return 256;
    const songcore::BusFxType* t = box_fx(p, bus);
    if (t->type == songcore::BUS_MVERB && knob == songcore::BUS_MVERB_PROG)
        return songcore::bus_mverb_programs(p.fxSlots[static_cast<size_t>(bus)].fx[0]);
    return t->param[knob].count;
}

inline int* box_value(songcore::Project& p, int bus, int knob) {
    songcore::BusSlot& slot = p.fxSlots[static_cast<size_t>(bus) % p.fxSlots.size()];
    if (box_is_drive(p, bus, knob)) return &slot.drive;
    if (!box_is_return(p, bus, knob)) return &slot.fx[static_cast<size_t>(knob) % slot.fx.size()];
    if (bus == songcore::BUS_REV) return &p.reverbWet;
    if (bus == songcore::BUS_DEL) return &p.delayWet;
    return &slot.wet;
}

inline int box_value(const songcore::Project& p, int bus, int knob) {
    return *box_value(const_cast<songcore::Project&>(p), bus, knob);
}

inline int box_default(const songcore::Project& p, int bus, int knob) {
    if (box_is_drive(p, bus, knob)) return 0;
    return box_is_return(p, bus, knob) ? 0x80 : box_fx(p, bus)->param[knob].def;
}

// The value in words: a list's name, else two hex digits.
inline std::string box_text(const songcore::Project& p, int bus, int knob) {
    const int v = box_value(p, bus, knob);
    if (!box_is_return(p, bus, knob) && !box_is_drive(p, bus, knob)) {
        const songcore::BusFxParam& param = box_fx(p, bus)->param[knob];
        if (param.names) return param.names[songcore::bus_fx_clamp(param, v)];
        if (box_fx(p, bus)->type == songcore::BUS_BBD && knob == 0) return songcore::bus_bbd_time_text(v);
    }
    return songcore::hex2(v);
}

// ─── The sends ───────────────────────────────────────────────────────────────────────────────────

inline int& send_of(songcore::Instrument& ins, int bus) {
    if (bus == songcore::BUS_REV) return ins.reverbSend;
    if (bus == songcore::BUS_DEL) return ins.delaySend;
    return ins.fxSends[static_cast<size_t>(bus - songcore::BUS_EXTRA_FIRST)];
}

// The instruments a device plays; none for one that has not made its sound yet.
inline std::vector<int> device_sounds(const Device& d) {
    std::vector<int> out;
    if (d.kind == DeviceKind::CRATE) {
        for (const int id : d.pads)
            if (id >= 0) out.push_back(id);
    } else if (d.instrument >= 0) {
        out.push_back(d.instrument);
    }
    return out;
}

// What the device sends to the box: its first instrument's value, or -1.
inline int device_send(const songcore::Project& p, const Device& d, int bus) {
    const std::vector<int> ids = device_sounds(d);
    if (ids.empty() || d.kind == DeviceKind::MIDI) return -1;   // MIDI OUT makes no sound here
    return send_of(const_cast<songcore::Instrument&>(p.instruments[static_cast<size_t>(ids.front())]), bus);
}

}  // namespace pt::tabletop
