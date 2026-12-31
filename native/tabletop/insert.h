#pragma once

// The insert jack of every mixer strip, and the box in it (docs/TABLETOP.md). `at` names the jack: a
// DESK 8 strip 0..7, a return or MIX as tabletop/returns.h numbers them, or INSERT_LIVE + a LIVE 4
// channel. LIMIT on MIX is the song's master limiter, and its GAIN the tracker's LIM. Nothing here draws.

#include <string>

#include "songcore/insert_fx.h"
#include "tabletop/returns.h"

namespace pt::tabletop {

inline constexpr int INSERT_LIVE = 100;
// What the shelf says of each box, by type from INSERT_COMP.
inline constexpr const char* INSERT_WORDS[songcore::INSERT_TYPE_LAST] = {
    "EVENS THE LEVEL",     "STOPS LOUD PEAKS",     "LESS BITS, LOWER RATE",
    "INSTRUMENT: DRIVE",   "OTT: HARD 3 BAND COMP", "DUST: OLD TAPE SOUND"};

inline songcore::Insert insert_at(const songcore::Project& p, const Rig& rig, int at) {
    if (at >= INSERT_LIVE) return rig.insert[at - INSERT_LIVE];
    if (is_mix_strip(at)) {
        // LIM turned up on the tracker's MIXER brings the limiter back into an empty jack.
        if (p.masterInsert.type == songcore::INSERT_NONE && p.limiterPreGain > 0)
            return songcore::insert_box(songcore::INSERT_LIMIT);
        return p.masterInsert;
    }
    if (const int bus = strip_bus(at); bus >= 0) return p.fxSlots[static_cast<size_t>(bus)].insert;
    return p.tracks[static_cast<size_t>(rig.input[at])].insert;
}

inline void put_insert(songcore::Project& p, Rig& rig, int at, const songcore::Insert& box) {
    if (at >= INSERT_LIVE) {
        rig.insert[at - INSERT_LIVE] = box;
        apply_drives(p, rig);   // and into the channel's tracks
    } else if (is_mix_strip(at)) {
        p.masterInsert = box;
        if (box.type != songcore::INSERT_LIMIT) p.limiterPreGain = 0;
    } else if (const int bus = strip_bus(at); bus >= 0) {
        p.fxSlots[static_cast<size_t>(bus)].insert = box;
    } else {
        p.tracks[static_cast<size_t>(rig.input[at])].insert = box;
    }
}

// ─── The box's knobs ─────────────────────────────────────────────────────────────────────────────

inline bool insert_is_master_limit(int at, int type) {
    return at < INSERT_LIVE && is_mix_strip(at) && type == songcore::INSERT_LIMIT;
}

inline int insert_value(const songcore::Project& p, const Rig& rig, int at, int knob) {
    const songcore::Insert box = insert_at(p, rig, at);
    if (insert_is_master_limit(at, box.type)) return p.limiterPreGain;
    return box.fx[static_cast<size_t>(knob) % box.fx.size()];
}

inline void set_insert_value(songcore::Project& p, Rig& rig, int at, int knob, int value) {
    songcore::Insert box = insert_at(p, rig, at);
    if (insert_is_master_limit(at, box.type)) {
        p.limiterPreGain = value;
        p.masterInsert   = box;
        return;
    }
    box.fx[static_cast<size_t>(knob) % box.fx.size()] = value;
    put_insert(p, rig, at, box);
}

// The value in words: two hex digits, one for a knob of 16 places.
inline std::string insert_text(int value, int count) {
    return count <= 16 ? songcore::hex2(value).substr(1) : songcore::hex2(value);
}

// The strip the jack is on: T3, BASS, REV, MIX.
inline std::string insert_strip_name(const songcore::Project& p, const Rig& rig, int at) {
    if (at >= INSERT_LIVE) return CHANNEL_NAMES[at - INSERT_LIVE];
    if (is_mix_strip(at)) return "MIX";
    if (const int bus = strip_bus(at); bus >= 0) return strip_box_name(p, bus);
    return "T" + std::to_string(rig.input[at] + 1);
}

}  // namespace pt::tabletop
