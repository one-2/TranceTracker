#pragma once

// A meter's scale: the lit height for `level` in a meter `meter_h` high, and a segment's colour by its
// height. The mixer's and the tabletop's meters use it.

#include <algorithm>
#include <cmath>

#include "ui/canvas.h"
#include "ui/theme.h"

namespace pt::ui {

// Log, clamped to the meter's dB window.
inline int level_to_height_px(float level, int meter_h) {
    const float db  = 20.0f * std::log10(std::max(level, 0.00001f));
    const float pos = (std::min(std::max(db, -42.0f), 6.0f) + 42.0f) / 48.0f;
    return static_cast<int>(static_cast<float>(meter_h) * pos);
}

inline Argb segment_color(int dy_from_bottom, int total_h, const Theme& t) {
    // Zone boundaries as a fraction of height: the meter spans −42..+6 dBFS, so −12 dB is 30/48 up and
    // 0 dB 42/48. Fixed to the meter, so colour alone reads the level.
    constexpr float LOW_TO_MID_FRAC  = 30.0f / 48.0f;
    constexpr float MID_TO_HIGH_FRAC = 42.0f / 48.0f;
    const float frac = static_cast<float>(dy_from_bottom) / static_cast<float>(total_h);
    if (frac >= MID_TO_HIGH_FRAC) return t.meterHigh;
    if (frac >= LOW_TO_MID_FRAC) return t.meterMid;
    return t.meterLow;
}

}  // namespace pt::ui
