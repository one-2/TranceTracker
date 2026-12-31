#pragma once

// A send's cells, as the project, a built-in preset and a `.ptr` / `.ptd` file all hold them.
// Only <array> is included: the effect modules' preset lists read this too.
// ⚠️ The defaults are what older projects play with, and match no built-in preset.

#include <array>

namespace songcore {

// A mixer strip's FILTER and PAN knobs, 00-FF: the middle does nothing. Left of it FILTER is a low-pass,
// right of it a high-pass; the further, the more it cuts.
inline constexpr int KNOB_MID = 0x80;
inline int filter_knob_cut(int knob) { return knob < KNOB_MID ? knob * 2 : (knob - KNOB_MID) * 2; }

// The send buses. 0 is REV and 1 is DEL, always there; 2..7 are optional. A removed bus leaves a
// hole: numbers do not move.
inline constexpr int BUS_COUNT       = 8;
inline constexpr int BUS_REV         = 0;
inline constexpr int BUS_DEL         = 1;
inline constexpr int BUS_EXTRA_FIRST = 2;
inline constexpr int BUS_EXTRA_COUNT = BUS_COUNT - BUS_EXTRA_FIRST;

// What an optional bus holds. Stored — append, never insert.
inline constexpr int BUS_EMPTY  = 0;
inline constexpr int BUS_REVERB = 1;
inline constexpr int BUS_DELAY  = 2;
inline constexpr int BUS_FILTER = 3;
inline constexpr int BUS_COMP = 4;
inline constexpr int BUS_CHORUS = 5;
inline constexpr int BUS_FLANGER = 6;
inline constexpr int BUS_PREAMP = 7;
inline constexpr int BUS_MVERB = 8;
inline constexpr int BUS_BBD = 9;
inline constexpr int BUS_TYPE_LAST = BUS_BBD;

// The cells of the types after DELAY, in the order of the type's table (bus_fx.h).
inline constexpr int BUS_FX_PARAMS = 5;
using BusFxCells = std::array<int, BUS_FX_PARAMS>;

struct ReverbCells {
    int algo  = 0;      // which reverb reads the rest (`kReverbAlgo*`); stored — append, never insert
    int size  = 0x60;   // the room's dimensions; 0x60 is exactly the original room
    int decay = 0x60;   // DCAY, the tail's length (the `.ptp` key is `reverbFeedback`)
    int damp  = 0x80;   // how bright it stays
    int pre   = 0x00;   // the gap before it starts; 00 = none
    int width = 0x80;   // 80 = the stereo image untouched
    int mod   = 0x10;   // the wander; 40 = what the algorithm has always had

    bool operator==(const ReverbCells& o) const {
        return algo == o.algo && size == o.size && decay == o.decay && damp == o.damp &&
               pre == o.pre && width == o.width && mod == o.mod;
    }
    bool operator!=(const ReverbCells& o) const { return !(*this == o); }
};

struct DelayCells {
    bool pong       = false;   // repeats come back on the other side
    bool sync       = false;   // `time` is a note division (0..B), else 00-FF
    int  time       = 0x40;
    int  feedback   = 0x60;    // FF = the repeats never fade
    int  tone       = 0xFF;    // FF = no filter on the repeats at all
    int  wobble     = 0x00;    // 00 = the read head does not drift
    int  reverbSend = 0x00;    // how much of the delay goes on into the reverb

    bool operator==(const DelayCells& o) const {
        return pong == o.pong && sync == o.sync && time == o.time && feedback == o.feedback &&
               tone == o.tone && wobble == o.wobble && reverbSend == o.reverbSend;
    }
    bool operator!=(const DelayCells& o) const { return !(*this == o); }
};

// One optional bus's settings as the engine takes them; only the cells of its type are read.
// A delay's `reverbSend` is not read here: a bus sends through its send list.
struct BusCells {
    ReverbCells reverb;
    DelayCells  delay;
    int         wet     = 0x80;
    int         inputEq = -1;
    BusFxCells  fx      = {};
};

}  // namespace songcore
