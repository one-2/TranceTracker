#pragma once

// Where the tabletop's cursor is. Nothing here is saved: the steps are in the song.

#include "songcore/arp.h"
#include "tabletop/boxes.h"
#include "tabletop/insert.h"
#include "tabletop/live.h"
#include "tabletop/orbit.h"
#include "tabletop/record.h"
#include "tabletop/returns.h"
#include "tabletop/rig.h"
#include "tabletop/strip.h"
#include "tabletop/synth.h"
#include "ui/modules/drum_panel.h"   // drum_knob_at
#include "tabletop/patches.h"

namespace pt::tabletop {

// What fills the screen: the table, the shelf of devices to add, one device's panel, the mixer, the
// cables, a sequencer, the rack of effect boxes, or one box.
enum class Screen { TABLE, SHELF, DEVICE, DESK, CABLES, SEQ, RACK, BOX, MACRO, INSERT };

// The rows of a device panel, top to bottom (BOOM: its knobs stand above its pads, row_beside).
// LANE and AUTO are a knob lane's (knob_lanes.h): its length with the lock, and its step boxes.
enum class Row { RESET, PATCH, PATTERN, PADS, KNOBS, MACRO, LANE, CHORD, STEPS, ACCENT, SLIDE, AUTO };

// Top to bottom on each kind: the drum machines have pads, the synths knobs, and lanes under the steps.
// CRATE has both.
inline bool kind_has_row(DeviceKind kind, Row row) {
    switch (row) {
        case Row::RESET:  return true;
        case Row::PATCH:  return has_patches(kind);
        case Row::PATTERN:
        case Row::STEPS:  return true;
        case Row::PADS:   return is_drum(kind);
        case Row::KNOBS:  return true;
        case Row::MACRO:  return has_macros(kind);
        case Row::CHORD:  return plays_chords(kind);
        case Row::SLIDE:  return !is_drum(kind);
        case Row::ACCENT: return kind == DeviceKind::ACID || kind == DeviceKind::CRATE;
        case Row::LANE:
        case Row::AUTO:   return engine_of(kind) != nullptr;
    }
    return false;
}

// The next row of the panel above (-1) or below (+1) `row`; `row` itself at the end.
inline Row row_beside(DeviceKind kind, Row row, int by) {
    // RESET and PATCH share the title line: PATCH is the one reached from below.
    if (row == Row::RESET || row == Row::PATCH) {
        if (by < 0) return row;
        return Row::PATTERN;
    }
    if (row == Row::PATTERN && by < 0) return has_patches(kind) ? Row::PATCH : Row::RESET;
    if (kind == DeviceKind::DRUM) {   // as on the TR-808: knobs, the instrument selector, the steps
        constexpr Row DRUM_ROWS[] = {Row::PATTERN, Row::KNOBS, Row::PADS, Row::STEPS};
        int i = 0;
        while (i < 3 && DRUM_ROWS[i] != row) ++i;
        return DRUM_ROWS[std::clamp(i + by, 0, 3)];
    }
    for (int r = static_cast<int>(row) + by; r >= 0 && r <= static_cast<int>(Row::AUTO); r += by)
        if (kind_has_row(kind, static_cast<Row>(r))) return static_cast<Row>(r);
    return row;
}

// The PATTERN row: the eight patterns, then LENGTH, SWING and REC.
inline constexpr int SLOT_LENGTH = PATTERNS;
inline constexpr int SLOT_SWING  = PATTERNS + 1;
inline constexpr int SLOT_REC    = PATTERNS + 2;
inline constexpr int SLOTS       = PATTERNS + 3;
// CLK, the metronome: one more place after REC, only where the unit has one (State::has_click).
inline constexpr int SLOT_CLICK  = SLOTS;
// OVERDUB, only on a synth with knob lanes. It stands between REC and CLK.
inline constexpr int SLOT_OVERDUB = SLOTS + 1;

// The drum pads left to right, by group (rig.h).
inline constexpr int PADS = synth::drums::VOICES;
inline constexpr int PAD_VOICE[PADS] = {
    synth::drums::BD, synth::drums::SD, synth::drums::CP, synth::drums::RS, synth::drums::CH, synth::drums::OH,
    synth::drums::CY, synth::drums::LT, synth::drums::MT, synth::drums::HT, synth::drums::CB};

// The rows of the desk, top to bottom: the knobs as StripKnob numbers them, then the fader, the PRE / POST
// switch of the sends and MUTE. A return's strip (returns.h) has no TRIM, and MIX has no TRIM, sends or
// PRE / POST and TAPE on MUTE's row.
// ⚠️ A saved slider names a row by its number: DRIVE is last here, and stands under TRIM (DESK_ROWS).
enum class DeskRow { TRIM, HI, MID, LOW, REV, DEL, PAN, FILTER, FADER, SEND, MUTE, DRIVE, INSERT };
inline constexpr int STRIPS = 8, STRIP_MIX = STRIPS;

// The rows of LIVE 4's channels, and of its MIX: top to bottom as they stand.
enum class LiveRow { TRIM, HI, MID, LOW, REV, DEL, FILTER, FADER, SEND, MUTE, DRIVE, INSERT };
enum class MixRow { TYPE, DEPTH, ECHO, FADER, TAPE, DRIVE, INSERT };
// The order on the screen: the insert jack at the head of the strip, then the signal's: DRIVE is the input
// stage. (INSERT is after DRIVE in the signal.)
inline constexpr DeskRow DESK_ROWS[] = {DeskRow::INSERT, DeskRow::TRIM, DeskRow::DRIVE, DeskRow::HI,     DeskRow::MID,
                                        DeskRow::LOW,  DeskRow::REV,   DeskRow::DEL,    DeskRow::PAN,
                                        DeskRow::FILTER, DeskRow::FADER, DeskRow::SEND, DeskRow::MUTE};
inline constexpr DeskRow DESK_RETURN_ROWS[] = {DeskRow::INSERT, DeskRow::DRIVE,  DeskRow::HI,    DeskRow::MID,  DeskRow::LOW,
                                               DeskRow::REV,    DeskRow::DEL,   DeskRow::PAN,  DeskRow::FILTER,
                                               DeskRow::FADER,  DeskRow::SEND,  DeskRow::MUTE};
inline constexpr DeskRow DESK_MIX_ROWS[] = {DeskRow::INSERT, DeskRow::DRIVE, DeskRow::HI,     DeskRow::MID,   DeskRow::LOW,
                                            DeskRow::PAN,   DeskRow::FILTER, DeskRow::FADER, DeskRow::MUTE};
inline constexpr LiveRow LIVE_ROWS[] = {LiveRow::INSERT, LiveRow::TRIM, LiveRow::DRIVE,  LiveRow::HI,    LiveRow::MID,
                                        LiveRow::LOW,  LiveRow::REV,    LiveRow::DEL,   LiveRow::FILTER,
                                        LiveRow::FADER, LiveRow::SEND,  LiveRow::MUTE};
inline constexpr MixRow LIVE_MIX_ROWS[] = {MixRow::INSERT, MixRow::TYPE,  MixRow::DEPTH, MixRow::ECHO,
                                           MixRow::DRIVE, MixRow::FADER, MixRow::TAPE};

// The row `by` below `row` in that order; the end one at an end.
template <typename T, int N>
T row_step(const T (&rows)[N], T row, int by) {
    int at = 0;
    while (at < N - 1 && rows[at] != row) ++at;
    return rows[std::clamp(at + by, 0, N - 1)];
}
// Where a knob stands in its column, from the top: DRIVE is the second.
inline constexpr int knob_slot(int row) { return row == 0 ? 0 : row + 1; }
inline constexpr int LIVE_MIX = CHANNELS;   // the strip after the four channels

// The knob on a knob row of either mixer.
inline StripKnob desk_knob(DeskRow row) { return static_cast<StripKnob>(row); }
inline StripKnob live_knob(LiveRow row) { return row == LiveRow::FILTER ? StripKnob::FILTER : static_cast<StripKnob>(row); }
static_assert(static_cast<int>(DeskRow::FILTER) == static_cast<int>(StripKnob::FILTER), "a row per knob");
static_assert(static_cast<int>(LiveRow::DEL) == static_cast<int>(StripKnob::DEL), "a row per knob");

struct DeviceView {
    int kind    = -1;   // the DeviceKind the view was made for
    int pattern = 0;    // the pattern on the panel
    Row row     = Row::STEPS;
    int slot    = 0;    // the cursor on the PATTERN row
    int pad     = 0;    // the drum being edited, an index into PAD_VOICE
    int page    = 0;    // which 16 steps are on the panel
    int step    = 0;    // 0..15, of the page
    int knob    = 0;    // a synth: the knob under the cursor; BOOM: the knob of the column, 0 = LEVEL
    int lanePage = 0;      // the 16 steps of an unlocked knob lane on the AUTO row
    bool ac     = false;   // BOOM: the selector is on AC, the accent track; `pad` keeps the last drum
    int macro   = 0;    // and the macro knob
    int note    = 36;   // the MIDI note a new step takes: the last one used

