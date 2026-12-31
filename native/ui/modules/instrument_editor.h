#pragma once

// The instrument editor: everything a voice reads at trigger time. A form, not a grid — which cell
// sits where is one table per type (`ui/instrument_row_layout.h`), and everything here switches on
// the cell that table names, never on a row number.
// TYPE's LOAD/EDIT act on the source; INST PRESET's SAVE/LOAD a whole .pti; PATCH picks inside an SF2.
//
// EXTERNAL has no source and no voice — its events leave over a cable, so every cell is a byte sent:
//   CHAN  1-16, stored 0-15
//   BANK  "----" = none; else 14-bit, sent as CC0/CC32 before the program (four digits, so a DUAL row)
//   PROG  "--" = none; else sent with the first note-on
//   VOL   scales note-on velocity · PAN sent as CC 10, de-duplicated per channel
//   LEN   gate length in ticks, 00 = gate-to-next (midi_out.h `end_note`)
//   CC A-D  number + default value, "--" when unused; the defaults ride every note-on

#include <string>
#include <vector>

#include "songcore/midi_map.h"
#include "songcore/model.h"
#include "ui/canvas.h"
#include "ui/cursor.h"
#include "ui/instrument_row_layout.h"
#include "ui/modules/rack.h"
#include "ui/theme.h"

namespace pt::ui {

// The model stores the string (filter, loop) or its index (slice).
inline const std::vector<std::string>& slice_modes() {
    static const std::vector<std::string> v{"OFF", "CUT", "TRU"};
    return v;
}
inline const std::vector<std::string>& filter_types() {
    static const std::vector<std::string> v{"off", "lp", "ld", "k35", "bp", "nt", "hp"};
    return v;
}
inline const std::vector<std::string>& loop_modes() {
    static const std::vector<std::string> v{"off", "fwd", "png", "osc"};
    return v;
}

struct InstrumentEditorState {
    const songcore::Instrument& instrument;
    int cursorRow    = 0;
    int cursorColumn = 1;

    // The SF2's preset list as the engine reads it; zeroes and "---" with no SoundFont.
    std::string sfPresetName{};
    int         sfPresetCount = 0;
    int         sfPresetIndex = 0;

    // FM's PATCH row: where the patch sits in its folder's list (−1: not in it) and the list's length.
    int fmPatchIndex = -1;
    int fmPatchCount = 0;

    // LOOP may step onto `osc` (platform_caps.h `loopWindow`). Only the cursor asks, so a saved `osc`
    // still draws on every build.
    bool allowOscLoop = true;

    // The synth engine's drawing (ui/modules/synth_art.h): drawn or not, and its keys that are down.
    bool     synthArt     = false;
    uint64_t synthArtKeys = 0;

    Theme theme = theme_classic();

    songcore::InstrumentType type() const { return instrument.instrumentType; }

    bool is_external() const {
        return instrument.instrumentType == songcore::InstrumentType::EXTERNAL;
    }
};

struct InstrumentInputResult {
    bool modified = false;

    // The PRESET row was stepped; only the engine has the SF2's list, so the dispatcher resolves it.
    bool presetIndexChanged = false;
    int  presetIndex        = 0;

    // FM's PATCH row was stepped to `fmPatchIndex`: only the dispatcher has the files.
    bool fmPatchChanged = false;
    int  fmPatchIndex   = 0;
};

// The label of a cell's value: "DRIVE"; "VALUE" for one with no short name.
const char* instrument_cell_name(InstrumentCell cell);

class InstrumentEditorModule {
public:
    static constexpr int WIDTH  = 510;
    static constexpr int HEIGHT = 392;

    // Where the synth's drawing starts, from the module's left: right of the parameters' values.
    static constexpr int ART_X = 216;

    // The synth drawing's box from the module's left top, where the cursor's way into the rack stands;
    // with SYNTH ART off (`art` false) the word RACK stands there instead. Zero width:
    // no engine, so neither.
    static RackRect rack_box(songcore::InstrumentType type, int cursor_row, bool art);

    void draw(Canvas& c, int x, int y, const InstrumentEditorState& s) const;

    CursorContext cursor_context(const InstrumentEditorState& s) const;

    // What the cell under the cursor is called, for MIDI learn. ⚠️ The scope is left at 0 for the
    // caller. ⚠️ The type selects the row map: a mapping stored as a row would move with the type.
    songcore::MapTarget map_target(const InstrumentEditorState& s) const;

    // Its own `instrumentType` selects the row map.
    InstrumentInputResult handle_input(songcore::Instrument& ins, int cursor_row, int cursor_column,
                                       const InputAction& action) const;

private:
    // The EQ cell gets the shared EQ painter.
    void draw_cell(Canvas& c, int label_x, int value_x, int text_y, InstrumentCell cell,
                   int cc_slot_index, bool is_cursor, const InstrumentEditorState& s) const;

    void draw_type_load_row(Canvas& c, int x, int y, int name_x, const songcore::Instrument& ins,
                            int cursor_row, int cursor_column, int this_row, const Theme& t) const;

    void draw_section_source_row(Canvas& c, int x, int y, int name_x, int cursor_row,
                                 int cursor_column, int this_row, const Theme& t) const;
};

}  // namespace pt::ui
