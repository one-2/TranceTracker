#pragma once

// A small drawing of the machine a synth engine is modelled on, on the INSTRUMENT screen: ACID a
// bass box (TB-303), POLY a polysynth (Juno-106), MONO a keytar-style monosynth (SH-101), and the
// fourth engine a slim polysynth with a big dial (Alpha Juno). Original pixel art, with no lettering
// and no logos, in the theme's colours. SETTINGS > SYNTH ART switches it off.
//
// It stands upright beside the parameter rows: the panel on the left, the keys down the right side,
// low notes at the bottom. Its sliders and switches show instrument parameters, roughly in the list's
// order from the top, left to right (the fourth: its display shows the envelope); its keys show the notes
// that sound. It has no knobs: a parameter that is a knob on the machine shows in its row and on the rack
// panel only. It has no clock of its own: the picture changes only with a parameter or a key.

#include <cstdint>

#include "ui/canvas.h"
#include "ui/theme.h"

namespace pt::ui {

inline constexpr int SYNTH_ART_PX = 3;    // canvas px per art px: the font's own pixel
inline constexpr int SYNTH_ART_W  = 44 * SYNTH_ART_PX;
inline constexpr int SYNTH_ART_H  = 63 * SYNTH_ART_PX;   // nine parameter rows

// The keyboards: three octaves from C-3 (MIDI 48, C-4 = 60). ACID has the bass box's 13 buttons.
inline constexpr int SYNTH_ART_LOW_NOTE = 48;
inline constexpr int SYNTH_ART_KEYS     = 36;

// The key of engine `engine`'s drawing that shows MIDI note `note`: 0 the lowest. A note off the
// keyboard shows an octave up or down, on the nearest key of its name.
inline int synth_art_key(int engine, int note) {
    if (engine == 0) return note % 12 == 0 && note >= 60 ? 12 : note % 12;   // the top button is C too
    int k = note - SYNTH_ART_LOW_NOTE;
    while (k < 0) k += 12;
    while (k >= SYNTH_ART_KEYS) k -= 12;
    return k;
}

// The box SYNTH_ART_W x SYNTH_ART_H at (x, y). `engine` is songcore::va_engine_index; another number
// draws nothing. `values` are the engine's parameters, in its order (synth::va::PARAMS of them). Bit k
// of `keys` holds key k down (synth_art_key). It fills no ground of its own.
void draw_synth_art(Canvas& c, int x, int y, int engine, const uint8_t* values, uint64_t keys,
                    const Theme& t);

}  // namespace pt::ui