    int at() const { return page * BLOCK + step; }   // the step of the pattern under the cursor
};

// ─── BOOM's columns ──────────────────────────────────────────────────────────────────────────────
// As on the TR-808: a column for AC and one for each drum, its knobs above its selector button.
inline constexpr int BOOM_COLUMNS = PADS + 1;   // 0 is AC
inline constexpr int BOOM_KNOBS   = 3;          // LEVEL and two places below it

inline int boom_column(const DeviceView& v) { return v.ac ? 0 : v.pad + 1; }

// What stands at place `knob` of the column; `index` gets the drum knob's number.
inline pt::ui::DrumKnob boom_knob(int column, int knob, int& index) {
    index = 0;
    if (knob == 0) return pt::ui::DrumKnob::LEVEL;   // on AC: ACCENT LEVEL
    if (column == 0) return pt::ui::DrumKnob::NONE;
    return pt::ui::drum_knob_at(PAD_VOICE[column - 1], pt::ui::DRUM_COL_KNOB + knob - 1, index);
}

// The lowest knob of the column that is at place `from` or above it.
inline int boom_knob_at_or_above(int column, int from) {
    int index = 0;
    while (from > 0 && boom_knob(column, from, index) == pt::ui::DrumKnob::NONE) --from;
    return from;
}

// ─── The sequencers ──────────────────────────────────────────────────────────────────────────────
// A sequencer shows the device its part is cabled to: the pattern, the page and the step are that
// device's view. Only the row, the knob and the key are its own.

enum class SeqRow { PATTERN, PARTS, KNOBS, KEYS, CHORD, STEPS };

// QUADKEY has parts, MINIKEY keys. ORBIT's lanes are its knobs, and it has no step row. On KNOB ROW a
// knob and its step are one place. CHORD is there only when the part's device plays chords: the caller
// knows which device that is.
inline bool seq_has_row(SeqKind kind, SeqRow row) {
    if (kind == SeqKind::ORBIT) return row == SeqRow::PATTERN || row == SeqRow::KNOBS;
    if (kind == SeqKind::KNOB_ROW) return row == SeqRow::PATTERN || row == SeqRow::CHORD || row == SeqRow::STEPS;
    if (row == SeqRow::PARTS) return kind == SeqKind::QUADKEY;
    if (row == SeqRow::KEYS) return kind == SeqKind::MINIKEY;
    return true;
}

// QUADKEY's knobs, each a value of the step under the cursor.
enum class StepKnob { PITCH, GATE, VEL, SHIFT, CHANCE };
inline constexpr int STEP_KNOBS = 5;
inline constexpr const char* STEP_KNOB_NAMES[STEP_KNOBS] = {"PITCH", "GATE", "VEL", "SHIFT", "CHANCE"};

// MINIKEY's knobs. As a sequencer it has TYPE and GATE; as an arpeggio, all of them.
enum class MiniKnob { TYPE, GATE, MODE, DIVIDE, SWING, OCT };
inline constexpr int MINI_KNOBS = 6, MINI_SEQ_KNOBS = 2;
inline constexpr const char* MINI_KNOB_NAMES[MINI_KNOBS] = {"TYPE", "GATE", "MODE", "DIVIDE", "SWING", "OCT"};

// The modes of the arpeggio, as the generator numbers them.
inline constexpr int ARP_MODE_COUNT = 6;
inline constexpr int ARP_MODE[ARP_MODE_COUNT] = {songcore::ARP_SM_UP,      songcore::ARP_SM_DOWN,
                                                 songcore::ARP_SM_UPDOWN2, songcore::ARP_SM_UPDOWN1,
                                                 songcore::ARP_SM_RANDOM,  songcore::ARP_SM_PLAYED};
inline constexpr const char* ARP_MODE_NAMES[ARP_MODE_COUNT] = {"UP", "DOWN", "INC", "EXC", "RAND", "ORDER"};

// One octave of keys, then WRITE when it arpeggiates.
inline constexpr int PIANO_KEYS = 12, KEY_WRITE = PIANO_KEYS;

// The arpeggio as MINIKEY starts: UP, a note on every 16th, one octave, half a step long.
inline songcore::ArpSettings mini_arp() {
    songcore::ArpSettings s;
    s.smRhythm  = 3;
    s.smOctaves = 1;
    s.smPlayed  = 1;   // the notes take the volume a new note takes
    return s;
}

// The page's 16 steps of the arpeggio, as WRITE puts them: the notes take a new note's volume, and
// the pattern goes on from page to page.
inline songcore::ArpResult mini_write(const songcore::ArpSettings& chord, int instrument,
                                      songcore::InstrumentType type, int page) {
    songcore::Instrument made;
    made.instrumentType = type;
    songcore::PhraseStep step;
    songcore::new_note_volume(made, step);
    songcore::ArpSettings s = chord;
    s.instrument = instrument;
    s.velocities.fill(step.volume);
    s.start = 0;
    songcore::ArpResult r = songcore::arp_generate(songcore::ArpModel::SUMMIT, s);
    if (page == 0 || r.error) return r;
    s.start = page * r.used;
    return songcore::arp_generate(songcore::ArpModel::SUMMIT, s);
}

struct SeqView {
    SeqRow row  = SeqRow::STEPS;
    int    part = 0;
    int    knob = 0;
    int    key  = 0;
};

// ─── The table ───────────────────────────────────────────────────────────────────────────────────
// The places on it, in reading order: the devices, the sequencers, the mixer, then the place that adds
// one.

enum class Item { DEVICE, SEQ, MIXER, ADD };
inline constexpr int TABLE_COLUMNS = 4;
inline int table_count(const Rig& rig) { return rig.count + seq_count(rig) + 2; }
inline Item table_item(const Rig& rig, int cell) {
    if (cell < rig.count) return Item::DEVICE;
    if (cell < rig.count + seq_count(rig)) return Item::SEQ;
    return cell == rig.count + seq_count(rig) ? Item::MIXER : Item::ADD;
}

// The sequencer on a place that holds one.
inline SeqKind table_seq(const Rig& rig, int cell) {
    int n = cell - rig.count;
    for (int k = 0; k < SEQ_KINDS; ++k)
        if (rig.seq[k].placed && n-- == 0) return static_cast<SeqKind>(k);
    return SeqKind::MINIKEY;
}

// And the place of a sequencer that is on the table.
inline int seq_cell(const Rig& rig, SeqKind kind) {
    int cell = rig.count;
    for (int k = 0; k < static_cast<int>(kind); ++k) cell += rig.seq[k].placed;
    return cell;
}

// ─── The MIDI cables ─────────────────────────────────────────────────────────────────────────────

struct PartRef {
    SeqKind seq;
    int     part;
};

// Every part on the table: the rows of the MIDI cable screen.
inline int part_list(const Rig& rig, PartRef (&out)[SEQ_KINDS * MAX_PARTS]) {
    int n = 0;
    for (int k = 0; k < SEQ_KINDS; ++k)
        for (int part = 0; rig.seq[k].placed && part < SEQS[k].parts; ++part)
            out[n++] = PartRef{static_cast<SeqKind>(k), part};
    return n;
}

// The devices a cable of a sequencer on the table can go to.
inline int midi_targets(const Rig& rig, int (&out)[MAX_DEVICES]) {
    const bool drums = rig.seq[static_cast<int>(SeqKind::ORBIT)].placed;
    int        n     = 0;
    for (int k = 0; k < rig.count; ++k)
        if (takes_midi(rig.device[k].kind) || drums) out[n++] = k;
    return n;
}

// ─── The shelf ───────────────────────────────────────────────────────────────────────────────────

inline constexpr int SHELF_KINDS = 5, SHELF_SEQS = 2, SHELF_MIXERS = 3, SHELF_BOXES = 4;
inline constexpr const char* SHELF_NAMES[SHELF_KINDS] = {"DRUMS", "SYNTHS", "SEQS", "MIXERS", "BOXES"};

// The devices under one tab, in KINDS order. MIDI OUT is listed only where the build has MIDI.
inline int shelf_list(int tab, bool midi, DeviceKind (&out)[KIND_COUNT]) {
    int n = 0;
    for (int k = 0; tab < SHELF_SEQS && k < KIND_COUNT; ++k) {
        const DeviceKind kind = static_cast<DeviceKind>(k);
        if (is_drum(kind) != (tab == 0) || (kind == DeviceKind::MIDI && !midi)) continue;
        out[n++] = kind;
    }
    return n;
}

// The rows under one tab: the devices, the sequencers, the mixers or the boxes.
inline int shelf_count(int tab, bool midi) {
    DeviceKind list[KIND_COUNT];
    return tab == SHELF_SEQS ? SEQ_KINDS : tab == SHELF_MIXERS ? MIXERS
           : tab == SHELF_BOXES ? BOX_KINDS : shelf_list(tab, midi, list);
}

struct State {
    bool       open   = false;
    bool       away   = false;      // R+up went to PROJECT: R+down comes back to `screen`
    int        manual = -1;         // the page of the manual on screen (tabletop/manual.h), or -1
    Screen     screen = Screen::TABLE;
    Rig        rig;                // read when the popup opens
    int        cell   = 0;         // the table's cursor
    // A macro knob's screen, of `device` and its view's `macro`: the row (0 the knob, then the knobs it
    // moves, then ADD) and the column (the knob's name, FROM, TO).
    int        macroRow = 0;
    int        macroCol = 0;
    int        tab    = 0;         // the shelf: DRUMS, SYNTHS, SEQS, MIXERS or BOXES
    int        item   = 0;         // and the row under its cursor
    int        used   = -1;        // the device whose knobs are to be remembered (tabletop/memory.h)
    int        laneEdit = -1;      // the knob lane's step whose knobs are being set (Row::AUTO), or -1
    int        device = 0;         // the panel on screen, and the one START plays the pattern of
    DeviceView view[MAX_DEVICES];
    Stash      stash;              // phrases a shorter length took off
    int        strip = 0;          // the desk's cursor: an input, or STRIP_MIX
    int        jack  = 0;          // the cables' cursor: a mixer input
    int        held  = -1;         // the input whose cable is in the hand, or -1
    int        cablePage = 0;      // the cables shown: 0 audio, 1 MIDI
    int        plug      = 0;      // MIDI: the part under the cursor, in part_list
    int        midiHeld  = -1;     // and the part whose cable is in the hand, or -1
    int        target    = 0;      // where that cable is, in midi_targets
    int        seq       = 0;      // the sequencer on screen, a SeqKind
    SeqView    seqView[SEQ_KINDS];
    // ORBIT: the rings as they were last turned, by pattern and lane, and the turn that waits for a yes.
    Ring       ring[PATTERNS][ORBIT_LANES];
    Ring       ringAsked;
    // KNOB ROW: the note of a knob whose step is off, plus one; 0: none yet.
    int        knobNote[PATTERNS][ALL_STEPS] = {};
    bool       arp    = false;     // MINIKEY arpeggiates, else it steps
    int        octave = 3;         // of MINIKEY's keys
    songcore::ArpSettings chord = mini_arp();   // and its arpeggio
    DeskRow    deskRow  = DeskRow::FADER;
    Screen     deskFrom = Screen::TABLE;   // where B on the desk goes back to
    bool       liveBefore = false;         // SONG's LIVE mode as the popup found it
    int        channel    = 0;             // LIVE 4's cursor: a channel, or LIVE_MIX
    LiveRow    liveRow    = LiveRow::FILTER;
    MixRow     mixRow     = MixRow::FADER;
    GroupFader groupFader;
    Recorder   rec;
    int        rack     = 0;       // the rack's cursor: a bus
    int        boxFor   = -1;      // the empty AUX the shelf was opened for, or -1
    int        boxRow   = 0;       // the box's screen: 0 its knobs, 1 the sends into it
    int        boxKnob  = 0;
    int        sendKnob = 0;       // a device
    int        insertAt   = 0;     // the jack of the box on screen (tabletop/insert.h)
    int        insertKnob = 0;
    int        insertFor  = -1;    // the empty jack the shelf was opened for, or -1

