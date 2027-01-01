#pragma once

// The send bus types after DELAY: one table drives their `.ptp` keys, editor cells and names.
// ⚠️ A cell's place in its row is its identity in the engine and the editor: append, never insert.

#include <cmath>
#include <cstddef>
#include <string>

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

inline constexpr const char* BUS_MVERB_UNITS[] = {"I", "II", "FEX"};
inline constexpr const char* BUS_MVERB_DEFEAT_NAMES[] = {"OFF", "ON"};

// MVERB's program names, per unit, from midiverb_emulator (../effects/vendor/midiverb/README.md).
inline constexpr const char* BUS_MVERB_NAMES_I[] = {
#include "../effects/vendor/midiverb/names-midiverb.h"
};
inline constexpr const char* BUS_MVERB_NAMES_II[] = {
#include "../effects/vendor/midiverb/names-midiverb2.h"
};
inline constexpr const char* BUS_MVERB_NAMES_FEX[] = {
#include "../effects/vendor/midiverb/names-midifex.h"
};
static_assert(sizeof BUS_MVERB_NAMES_I / sizeof BUS_MVERB_NAMES_I[0] == 64 &&
              sizeof BUS_MVERB_NAMES_II / sizeof BUS_MVERB_NAMES_II[0] == 100 &&
              sizeof BUS_MVERB_NAMES_FEX / sizeof BUS_MVERB_NAMES_FEX[0] == 64);
inline constexpr int BUS_MVERB_PROG = 1;   // the PROG cell's place

inline constexpr int BUS_MVERB_DEFEAT = 3;   // the DEFEAT cell's place
/** The MidiVerb (I) has a DEFEAT button (owner's manual, "OPERATION"). The other two: not verified. */
inline constexpr bool bus_mverb_has_defeat(int unit) { return unit == 0; }
/** The ROM program DEFEAT runs on I: the one after its 63 programs. */
inline constexpr int BUS_MVERB_DEFEAT_PROGRAM = 63;

/** How many programs a unit has. */
inline constexpr int bus_mverb_programs(int unit) { return unit == 1 ? 100 : unit == 0 ? 63 : 64; }
/** The number the unit gives its first program: II counts from 0, I and FEX from 1. */
inline constexpr int bus_mverb_first(int unit) { return unit == 1 ? 0 : 1; }
/** A program's name; `unit` and `index` clamp. */
inline const char* bus_mverb_name(int unit, int index) {
    const int u = unit < 0 ? 0 : (unit > 2 ? 2 : unit);
    const int i = index < 0 ? 0 : (index >= bus_mverb_programs(u) ? bus_mverb_programs(u) - 1 : index);
    return u == 0 ? BUS_MVERB_NAMES_I[i] : u == 1 ? BUS_MVERB_NAMES_II[i] : BUS_MVERB_NAMES_FEX[i];
}

// BBD's TIME cell: 80 to 2000 ms in equal ratios. ⚠️ BYOD's knob starts at 20. The line's CPU cost goes
// up as TIME goes down (bus_cost), and under 30 ms BYOD's clock limit moves the echo off its time.
inline float bus_bbd_ms(int cell) { return 80.0f * std::pow(25.0f, static_cast<float>(cell) / 255.0f); }
/** The same in at most five characters: `361MS`, `1.25S`. */
inline std::string bus_bbd_time_text(int cell) {
    const int ms = static_cast<int>(std::lround(bus_bbd_ms(cell)));
    if (ms < 1000) return std::to_string(ms) + "MS";
    const int hundredths = (ms + 5) / 10;
    return std::to_string(hundredths / 100) + "." + std::to_string(hundredths / 10 % 10) +
           std::to_string(hundredths % 10) + "S";
}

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
    {BUS_MVERB, "MVERB", 'M', 4,
     {{"UNIT", "mverbUnit", 1, BUS_MVERB_UNITS, 3},
      {"PROG", "mverbProgram", 5, nullptr, 100},   // counts from the unit's first program
      {"IN", "mverbInput", 0x80, nullptr, 256},
      {"DEFEAT", "mverbDefeat", 0, BUS_MVERB_DEFEAT_NAMES, 2}}},   // last: only I shows it
    {BUS_BBD, "BBD", 'B', 4,
     {{"TIME", "bbdTime", 0x77, nullptr, 256},
      {"FDBK", "bbdFeedback", 0x80, nullptr, 256},
      {"TONE", "bbdTone", 0xB0, nullptr, 256},
      {"LVL", "bbdLevel", 0x80, nullptr, 256}}},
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
// Units of audio-thread time per bus, to hold against a platform's budget (ui/platform_caps.h).
// A type is priced for its dearest algorithm or program.
// ⚠️ ESTIMATES: measured on a GitHub VM (CI run 52501720476, n = 28125 blocks, 5 runs each), then
// scaled to a Pixel 8 Pro by an assumed factor. No device was measured. Largest part, us per block:
// REVERB ROOM 57.1, DELAY 5.9, FILTER HP 11.0, COMP 7.5, CHORUS 39.4, FLANGER 6.4, PREAMP 28.3,
// MVERB II 51.1.
// ⚠️ BBD was not in that run. On an x86-64 PC (n = 2250 blocks, 3 runs, 2 times) its TIME 00 took
// 67 us above the source and PREAMP 13 us, so it is priced at 67 x 28.3 / 13 = 144 us on the VM.
//
// From bench numbers to units (tools/bench, the "Parts" table of a CI run):
//   share  = (block mean of the part - block mean of base-source) on the VM, in us,
//            x time_factor of the Pixel 8 Pro (tools/bench/devices.json) / 5333 us x 100
//   cost   = max(1, ceil(share / 0.25))        1 unit = 0.25 % of a Pixel 8 Pro block deadline
// Take the largest share of a type's rows: REVERB (5 algorithms), FILTER (LP, HP), MVERB (3 units).
// ⚠️ The unit of 0.25 % is a choice. A VM number scaled by an assumed factor stays an estimate.
inline constexpr int bus_cost(int type) {
    switch (type) {
        case BUS_REVERB:  return 4;
        case BUS_DELAY:   return 1;
        case BUS_FILTER:  return 1;
        case BUS_COMP:    return 1;
        case BUS_CHORUS:  return 3;
        case BUS_FLANGER: return 1;
        case BUS_PREAMP:  return 2;
        case BUS_MVERB:   return 4;
        case BUS_BBD:     return 10;   // TIME 00; at the default TIME it takes under a third of that
        default:          return 0;
    }
}

// No budget: what an engine nobody has told runs every bus.
inline constexpr int BUS_BUDGET_NONE = 1 << 20;

}  // namespace songcore
