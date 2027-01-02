// The two faders on the case, drawn as the case's keys are: slide faders in the plastic front panel,
// each a slot cut into it and a moulded cap on top, lit from the upper left. The colours come from the
// skin's key art. Both touch layouts draw them, from touch_layout's rects and the dispatcher's faces.

#ifndef POCKETTRACKER_FADERS_H
#define POCKETTRACKER_FADERS_H

#include <SDL.h>

#include "ui/slider_state.h"
#include "ui/touch_layout.h"

#include <algorithm>
#include <array>
#include <cmath>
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

// One skin's material, 0xRRGGBB.
struct FaderLook {
    uint32_t faceLeft, faceRight;   // the cap's top, as a key's: darker on the left
    uint32_t skirt;                 // its front and sides
    uint32_t rim;                   // the light on its upper left edge; a line-art skin's outline
    uint32_t hole;                  // the inside of the slot
    uint32_t lip;                   // the slot's lit lower and right edge
    uint32_t mark;                  // the position line, and where to pick a value up
    uint8_t  shadow;                // the cap's shadow on the panel, 0..255
    bool     lineArt;               // the keys are outlines: so is the cap
};

// NORM and DARK: sampled from btn_square_normal.png. OLED: make-oled-skin.py's key and outline.
inline constexpr FaderLook FADER_NORM = {0xB0A193, 0xE5D9CD, 0x64584B, 0xFFFAF2, 0x0A0806,
                                         0xFFF6E8, 0x0D0D0D, 110, false};
inline constexpr FaderLook FADER_DARK = {0x545D67, 0x798899, 0x24292E, 0xDCE5EE, 0x050607,
                                         0x8D9AA9, 0xFFFFFF, 130, false};
inline constexpr FaderLook FADER_OLED = {0x161616, 0x333333, 0x101010, 0x787878, 0x000000,
                                         0x4A4A4A, 0x9A9A9A, 0, false};

// TRNS: its keys are outlines in the theme's text colour on its background.
inline constexpr FaderLook fader_line_art(uint32_t background, uint32_t ink) {
    return {background, background, background, ink, background, ink, ink, 0, true};
}

inline uint32_t fader_mix(uint32_t a, uint32_t b, int num, int den) {
    uint32_t out = 0;
    for (int shift = 0; shift <= 16; shift += 8) {
        const int ca = static_cast<int>((a >> shift) & 0xFF), cb = static_cast<int>((b >> shift) & 0xFF);
        out |= static_cast<uint32_t>(ca + (cb - ca) * num / std::max(den, 1)) << shift;
    }
    return out;
}