    // The jack of the mixer strip under the cursor.
    int insert_here() const {
        if (!live() || on_returns_page(strip)) return strip;
        return channel == LIVE_MIX ? STRIP_MIX : INSERT_LIVE + channel;
    }
    // And is the cursor on it?
    bool on_insert_row() const {
        if (!live() || on_returns_page(strip)) return desk_row() == DeskRow::INSERT;
        return channel == LIVE_MIX ? mixRow == MixRow::INSERT : liveRow == LiveRow::INSERT;
    }

    DeviceView&       cursor() { return view[device]; }
    const DeviceView& cursor() const { return view[device]; }
    // The row under the cursor: MIX left on a row it has not got is on its fader, a return left on TRIM on DRIVE.
    DeskRow desk_row() const {
        if (is_mix_strip(strip)) {
            for (const DeskRow row : DESK_MIX_ROWS)
                if (row == deskRow) return row;
            return DeskRow::FADER;
        }
        return on_returns_page(strip) && deskRow == DeskRow::TRIM ? DeskRow::DRIVE : deskRow;
    }
    bool    desk() const { return screen == Screen::DESK; }   // the mixer's screen, whichever mixer
    bool    live() const { return rig.mixer == MixerKind::LIVE; }
    // A panel with a device behind it.
    bool    panel() const { return screen == Screen::DEVICE && device < rig.count; }
    // The metronome's button: QUADKEY has the KeyStep Pro's, CRATE and SAMPLER the Digitakt's, ACID the TB-303's.
    bool    has_click() const {
        if (screen == Screen::SEQ) return seq == static_cast<int>(SeqKind::QUADKEY);
        if (!panel()) return false;
        const DeviceKind kind = rig.device[device].kind;
        return kind == DeviceKind::ACID || kind == DeviceKind::CRATE || kind == DeviceKind::SAMPLER;
    }
    int     slots() const { return SLOTS + (has_click() ? 1 : 0); }
    // The panel is a synth's with knob lanes: it has OVERDUB, LANE and AUTO.
    bool    has_lanes() const { return panel() && engine_of(rig.device[device].kind) != nullptr; }
    // The place on a panel's PATTERN row left (-1) or right (+1) of `slot`, round the ends.
    int     slot_step(int slot, int by) const {
        int shown[SLOTS + 2], n = 0;
        for (int i = 0; i < SLOTS; ++i) shown[n++] = i;
        if (has_lanes()) shown[n++] = SLOT_OVERDUB;
        if (has_click()) shown[n++] = SLOT_CLICK;
        int at = 0;
        while (at < n - 1 && shown[at] != slot) ++at;
        return shown[((at + by) % n + n) % n];
    }
    // Is a step of the lane being set, so that a knob turn goes on it?
    bool    editing_lane() const { return laneEdit >= 0 && has_lanes() && cursor().row == Row::AUTO; }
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
