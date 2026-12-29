#pragma once

// Where the tabletop's cursor is. Nothing here is saved: the steps are in the song.

#include "tabletop/rig.h"

namespace pt::tabletop {

// The rows of a device panel, top to bottom.
enum class Row { PATTERN, PADS, KNOBS, STEPS, ACCENT, SLIDE };

// Top to bottom on each kind: BOOM has drums; ACID and MONO have knobs, and lanes under the steps.
inline bool kind_has_row(DeviceKind kind, Row row) {
    switch (row) {
        case Row::PATTERN:
        case Row::STEPS:  return true;
        case Row::PADS:   return kind == DeviceKind::DRUM;
        case Row::KNOBS:
        case Row::SLIDE:  return kind != DeviceKind::DRUM;
        case Row::ACCENT: return kind == DeviceKind::ACID;   // only ACID has an accent
    }
    return false;
}

// The next row of the panel above (-1) or below (+1) `row`; `row` itself at the end.
inline Row row_beside(DeviceKind kind, Row row, int by) {
    for (int r = static_cast<int>(row) + by; r >= 0 && r <= static_cast<int>(Row::SLIDE); r += by)
        if (kind_has_row(kind, static_cast<Row>(r))) return static_cast<Row>(r);
    return row;
}

// The PATTERN row: the eight patterns, then LENGTH.
inline constexpr int SLOT_LENGTH = PATTERNS;
inline constexpr int SLOTS       = PATTERNS + 1;

// The drum pads left to right, by group (rig.h).
inline constexpr int PADS = synth::drums::VOICES;
inline constexpr int PAD_VOICE[PADS] = {
    synth::drums::BD, synth::drums::SD, synth::drums::CP, synth::drums::RS, synth::drums::CH, synth::drums::OH,
    synth::drums::CY, synth::drums::LT, synth::drums::MT, synth::drums::HT, synth::drums::CB};

// The rows of the desk. Its ninth strip, MIX, has the fader only.
enum class DeskRow { REV, DEL, PAN, MUTE, FADER };
inline constexpr int STRIPS = 8, STRIP_MIX = STRIPS;

struct DeviceView {
    int pattern = 0;   // the pattern on the panel
    Row row     = Row::STEPS;
    int slot    = 0;   // the cursor on the PATTERN row
    int pad     = 0;   // the drum being edited, an index into PAD_VOICE
    int page    = 0;   // which 16 steps are on the panel
    int step    = 0;   // 0..15, of the page
    int knob    = 0;   // ACID and MONO: the knob under the cursor
    int note    = 36;  // the MIDI note a new step takes: the last one used

    int at() const { return page * BLOCK + step; }   // the step of the pattern under the cursor
};

struct State {
    bool       open = false;
    Rig        rig;                // read when the popup opens
    int        device = 0;         // the panel on screen
    DeviceView view[DEVICES];
    Stash      stash;              // phrases a shorter length took off
    bool       desk  = false;      // the mixer is on screen, not the panel
    int        strip = 0;          // its cursor: a track, or STRIP_MIX
    DeskRow    deskRow = DeskRow::FADER;
    bool       liveBefore = false;   // SONG's LIVE mode as the popup found it

    State() { view[2].note = 48; }   // MONO starts an octave over ACID

    DeviceView&       cursor() { return view[device]; }
    const DeviceView& cursor() const { return view[device]; }
    // MIX has one row, whatever row the tracks are left on.
    DeskRow desk_row() const { return strip == STRIP_MIX ? DeskRow::FADER : deskRow; }
};

}  // namespace pt::tabletop
