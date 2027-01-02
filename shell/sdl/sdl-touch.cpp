#include "sdl/sdl-touch.h"

#include "sdl/sdl-input.h"

#include "skin/button_glyphs.h"  // shared with the portrait cluster

#include <algorithm>
#include <cstdio>

namespace tl = pt::ui::touch_layout;

namespace {

// Narrower bars are not finger-sized.
constexpr int MIN_PANEL_PX = 150;

constexpr uint32_t BTN_NORMAL  = 0x3D5A80;
constexpr uint32_t BTN_PRESSED = 0x98C1D9;
constexpr uint32_t PANEL_BG    = 0x1A1A1A;

void fill(SDL_Renderer* r, const SDL_Rect& rc, uint32_t rgb) {
    SDL_SetRenderDrawColor(r, static_cast<Uint8>((rgb >> 16) & 0xFF),
                           static_cast<Uint8>((rgb >> 8) & 0xFF), static_cast<Uint8>(rgb & 0xFF), 255);
    SDL_RenderFillRect(r, &rc);
}

}  // namespace

void SdlTouch::layout(const SDL_Rect& frame, int outW, int outH) {
    outW_ = outW;
    outH_ = outH;
    portrait_ = false;

    // The bars either side of the centred frame; none wide enough → inactive.
    const int leftW  = frame.x;
    const int rightX = frame.x + frame.w;
    const int rightW = outW - rightX;

    active_ = enabled_ && outH > 0 && leftW >= MIN_PANEL_PX && rightW >= MIN_PANEL_PX;
    if (!active_) {
        left_.count  = 0;
        right_.count = 0;
        faders_      = {};
        return;
    }

    leftBox_  = {0, 0, leftW, outH};
    rightBox_ = {rightX, 0, rightW, outH};
    left_     = tl::left_rects(leftW, outH);
    right_    = tl::right_rects(rightW, outH);
    faders_   = tl::right_faders(rightW, outH);
    faderX_   = rightBox_.x;
    faderY_   = rightBox_.y;
}

void SdlTouch::layout_portrait2(const SDL_Rect& cluster, const tl::BoxRects& rects, int outW, int outH) {
    outW_            = outW;
    outH_            = outH;
    portrait_        = true;
    portraitCluster_ = cluster;
    portrait_rects_  = rects;
    // PortraitSkin fills rects only on a portrait output, so count 0 means nothing to press.
    active_ = enabled_ && rects.count > 0;
    faders_ = active_ ? tl::portrait2_faders(cluster.w, cluster.h < 100 ? 100 : cluster.h) : tl::FaderRects{};
    faderX_ = cluster.x;
    faderY_ = cluster.y;
}

bool SdlTouch::hit_fader(int px, int py, int& fader) const {
    for (int i = 0; active_ && i < tl::FADERS; ++i) {
        const tl::LayoutRect& r = faders_.fader[i];
        const int             x = px - faderX_, y = py - faderY_;
        if (x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h) {
            fader = i;
            return true;
        }
    }
    return false;
}

bool SdlTouch::hit_window(int px, int py, Button& out) const {
    // Portrait: one cluster, rects local to its origin.
    if (portrait_) {
        return tl::hit(portrait_rects_, px - portraitCluster_.x, py - portraitCluster_.y, out);
    }
    if (px >= leftBox_.x && px < leftBox_.x + leftBox_.w) {
        return tl::hit(left_, px - leftBox_.x, py - leftBox_.y, out);
    }
    if (px >= rightBox_.x && px < rightBox_.x + rightBox_.w) {
        return tl::hit(right_, px - rightBox_.x, py - rightBox_.y, out);
    }
    return false;
}

