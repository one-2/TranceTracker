#pragma once

// The send bus types after DELAY: one table drives their `.ptp` keys, editor cells and names.
// ⚠️ A cell's place in its row is its identity in the engine and the editor: append, never insert.

#include <cstddef>

#include "send_cells.h"

namespace songcore {

struct BusFxParam {
    const char*        label;   // EFFECTS, 4 characters at most
    const char*        key;     // `.ptp`, unique among all of a bus's keys
    int                def;
    const char* const* names;   // null = a byte 00-FF; else a list, `count` long
    int                count;
};

struct BusFxType {
    int         type;
    const char* name;     // the `+` list and the section header
    char        letter;   // MIXER's return name, before the bus number
    int         params;
    BusFxParam  param[BUS_FX_PARAMS];
};

inline constexpr const char* BUS_FILTER_MODES[] = {"LP", "HP"};

inline constexpr const char* BUS_CHORUS_MODES[] = {"I", "II", "I+II"};

inline constexpr BusFxType BUS_FX_TYPES[] = {
    {BUS_FILTER, "FILTER", 'F', 4,
     {{"MODE", "filterMode", 0, BUS_FILTER_MODES, 2},
      {"CUT", "filterCutoff", 0x80, nullptr, 256},
      {"RES", "filterRes", 0x40, nullptr, 256},
      {"DRIV", "filterDrive", 0x00, nullptr, 256}}},
    {BUS_COMP, "COMP", 'C', 5,
     {{"THR", "compThresh", 0xA0, nullptr, 256},
      {"RAT", "compRatio", 0xC0, nullptr, 256},
      {"ATK", "compAttack", 0x80, nullptr, 256},
      {"REL", "compRelease", 0x80, nullptr, 256},
      {"GAIN", "compGain", 0x20, nullptr, 256}}},
    {BUS_CHORUS, "CHORUS", 'H', 1,
     {{"MODE", "chorusMode", 0, BUS_CHORUS_MODES, 3}}},
    {BUS_FLANGER, "FLANGER", 'L', 4,
     {{"RATE", "flangeRate", 0x60, nullptr, 256},
      {"DPTH", "flangeDepth", 0x80, nullptr, 256},
      {"FDBK", "flangeFeedback", 0xC0, nullptr, 256},
      {"MAN", "flangeManual", 0x80, nullptr, 256}}},
    {BUS_PREAMP, "PREAMP", 'P', 3,
     {{"DRIV", "preampDrive", 0x60, nullptr, 256},
      {"TONE", "preampTone", 0xC0, nullptr, 256},
      {"LVL", "preampLevel", 0x80, nullptr, 256}}},
};

/** The table row of a type, or null for empty, reverb, delay and a type this build does not know. */
inline const BusFxType* bus_fx_type(int type) {
    for (const BusFxType& t : BUS_FX_TYPES)
        if (t.type == type) return &t;
    return nullptr;
}

inline BusFxCells bus_fx_defaults(int type) {
    BusFxCells out{};
    if (const BusFxType* t = bus_fx_type(type))
        for (int i = 0; i < t->params; ++i) out[static_cast<std::size_t>(i)] = t->param[i].def;
    return out;
}

inline int bus_fx_clamp(const BusFxParam& p, int v) {
    return v < 0 ? 0 : (v >= p.count ? p.count - 1 : v);
}

// ─── CPU cost ────────────────────────────────────────────────────────────────────────────────────
// ⚠️ ASSUMED, not measured: rough units of audio-thread time per bus, to hold against a platform's
// budget (ui/platform_caps.h). A reverb is priced for its dearest algorithm.
inline constexpr int bus_cost(int type) {
    switch (type) {
        case BUS_REVERB:  return 24;
        case BUS_DELAY:   return 8;
        case BUS_FILTER:  return 6;
        case BUS_COMP:    return 6;
        case BUS_CHORUS:  return 8;
        case BUS_FLANGER: return 6;
        case BUS_PREAMP:  return 12;
        default:          return 0;
    }
}

// No budget: what an engine nobody has told runs every bus.
inline constexpr int BUS_BUDGET_NONE = 1 << 20;

}  // namespace songcore
