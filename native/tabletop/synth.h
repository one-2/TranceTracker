#pragma once

// ACID and MONO on the tabletop: what a step and a knob are in the song. A slide is `LEG 00` on the
// step, an accent a V of 64 (hex) or more, a knob a parameter of the instrument.

#include "songcore/effect_codes.h"
#include "songcore/model.h"

namespace pt::tabletop {

inline constexpr int ACCENT_FROM = 0x64;   // the engine accents from here (synths/va/acid)
inline constexpr int ACCENT_ON   = 0x7F;
inline constexpr int ACCENT_OFF  = songcore::ACID_NEW_NOTE_VOLUME;
inline constexpr int LOW_NOTE = 12, HIGH_NOTE = 119;   // C-0 to B-8

inline bool has_slide(const songcore::PhraseStep& s) {
    for (const songcore::FxSlot& f : s.fx)
        if (f.type == songcore::FX_LEG) return true;
    return false;
}

// False, with `s` as it was, when no command column is free.
inline bool set_slide(songcore::PhraseStep& s, bool on) {
    if (on == has_slide(s)) return true;
    for (songcore::FxSlot& f : s.fx) {
        if (!on && f.type == songcore::FX_LEG) f = songcore::FxSlot{};
        if (on && f.type == songcore::FX_NONE) {
            f = songcore::FxSlot{songcore::FX_LEG, 0, false};
            return true;
        }
    }
    return !on;
}

// The knobs stand in two rows.
inline int knobs_per_row(int count) { return (count + 1) / 2; }

}  // namespace pt::tabletop
