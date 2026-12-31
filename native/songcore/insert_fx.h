#pragma once

// The box in a mixer strip's insert jack (TABLETOP): one of the engine's effects with its own knobs.
// ⚠️ The type and a knob's place are saved in the `.ptp`: append, never insert.

#include "bus_fx.h"

namespace songcore {

inline constexpr int INSERT_NONE = 0, INSERT_COMP = 1, INSERT_LIMIT = 2, INSERT_CRUSH = 3, INSERT_DIST = 4,
                     INSERT_OTT = 5, INSERT_DUST = 6, INSERT_TYPE_LAST = INSERT_DUST;

struct Insert {
    int        type = INSERT_NONE;
    BusFxCells fx{};   // its knobs, by place
};
inline bool operator==(const Insert& a, const Insert& b) { return a.type == b.type && a.fx == b.fx; }
inline bool operator!=(const Insert& a, const Insert& b) { return !(a == b); }

struct InsertKnob {
    const char* label;
    int         def;
    int         count;   // values 0..count-1
};
struct InsertType {
    const char* name;
    int         knobs;
    InsertKnob  knob[BUS_FX_PARAMS];
};

// By type, from INSERT_COMP. COMP's knobs are the COMP bus's.
inline constexpr InsertType INSERT_TYPES[INSERT_TYPE_LAST] = {
    {"COMP", 5, {{"THR", 0xA0, 256}, {"RAT", 0xC0, 256}, {"ATK", 0x80, 256}, {"REL", 0x80, 256}, {"GAIN", 0x20, 256}}},
    {"LIMIT", 1, {{"GAIN", 0x00, 256}}},
    {"CRUSH", 2, {{"BITS", 0x4, 16}, {"RATE", 0x2, 16}}},
    {"DIST", 1, {{"DRIV", 0x60, 256}}},
    {"OTT", 1, {{"DPTH", 0x80, 256}}},
    {"DUST", 1, {{"DPTH", 0x80, 256}}},
};

/** The table row of a type, or null for none and a type this build does not know. */
inline const InsertType* insert_type(int type) {
    return type > INSERT_NONE && type <= INSERT_TYPE_LAST ? &INSERT_TYPES[type - 1] : nullptr;
}

/** A box as it comes: every knob at its default. */
inline Insert insert_box(int type) {
    Insert out;
    out.type = type;
    if (const InsertType* t = insert_type(type))
        for (int i = 0; i < t->knobs; ++i) out.fx[static_cast<std::size_t>(i)] = t->knob[i].def;
    return out;
}

}  // namespace songcore