inline void fader_fill(SDL_Renderer* r, int x, int y, int w, int h, uint32_t rgb, int alpha = 255) {
    if (w <= 0 || h <= 0 || alpha <= 0) return;
    SDL_SetRenderDrawBlendMode(r, alpha < 255 ? SDL_BLENDMODE_BLEND : SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(r, static_cast<Uint8>((rgb >> 16) & 0xFF), static_cast<Uint8>((rgb >> 8) & 0xFF),
                           static_cast<Uint8>(rgb & 0xFF), static_cast<Uint8>(alpha));
    const SDL_Rect rc{x, y, w, h};
    SDL_RenderFillRect(r, &rc);
}

// A rounded rect of radius `rad`, shading from `left` to `right`, smooth at the corners. Drawn column
// by column.
inline void fader_round(SDL_Renderer* r, int x, int y, int w, int h, int rad, uint32_t left, uint32_t right,
                        int alpha = 255) {
    rad = std::max(0, std::min(rad, std::min(w, h) / 2));
    for (int i = 0; i < w; ++i) {
        const uint32_t rgb  = fader_mix(left, right, i, w - 1);
        const float    dx   = static_cast<float>(rad) - (static_cast<float>(std::min(i, w - 1 - i)) + 0.5f);
        float          drop = 0.0f;   // how far the corner cuts into this column
        if (dx > 0.0f)
            drop = static_cast<float>(rad) - std::sqrt(static_cast<float>(rad * rad) - dx * dx);
        const int whole = static_cast<int>(std::ceil(drop));
        fader_fill(r, x + i, y + whole, 1, h - 2 * whole, rgb, alpha);
        const int part = static_cast<int>(static_cast<float>(alpha) * (static_cast<float>(whole) - drop));
        if (whole > 0) {
            fader_fill(r, x + i, y + whole - 1, 1, 1, rgb, part);
            fader_fill(r, x + i, y + h - whole, 1, 1, rgb, part);
        }
    }
}

// The slot, `w` wide, cut into the panel: the lit lip, the dark hole and a floor the light just reaches.
inline void fader_slot(SDL_Renderer* r, int x, int y, int w, int h, int b, const FaderLook& look) {
    fader_round(r, x - b / 2, y - b / 2, w + 3 * b / 2, h + 3 * b / 2, w / 2 + b, look.lip, look.lip);
    if (look.lineArt) {
        fader_round(r, x + b / 2, y + b / 2, w - b, h - b, w / 2, look.hole, look.hole);
        return;
    }
    // The upper left edge of the cut is in its own shade. On black plastic it stays a dim outline.
    if (look.shadow)
        fader_round(r, x - b / 2, y - b / 2, w + b / 2, h + b / 2, w / 2, 0x000000, 0x000000, 150);
    fader_round(r, x, y, w, h, w / 2, look.hole, look.hole);
    fader_round(r, x + w / 2, y + w / 2, w / 2 - b / 2, h - w, w / 4, look.hole,
                fader_mix(look.hole, look.lip, 1, 4));
}

// A cap in `x, y, w, h`, `b` one pixel of the drawing: shadow, skirt, top face, grip ridges, line.
inline void fader_cap(SDL_Renderer* r, int x, int y, int w, int h, int b, const FaderLook& look) {
    const int rad   = w / 6;
    const int front = std::max(2 * b, h / 6);   // the side of the cap the player sees below its top
    const int fx = x + b, fy = y + b / 2, fw = w - 5 * b / 2, fh = h - front;   // the top face
    if (look.shadow) {
        fader_round(r, x + b, y + 3 * b, w, h + b, rad + b, 0, 0, look.shadow / 3);
        fader_round(r, x + b, y + 2 * b, w - b / 2, h, rad, 0, 0, look.shadow / 2);
    }
    if (look.lineArt) {
        // Two outlines, as the key art's: the foot, and the top over it.
        fader_round(r, x, y, w, h, rad, look.rim, look.rim);
        fader_round(r, x + b, y + b, w - 2 * b, h - 2 * b, rad - b, look.skirt, look.skirt);
        fader_round(r, fx, y, fw + b / 2, fh, rad, look.rim, look.rim);
        fader_round(r, fx + b, y + b, fw - 3 * b / 2, fh - 2 * b, rad - b, look.faceLeft, look.faceRight);
    } else {
        fader_round(r, x, y, w, h, rad, fader_mix(look.skirt, look.faceRight, 1, 3), look.skirt);
        // Darker at the very foot.
        fader_round(r, x + b, y + h - front / 2, w - 2 * b, front / 2, rad / 2, 0x000000, 0x000000, 70);
        fader_round(r, fx - b / 2, fy, fw, fh, rad, look.rim, fader_mix(look.faceRight, look.rim, 1, 3));
        fader_round(r, fx, fy, fw, fh - b / 2, rad, look.faceLeft, look.faceRight);
    }
    // Two grip ridges each side of the line: a groove with its lit lower edge.
    const int mid = fy + fh / 2, gap = std::max(2 * b + 1, fh / 6);
    const int gx = fx + 3 * b, gw = fw - 6 * b;
    for (const int at : {mid - 2 * gap, mid - gap, mid + gap, mid + 2 * gap}) {
        if (look.lineArt) {
            fader_fill(r, gx, at - b / 2, gw, b, look.rim);
            continue;
        }
        fader_fill(r, gx, at - b, gw, b, 0x000000, 100);
        fader_fill(r, gx, at, gw, b, look.rim, 120);
    }
    fader_fill(r, fx + b, mid - b, fw - 2 * b, 2 * b, look.mark);
}

// `ox`, `oy`: the box the rects are local to.
// No text: the owner wants none on the case. The status line names what a fader moves.
inline void draw_faders(SDL_Renderer* r, const pt::ui::touch_layout::FaderRects& rects, int ox, int oy,
                        const FaderFaces& faces, const FaderLook& look) {
    namespace tl = pt::ui::touch_layout;
    if (rects.panel.empty()) return;
    const int     b = tl::fader_edge(rects.panel);   // one pixel of the drawing
    SDL_BlendMode blend = SDL_BLENDMODE_NONE;
    SDL_GetRenderDrawBlendMode(r, &blend);
    for (int i = 0; i < tl::FADERS; ++i) {
        const tl::LayoutRect& at = rects.fader[i];
        const pt::ui::SliderFace& f = faces[static_cast<size_t>(i)];
        const int x = ox + at.x, y = oy + at.y, cap = tl::fader_cap_height(at), travel = tl::fader_travel(at);
        const int sw = std::max(2 * b + 2, at.w / 4), w = at.w * 7 / 8;
        fader_slot(r, x + (at.w - sw) / 2, y + cap / 4, sw, at.h - cap / 2, b, look);
        // Where the value stands, while the fader has not picked it up: a mark each side of the slot.
        if (f.pickup >= 0) {
            const int py = y + cap / 2 + travel * (pt::ui::SLIDER_TOP - f.pickup) / pt::ui::SLIDER_TOP;
            const int tick = (w - sw) / 2 - b;
            fader_fill(r, x + (at.w - w) / 2, py - b, tick, 2 * b, look.mark);
            fader_fill(r, x + (at.w - w) / 2 + w - tick, py - b, tick, 2 * b, look.mark);
        }
        const int cy = y + travel * (pt::ui::SLIDER_TOP - f.pos) / pt::ui::SLIDER_TOP;
        fader_cap(r, x + (at.w - w) / 2, cy, w, cap, b, look);
    }
    SDL_SetRenderDrawBlendMode(r, blend);
}

}  // namespace ptshell

#endif  // POCKETTRACKER_FADERS_H
