#pragma once

// BOOM's knobs by column, for its panel and the tabletop.

#include "synths/drums/drum-kit.h"

namespace pt::ui {

// Columns of BOOM's panel: the drum's name, LEVEL, two knobs, 16 steps.
inline constexpr int DRUM_COL_NAME = 0, DRUM_COL_LEVEL = 1, DRUM_COL_KNOB = 2, DRUM_COL_STEP = 4;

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

}  // namespace pt::ui