void SdlTouch::handle_finger(const SDL_Event& e, SdlInput& input, const pt::ui::StickyButtons& sticky,
                             uint64_t now_ms) {
    // ⚠️ Only a press waits for the buttons: a finger already on one when they go away (a pad plugged
    // in, a rotation) still lets go, or the button stays held.
    if (!active_ && e.type == SDL_FINGERDOWN) return;

    // SDL normalises fingers to [0,1] over the window — the output's pixel space on Android.
    const SDL_TouchFingerEvent& t  = e.tfinger;
    const int                   px = static_cast<int>(t.x * outW_);
    const int                   py = static_cast<int>(t.y * outH_);

    // A finger that holds a fader's cap moves it until it lifts.
    if (const auto held = grab_.find(t.fingerId); held != grab_.end()) {
        if (e.type == SDL_FINGERMOTION && active_) {
            const Grab& g      = held->second;
            const int   travel = tl::fader_travel(faders_.fader[g.fader]);
            const int   pos = std::clamp(g.pos + (g.y - py) * pt::ui::SLIDER_TOP / travel, 0, pt::ui::SLIDER_TOP);
            if (on_fader) on_fader(g.fader, pos);
        } else if (e.type != SDL_FINGERMOTION) {
            grab_.erase(held);
        }
        return;
    }

    if (e.type == SDL_FINGERDOWN) {
        int fader = 0;
        if (hit_fader(px, py, fader)) {
            grab_[t.fingerId] = Grab{fader, py, faces_[static_cast<size_t>(fader)].pos};
            return;
        }
        Button b{};
        if (hit_window(px, py, b)) {
            input.touch_press(b, now_ms);
            emit_feedback(b, /*down=*/!sticky.locked(b));
            finger_[t.fingerId] = b;
            if (trace_) std::printf("input:   TOUCH DOWN  %4d,%-4d       -> %s\n", px, py, pt::ui::button_name(b));
        } else if (trace_) {
            // ⚠️ A tap that hits nothing says so: a gap, vs no event at all.
            std::printf("input:   TOUCH DOWN  %4d,%-4d       -> (no button)\n", px, py);
        }
    } else if (e.type == SDL_FINGERUP) {
        auto it = finger_.find(t.fingerId);
        if (it != finger_.end()) {
            input.touch_release(it->second);
            if (lift_clicks(it->second, sticky, now_ms)) emit_feedback(it->second, /*down=*/false);
            if (trace_) std::printf("input:   TOUCH UP                    -> %s\n", pt::ui::button_name(it->second));
            finger_.erase(it);
        }
    } else if (e.type == SDL_FINGERMOTION) {
        // Sliding off releases; sliding back in does not re-press.
        auto it = finger_.find(t.fingerId);
        if (it != finger_.end()) {
            Button b{};
            const bool still = active_ && hit_window(px, py, b) && b == it->second;
            if (!still) {
                input.touch_release(it->second);
                if (lift_clicks(it->second, sticky, now_ms)) emit_feedback(it->second, /*down=*/false);
                if (trace_)
                    std::printf("input:   TOUCH SLIDE-OFF             -> %s released\n",
                                pt::ui::button_name(it->second));
                finger_.erase(it);
            }
        }
    }
}

void SdlTouch::draw(SDL_Renderer* r, const SdlInput& input, const pt::ui::StickyButtons& sticky) const {
    if (!active_ || portrait_) return;   // the portrait cluster is PortraitSkin's

    fill(r, leftBox_, PANEL_BG);
    fill(r, rightBox_, PANEL_BG);

    auto draw_box = [&](const tl::BoxRects& box, int ox, int oy) {
        for (int i = 0; i < box.count; ++i) {
            const tl::ButtonRect& br = box.r[i];
            const SDL_Rect        rc{br.x + ox, br.y + oy, br.w, br.h};
            fill(r, rc, sticky.drawn_down(br.button, input.is_held(br.button)) ? BTN_PRESSED : BTN_NORMAL);
            ptshell::draw_label(r, br.button, rc);
        }
    };
    draw_box(left_, leftBox_.x, leftBox_.y);
    draw_box(right_, rightBox_.x, rightBox_.y);
    // The side boxes have no skin: the default one's material.
    ptshell::draw_faders(r, faders_, faderX_, faderY_, faces_, ptshell::FADER_DARK);
}

uint64_t SdlTouch::signature(const SdlInput& input, const pt::ui::StickyButtons& sticky) const {
    if (!active_) return 0;

    uint64_t bits = 0;
    const auto down = [&](Button b) { return sticky.drawn_down(b, input.is_held(b)); };
    for (int i = 0; i < left_.count; ++i)
        if (down(left_.r[i].button)) bits |= (1ull << static_cast<int>(left_.r[i].button));
    for (int i = 0; i < right_.count; ++i)
        if (down(right_.r[i].button)) bits |= (1ull << static_cast<int>(right_.r[i].button));

    bits ^= ptshell::fader_signature(faces_) & 0x7FFFFFFFFFFFFFFFull;
    // Geometry too, so a resize repaints; bit 63 keeps it non-zero while active.
    return (bits ^ (static_cast<uint64_t>(outW_ & 0xFFFF) << 16) ^
            (static_cast<uint64_t>(outH_ & 0xFFFF) << 32)) | (1ull << 63);
}
