#pragma once

// BOOM's panel: a row of sixteen steps per drum of the phrase on screen, with that drum's knobs beside
// it, and an accent row. Reached from the BOOM instrument's PANEL button; B goes back.

#include "songcore/model.h"
#include "ui/canvas.h"
#include "ui/playhead.h"
#include "ui/theme.h"

namespace pt::ui {

// Row 0 is the accent; row 1 + v is voice v. Columns: the drum's name, LEVEL, two knobs, 16 steps.
inline constexpr int DRUM_ROWS     = 1 + synth::drums::VOICES;
inline constexpr int DRUM_COL_NAME = 0, DRUM_COL_LEVEL = 1, DRUM_COL_KNOB = 2, DRUM_COL_STEP = 4;
inline constexpr int DRUM_COLS     = DRUM_COL_STEP + 16;

struct DrumPanelCursor {
    int row    = 1;
    int column = DRUM_COL_STEP;
};

// Which knob of the machine a cell is, for voice `v`.
enum class DrumKnob { NONE, LEVEL, TONE, SWITCH };
// `column` DRUM_COL_KNOB or the one after it: a recorded knob (`index` 0 or 1) or the voice's switch.
inline DrumKnob drum_knob_at(int v, int column, int& index) {
    index = column - DRUM_COL_KNOB;
    if (column == DRUM_COL_LEVEL) return DrumKnob::LEVEL;
    if (index < 0 || index > 1) return DrumKnob::NONE;
    const synth::drums::VoiceDef& d = synth::drums::DEFS[v];
    if (d.knob[index]) return DrumKnob::TONE;
    // The switch sits in the first free knob column.
    if (d.other && index == (d.knob[0] ? 1 : 0)) return DrumKnob::SWITCH;
    return DrumKnob::NONE;
}

struct DrumPanelState {
    const songcore::Phrase& phrase;
    const synth::drums::Patch& patch;
    int             instrument = 0;
    DrumPanelCursor cursor{};
    TrackPlayhead   playheads[8] = {};
    Theme           theme = theme_classic();
};

class DrumPanelModule {
public:
    static constexpr int WIDTH  = 510;
    static constexpr int HEIGHT = 392;

    void draw(Canvas& c, int x, int y, const DrumPanelState& s) const;
};

}  // namespace pt::ui
