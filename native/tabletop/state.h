#pragma once

// Where the tabletop's cursor is. Nothing here is saved: the steps are in the song.

#include "tabletop/rig.h"

namespace pt::tabletop {

// The rows of a device panel, top to bottom.
enum class Row { PATTERN, PADS, STEPS };

// The PATTERN row: the eight patterns, then LENGTH.
inline constexpr int SLOT_LENGTH = PATTERNS;
inline constexpr int SLOTS       = PATTERNS + 1;

// The drum pads left to right, by group (rig.h).
inline constexpr int PADS = synth::drums::VOICES;
inline constexpr int PAD_VOICE[PADS] = {
    synth::drums::BD, synth::drums::SD, synth::drums::CP, synth::drums::RS, synth::drums::CH, synth::drums::OH,
    synth::drums::CY, synth::drums::LT, synth::drums::MT, synth::drums::HT, synth::drums::CB};

struct DeviceView {
    int pattern = 0;   // the pattern on the panel
    Row row     = Row::STEPS;
    int slot    = 0;   // the cursor on the PATTERN row
    int pad     = 0;   // the drum being edited, an index into PAD_VOICE
    int page    = 0;   // which 16 steps are on the panel
    int step    = 0;   // 0..15, of the page

    int at() const { return page * BLOCK + step; }   // the step of the pattern under the cursor
};

struct State {
    bool       open = false;
    Rig        rig;                // read when the popup opens
    int        device = 0;         // the panel on screen
    DeviceView view[DEVICES];
    Stash      stash;              // phrases a shorter length took off
    bool       liveBefore = false;   // SONG's LIVE mode as the popup found it

    DeviceView&       cursor() { return view[device]; }
    const DeviceView& cursor() const { return view[device]; }
};

}  // namespace pt::tabletop
