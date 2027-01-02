#pragma once

// A knob, as the rack's panels and the tabletop draw it.

#include <algorithm>
#include <cmath>

#include "ui/canvas.h"
#include "ui/theme.h"

namespace pt::ui {

// A disc of 3x3 squares, the art's pixel.
inline void draw_disc(Canvas& c, int cx, int cy, int r, Argb color) {
    constexpr int PX = 3;
    for (int dy = -r; dy < r; dy += PX) {
        const double mid  = dy + PX / 2.0;
        const int    half = static_cast<int>(std::sqrt(std::max(0.0, r * static_cast<double>(r) - mid * mid)) / PX + 0.5) * PX;
        c.fill_rect(cx - half, cy + dy, 2 * half, PX, color);
    }
}

// A knob of radius `r`; `turn` 0..1, over 270 degrees from the lower left.
inline void draw_knob(Canvas& c, int cx, int cy, int r, double turn, bool centre_mark, const Theme& t) {
    constexpr int    PX = 3;
    constexpr double PI = 3.14159265358979323846;
    draw_disc(c, cx, cy, r, t.textParam);
    draw_disc(c, cx, cy, r - PX, t.textValue);
    const auto dot = [&](double at, int radius, Argb color) {
        const double a = (-135.0 + 270.0 * at) * PI / 180.0;
        c.fill_rect(cx + static_cast<int>(std::lround(std::sin(a) * radius)) - 1,
                    cy - static_cast<int>(std::lround(std::cos(a) * radius)) - 1, PX, PX, color);
    };
    for (int d = r / 4; d < r - 1; d += 2) dot(turn, d, t.background);
    dot(0.0, r + 2 * PX, t.textEmpty);
    dot(1.0, r + 2 * PX, t.textEmpty);
    if (centre_mark) dot(0.5, r + 2 * PX, t.textEmpty);
}

}  // namespace pt::ui
