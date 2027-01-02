// The two faders on the case, drawn as an early Amiga or PC program draws a fader: a grey panel, a
// sunken track for each and a raised knob, in flat colours with hard two-colour bevels. Both touch
// layouts draw them, from touch_layout's rects and the dispatcher's faces.

#ifndef POCKETTRACKER_FADERS_H
#define POCKETTRACKER_FADERS_H

#include <SDL.h>

#include "ui/slider_state.h"
#include "ui/touch_layout.h"

#include <algorithm>
#include <array>
#include <cstdint>

namespace ptshell {

using FaderFaces = std::array<pt::ui::SliderFace, pt::ui::touch_layout::FADERS>;

// Folded into a frame's skip signature, so a moved fader repaints.
inline uint64_t fader_signature(const FaderFaces& faces) {
    uint64_t h = 1469598103934665603ull;
    const auto mix = [&h](uint64_t v) { h = (h ^ v) * 1099511628211ull; };
    for (const pt::ui::SliderFace& f : faces)
        mix(static_cast<uint64_t>(f.pos) << 16 | static_cast<uint64_t>(f.pickup + 1) << 1 | f.mapped);
    return h;
}

// The same on every case: Workbench's grey, black, white and blue.
inline constexpr uint32_t FADER_CAP   = 0xAAAAAA;   // the panel and the knobs
inline constexpr uint32_t FADER_TRACK = 0x555555;
inline constexpr uint32_t FADER_LIGHT = 0xFFFFFF;
inline constexpr uint32_t FADER_DARK  = 0x000000;
inline constexpr uint32_t FADER_LINE  = 0x6688BB;   // the finger line across a knob

inline void fader_fill(SDL_Renderer* r, int x, int y, int w, int h, uint32_t rgb) {
    SDL_SetRenderDrawColor(r, static_cast<Uint8>((rgb >> 16) & 0xFF), static_cast<Uint8>((rgb >> 8) & 0xFF),
                           static_cast<Uint8>(rgb & 0xFF), 255);
    const SDL_Rect rc{x, y, std::max(w, 1), std::max(h, 1)};
    SDL_RenderFillRect(r, &rc);
}

// A face with an edge `b` thick: `top` on the upper and left sides, `bottom` on the other two.
inline void fader_bevel(SDL_Renderer* r, int x, int y, int w, int h, int b, uint32_t face, uint32_t top,
                        uint32_t bottom) {
    fader_fill(r, x, y, w, h, bottom);
    fader_fill(r, x, y, w - b, h - b, top);
    fader_fill(r, x + b, y + b, w - 2 * b, h - 2 * b, face);
}

// `ox`, `oy`: the box the rects are local to.
// No text: the owner wants none on the case. The status line names what a fader moves.
inline void draw_faders(SDL_Renderer* r, const pt::ui::touch_layout::FaderRects& rects, int ox, int oy,
                        const FaderFaces& faces) {
    namespace tl = pt::ui::touch_layout;
    if (rects.panel.empty()) return;
    const int b = tl::fader_edge(rects.panel);   // one pixel of the drawing
    fader_bevel(r, ox + rects.panel.x, oy + rects.panel.y, rects.panel.w, rects.panel.h, b, FADER_CAP,
                FADER_LIGHT, FADER_DARK);
    for (int i = 0; i < tl::FADERS; ++i) {
        const tl::LayoutRect& at = rects.fader[i];
        const pt::ui::SliderFace& f = faces[static_cast<size_t>(i)];
        const int y = oy + at.y, cap = tl::fader_cap_height(at), travel = tl::fader_travel(at);
        const int w = at.w * 3 / 4, x = ox + at.x + (at.w - w) / 2;
        fader_bevel(r, x, y, w, at.h, b, FADER_TRACK, FADER_DARK, FADER_LIGHT);
        // Where the value stands, while the fader has not picked it up.
        if (f.pickup >= 0) {
            const int py = y + cap / 2 + travel * (pt::ui::SLIDER_TOP - f.pickup) / pt::ui::SLIDER_TOP;
            fader_fill(r, x + b, py - b, w - 2 * b, 2 * b, FADER_LIGHT);
        }
        const int cy = y + travel * (pt::ui::SLIDER_TOP - f.pos) / pt::ui::SLIDER_TOP;
        fader_bevel(r, x, cy, w, cap, b, FADER_CAP, FADER_LIGHT, FADER_DARK);
        fader_fill(r, x + 2 * b, cy + cap / 2 - b, w - 4 * b, 2 * b, FADER_LINE);
    }
}

}  // namespace ptshell

#endif  // POCKETTRACKER_FADERS_H
