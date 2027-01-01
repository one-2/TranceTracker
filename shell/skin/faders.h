// The three faders on the case: a slot cut in the plastic and a cap that stands out of it, with a
// shadow. Both touch layouts draw them, from touch_layout's rects and the dispatcher's faces.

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

inline void fader_fill(SDL_Renderer* r, int x, int y, int w, int h, uint32_t rgb, uint8_t alpha = 255) {
    SDL_SetRenderDrawColor(r, static_cast<Uint8>((rgb >> 16) & 0xFF), static_cast<Uint8>((rgb >> 8) & 0xFF),
                           static_cast<Uint8>(rgb & 0xFF), alpha);
    SDL_SetRenderDrawBlendMode(r, alpha == 255 ? SDL_BLENDMODE_NONE : SDL_BLENDMODE_BLEND);
    const SDL_Rect rc{x, y, std::max(w, 1), std::max(h, 1)};
    SDL_RenderFillRect(r, &rc);
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_NONE);
}

// `ox`, `oy`: the box the rects are local to. `plastic` colours the caps, `ink` the pick-up mark.
// No text: the owner wants none on the case. The status line names what a fader moves.
inline void draw_faders(SDL_Renderer* r, const pt::ui::touch_layout::FaderRects& rects, int ox, int oy,
                        const FaderFaces& faces, uint32_t plastic, uint32_t ink) {
    namespace tl = pt::ui::touch_layout;
    const auto shade = [](uint32_t c, int percent) {
        uint32_t out = 0;
        for (int s = 0; s < 24; s += 8) out |= static_cast<uint32_t>(std::min(255, static_cast<int>(c >> s & 0xFF) * percent / 100)) << s;
        return out;
    };
    for (int i = 0; i < tl::FADERS; ++i) {
        const tl::LayoutRect& at = rects.fader[i];
        if (at.empty()) continue;
        const pt::ui::SliderFace& f = faces[static_cast<size_t>(i)];
        const int x = ox + at.x, y = oy + at.y, cap = tl::fader_cap_height(at), travel = tl::fader_travel(at);
        const int slot = std::max(3, at.w / 7), mid = x + at.w / 2;
        // The slot, with the light on its lower edge.
        fader_fill(r, mid - slot / 2 - 1, y + cap / 2 - 1, slot + 2, travel + 2, 0x000000, 120);
        fader_fill(r, mid - slot / 2, y + cap / 2, slot, travel, 0x08080A);
        fader_fill(r, mid + slot / 2 + 1, y + cap / 2, 1, travel, 0xFFFFFF, 80);
        // Where the value stands, while the fader has not picked it up.
        if (f.pickup >= 0) {
            const int py = y + cap / 2 + travel * (pt::ui::SLIDER_TOP - f.pickup) / pt::ui::SLIDER_TOP;
            fader_fill(r, x + at.w / 10, py - 1, at.w * 8 / 10, 3, ink);
        }
        // The cap: its shadow on the case, then its side, its top and the finger line.
        const int w  = std::max(8, at.w * 7 / 10), cx = mid - w / 2;
        const int cy = y + travel * (pt::ui::SLIDER_TOP - f.pos) / pt::ui::SLIDER_TOP;
        const int lift = std::max(2, cap / 4);
        fader_fill(r, cx + lift, cy + lift, w, cap, 0x000000, 110);
        fader_fill(r, cx, cy, w, cap, shade(plastic, 55));
        fader_fill(r, cx, cy, w, cap - lift, plastic);
        fader_fill(r, cx, cy, w, std::max(1, cap / 12), shade(plastic, 150) | 0x202020);
        fader_fill(r, cx + 2, cy + (cap - lift) / 2 - 1, w - 4, std::max(2, cap / 10), 0x101014);
    }
}

}  // namespace ptshell

#endif  // POCKETTRACKER_FADERS_H
