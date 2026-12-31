#pragma once

// The three faders on the case (songcore's SliderMap says what each moves). Where they stand, and
// whether each has picked its value up. Not saved: a fader's place is the hardware's, not the song's.

#include <string>

#include "songcore/model.h"

namespace pt::ui {

inline constexpr int SLIDER_TOP    = 255;   // a fader's place: 0 at the bottom, this at the top
inline constexpr int SLIDER_PICKUP = 2;     // a fader this near the value has it

struct SliderState {
    int                 pos[songcore::SLIDERS] = {};
    bool                engaged[songcore::SLIDERS] = {};
    int                 last[songcore::SLIDERS] = {};     // the value it left there
    songcore::SliderMap held[songcore::SLIDERS];          // and on what
};

// What the case shows of one fader.
struct SliderFace {
    int         pos    = 0;
    bool        mapped = false;
    std::string name;          // "ACID CUTOFF"; empty while not mapped or gone
    std::string value;         // "80"
    int         pickup = -1;   // where the fader takes the value over, or -1: it has it, or none
    bool operator==(const SliderFace& o) const {
        return pos == o.pos && mapped == o.mapped && name == o.name && value == o.value && pickup == o.pickup;
    }
};

}  // namespace pt::ui
