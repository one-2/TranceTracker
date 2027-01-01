// The three faders on the case: a dark well in the plastic with a rim, and in it a slot, a scale and a
// tall cap for each that stands out, with a shadow. Both touch layouts draw them, from touch_layout's rects and the dispatcher's faces.

#ifndef POCKETTRACKER_FADERS_H
#define POCKETTRACKER_FADERS_H

#include <SDL.h>

#include "skin/font.h"
#include "ui/fonts/pt5x5.h"
#include "ui/slider_state.h"
#include "ui/touch_layout.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>

namespace ptshell {

using FaderFaces = std::array<pt::ui::SliderFace, pt::ui::touch_layout::FADERS>;

// Folded into a frame's skip signature, so a moved fader or a new name repaints.
inline uint64_t fader_signature(const FaderFaces& faces) {
    uint64_t h = 1469598103934665603ull;
    const auto mix = [&h](uint64_t v) { h = (h ^ v) * 1099511628211ull; };
    for (const pt::ui::SliderFace& f : faces) {
        mix(static_cast<uint64_t>(f.pos) << 16 | static_cast<uint64_t>(f.pickup + 1) << 1 | f.mapped);
        for (const char c : f.name + "\n" + f.value) mix(static_cast<unsigned char>(c));
    }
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

// Text in the label font, else the 5×5 one. `px` is the line's height.
inline void fader_text(SDL_Renderer* r, Font* font, const std::string& text, int x, int y, int px, uint32_t rgb) {
    if (font && font->loaded()) {
        font->draw_text(text, x, y, static_cast<float>(px), rgb);
        return;
    }
    const pt::ui::BitmapFont& f     = pt::ui::fonts::PT5X5;
    const int                 scale = std::max(1, px / 7);
    for (const char c : text) {
        if (const pt::ui::FontGlyph* g = f.find(static_cast<unsigned char>(c))) {
            const uint16_t* rows = f.rows + g->offset;
            const int       top  = y + (f.ascent - g->top) * scale;
            for (int row = 0; row < g->h; ++row)
                for (int col = 0; col < g->w; ++col)
                    if (rows[row] & (0x8000u >> col))
                        fader_fill(r, x + (g->dx + col) * scale, top + row * scale, scale, scale, rgb);
        }
        x += 6 * scale;
    }
}

// The finger line across a cap, and the plastic of the caps on a case that has art.
inline constexpr uint32_t FADER_LINE = 0xFF6A00;
inline constexpr uint32_t FADER_CAP  = 0xE6E8EA;

// `ox`, `oy`: the box the rects are local to. `plastic` colours the caps, `ink` the names.
inline void draw_faders(SDL_Renderer* r, const pt::ui::touch_layout::FaderRects& rects, int ox, int oy,
                        const FaderFaces& faces, Font* font, uint32_t plastic, uint32_t ink) {
    namespace tl = pt::ui::touch_layout;
    const auto shade = [](uint32_t c, int percent) {
        uint32_t out = 0;
        for (int s = 0; s < 24; s += 8) out |= static_cast<uint32_t>(std::min(255, static_cast<int>(c >> s & 0xFF) * percent / 100)) << s;
        return out;
    };
    // The well the three stand in, like the buttons' own. Its rim shows on a black case.
    const tl::LayoutRect &first = rects.fader[0], &last = rects.fader[tl::FADERS - 1];
    if (!first.empty()) {
        const int x = ox + first.x, y = oy + first.y, w = last.x + last.w - first.x;
        const int h = first.h + tl::fader_cap_height(first) / 4;   // room under a cap at the bottom
        const int rim = std::max(2, w / 80);
        fader_fill(r, x, y, w, h, 0x8A8E94);
        fader_fill(r, x + rim, y + rim, w - 2 * rim, h - 2 * rim, 0x0B0B0D);
    }
    for (int i = 0; i < tl::FADERS; ++i) {
        const tl::LayoutRect& at = rects.fader[i];
        if (at.empty()) continue;
        const pt::ui::SliderFace& f = faces[static_cast<size_t>(i)];
        const int x = ox + at.x, y = oy + at.y, cap = tl::fader_cap_height(at), travel = tl::fader_travel(at);
        const int slot = std::max(3, at.w / 7), mid = x + at.w / 2;
        // The scale, then the slot.
        for (int t = 0; t <= 4; ++t)
            fader_fill(r, x + at.w / 8, y + cap / 2 + travel * t / 4 - 1, at.w * 3 / 4, 2, 0x70747A);
        fader_fill(r, mid - slot / 2 - 1, y + cap / 2 - 1, slot + 2, travel + 2, 0x50545A);
        fader_fill(r, mid - slot / 2, y + cap / 2, slot, travel, 0x000000);
        // Where the value stands, while the fader has not picked it up.
        if (f.pickup >= 0) {
            const int py = y + cap / 2 + travel * (pt::ui::SLIDER_TOP - f.pickup) / pt::ui::SLIDER_TOP;
            fader_fill(r, x + at.w / 10, py - 2, at.w * 8 / 10, 5, ink);
        }
        // The cap: its shadow in the well, then its side, its top and the finger line.
        const int w  = std::max(8, at.w * 4 / 5), cx = mid - w / 2;
        const int cy = y + travel * (pt::ui::SLIDER_TOP - f.pos) / pt::ui::SLIDER_TOP;
        const int lift = std::max(2, cap / 5);
        fader_fill(r, cx + lift / 2, cy + lift, w, cap, 0x000000, 150);
        fader_fill(r, cx, cy, w, cap, shade(plastic, 55));
        fader_fill(r, cx, cy, w, cap - lift, plastic);
        fader_fill(r, cx, cy, w, std::max(1, cap / 12), shade(plastic, 150) | 0x202020);
        fader_fill(r, cx, cy + (cap - lift) / 2 - cap / 12, w, std::max(2, cap / 6), FADER_LINE);
    }
    // The names: the fader's number and what it moves, then the value.
    const tl::LayoutRect& n = rects.names;
    if (n.empty()) return;
    const int line = std::max(7, n.h / 7), px = std::max(7, line * 9 / 10);
    const size_t most = static_cast<size_t>(std::max(4, n.w * 2 / px));
    for (int i = 0; i < tl::FADERS; ++i) {
        const pt::ui::SliderFace& f = faces[static_cast<size_t>(i)];
        const std::string name = std::to_string(i + 1) + " " + (f.mapped ? (f.name.empty() ? "---" : f.name) : "SLIDER");
        fader_text(r, font, name.substr(0, most), ox + n.x, oy + n.y + 2 * i * line, px, ink);
        if (!f.value.empty())
            fader_text(r, font, "  " + f.value, ox + n.x, oy + n.y + (2 * i + 1) * line, px, ink);
    }
}

}  // namespace ptshell

#endif  // POCKETTRACKER_FADERS_H
