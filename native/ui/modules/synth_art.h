#pragma once

// A small drawing of the machine a synth engine is modelled on, on the INSTRUMENT screen: ACID a
// bass box (TB-303), POLY a polysynth (Juno-106), MONO a keytar-style monosynth (SH-101), and the
// fourth engine a slim polysynth with a big dial (Alpha Juno). Original pixel art, with no lettering
// and no logos, in the theme's colours. SETTINGS > SYNTH ART switches it off.
//
// It has one resting pose and SYNTH_ART_FRAMES moving ones. The pose follows the clock, so the screen
// changes at most 1000 / SYNTH_ART_FRAME_MS times a second, and only while the instrument sounds.

#include "ui/canvas.h"
#include "ui/theme.h"

namespace pt::ui {

inline constexpr int SYNTH_ART_PX       = 3;    // canvas px per art px: the font's own pixel
inline constexpr int SYNTH_ART_W        = 90 * SYNTH_ART_PX;
inline constexpr int SYNTH_ART_H        = 48 * SYNTH_ART_PX;
inline constexpr int SYNTH_ART_FRAMES   = 8;    // moving poses
inline constexpr int SYNTH_ART_FRAME_MS = 125;  // 8 frames a second

// The pose of a sounding instrument now: 1..SYNTH_ART_FRAMES. 0 is the resting pose.
inline int synth_art_frame(long long now_ms) {
    return 1 + static_cast<int>((now_ms / SYNTH_ART_FRAME_MS) % SYNTH_ART_FRAMES);
}

// The box SYNTH_ART_W x SYNTH_ART_H at (x, y). `engine` is songcore::va_engine_index; another number
// draws nothing. It fills no ground of its own.
void draw_synth_art(Canvas& c, int x, int y, int engine, int frame, const Theme& t);

}  // namespace pt::ui
