#pragma once

// The tabletop drawn in the tracker frame's editor place (ui/layout.h): a title and one panel. The top
// panel and the right bar are the tracker's own. The manual covers the whole screen. Drawing only.

#include <string>

#include "songcore/model.h"
#include "tabletop/state.h"
#include "ui/canvas.h"
#include "ui/playhead.h"
#include "ui/theme.h"

namespace pt::tabletop {

struct DrawState {
    const songcore::Project&     project;
    const State&                 state;
    const pt::ui::Theme&         theme;
    const pt::ui::TrackPlayhead* playheads;   // 8, one per track
    bool                         playing = false;
    const pt::ui::LiveQueue*     queue        = nullptr;   // 8, one per track
    int                          blinkPhaseMs = 0;
    const float*                 trackPeaks   = nullptr;   // 16, L and R a track; the desk's meters
    const float*                 masterPeaks  = nullptr;   // 2
    bool                         midi         = false;     // the shelf lists MIDI OUT
    int                          busBudget    = 0;         // the rack says which boxes run
    int                          tapeSeconds  = -1;        // the tape's clock; -1: it is off
    bool                         click        = false;     // the metronome is on
    const float*                 sendPeaks    = nullptr;   // 4: REV and DEL, L and R
    const float*                 busPeaks     = nullptr;   // 12: AUX 1..6
    mutable EqCommands           eqCommands{};             // filled as the frame asks
};

void draw(pt::ui::Canvas& c, const DrawState& s);

}  // namespace pt::tabletop
