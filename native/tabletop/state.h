#pragma once

// Where the tabletop's cursor is. Nothing here is saved: the steps are in the song.

#include "tabletop/rig.h"

namespace pt::tabletop {

// What fills the screen: the table, the shelf of devices to add, one device's panel, the mixer, or the
// cables.
enum class Screen { TABLE, SHELF, DEVICE, DESK, CABLES };

// The rows of a device panel, top to bottom.
enum class Row { PATTERN, PADS, KNOBS, STEPS, ACCENT, SLIDE };

// Top to bottom on each kind: BOOM has drums; the synths have knobs, and lanes under the steps.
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
    int kind    = -1;   // the DeviceKind the view was made for
    int pattern = 0;    // the pattern on the panel
    Row row     = Row::STEPS;
    int slot    = 0;    // the cursor on the PATTERN row
    int pad     = 0;    // the drum being edited, an index into PAD_VOICE
    int page    = 0;    // which 16 steps are on the panel
    int step    = 0;    // 0..15, of the page
    int knob    = 0;    // a synth: the knob under the cursor
    int note    = 36;   // the MIDI note a new step takes: the last one used

    int at() const { return page * BLOCK + step; }   // the step of the pattern under the cursor
};

// ─── The table ───────────────────────────────────────────────────────────────────────────────────
// The places on it, in reading order: the devices, the mixer, then the place that adds one.

enum class Item { DEVICE, MIXER, ADD };
inline constexpr int TABLE_COLUMNS = 4, TABLE_PLACES = 12;

inline int table_count(const Rig& rig) { return rig.count + 2; }
inline Item table_item(const Rig& rig, int cell) {
    if (cell < rig.count) return Item::DEVICE;
    return cell == rig.count ? Item::MIXER : Item::ADD;
}

// ─── The shelf ───────────────────────────────────────────────────────────────────────────────────

inline constexpr int SHELF_KINDS = 2;   // DRUMS, SYNTHS
inline constexpr const char* SHELF_NAMES[SHELF_KINDS] = {"DRUMS", "SYNTHS"};

// The devices under one tab, in KINDS order. MIDI OUT is listed only where the build has MIDI.
inline int shelf_list(int tab, bool midi, DeviceKind (&out)[KIND_COUNT]) {
    int n = 0;
    for (int k = 0; k < KIND_COUNT; ++k) {
        const DeviceKind kind = static_cast<DeviceKind>(k);
        if ((kind == DeviceKind::DRUM) != (tab == 0) || (kind == DeviceKind::MIDI && !midi)) continue;
        out[n++] = kind;
    }
    return n;
}

struct State {
    bool       open   = false;
    Screen     screen = Screen::TABLE;
    Rig        rig;                // read when the popup opens
    int        cell   = 0;         // the table's cursor
    int        tab    = 0;         // the shelf: DRUMS or SYNTHS
    int        item   = 0;         // and the device under its cursor
    int        device = 0;         // the panel on screen, and the one START plays the pattern of
    DeviceView view[MAX_DEVICES];
    Stash      stash;              // phrases a shorter length took off
    int        strip = 0;          // the desk's cursor: an input, or STRIP_MIX
    int        jack  = 0;          // the cables' cursor: a mixer input
    int        held  = -1;         // the input whose cable is in the hand, or -1
    DeskRow    deskRow  = DeskRow::FADER;
    Screen     deskFrom = Screen::TABLE;   // where B on the desk goes back to
    bool       liveBefore = false;         // SONG's LIVE mode as the popup found it

    DeviceView&       cursor() { return view[device]; }
    const DeviceView& cursor() const { return view[device]; }
    // MIX has one row, whatever row the tracks are left on.
    DeskRow desk_row() const { return strip == STRIP_MIX ? DeskRow::FADER : deskRow; }
    bool    desk() const { return screen == Screen::DESK; }
    // A panel with a device behind it.
    bool    panel() const { return screen == Screen::DEVICE && device < rig.count; }
    // The track of the desk's strip under the cursor, or -1 on MIX.
    int     strip_track() const { return strip < STRIPS ? rig.input[strip] : -1; }
};

// A view as a device of `kind` first shows it.
inline DeviceView fresh_view(DeviceKind kind, int pattern) {
    DeviceView v;
    v.kind    = static_cast<int>(kind);
    v.pattern = pattern;
    v.note    = kind_def(kind).note;
    return v;
}

}  // namespace pt::tabletop
