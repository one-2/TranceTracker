#pragma once

// MIDI FEEL: the patch screen of the rig (songcore/midi_feel.h). The settings on two lines, then each
// OUT socket with the devices its cable reaches: a chain hangs each from the one before, a THRU box
// hangs them all from one line. Every row ends in the delay that device gets on this song.
// B is the only way out. Buttons only: there is no touch or mouse on it.

#include <string>
#include <vector>

#include "songcore/midi_feel.h"
#include "songcore/model.h"
#include "ui/canvas.h"
#include "ui/cursor.h"
#include "ui/theme.h"

namespace pt::ui {

// A cursor row. The two settings lines are rows 0 and 1, then the list.
struct FeelRow {
    enum class Kind { SETTINGS, TIMES, OUTPUT, DEVICE, ADD };
    Kind kind   = Kind::SETTINGS;
    int  output = 0;    // OUTPUT and DEVICE
    int  device = -1;   // DEVICE: its index in MidiFeel::devices
};
inline constexpr int FEEL_LIST_FIRST = 2;

// Columns, from 1.
inline constexpr int FEEL_COL_ON = 1, FEEL_COL_RUNNING = 2, FEEL_COL_SEED = 3;
inline constexpr int FEEL_COL_JITTER = 1, FEEL_COL_THRU = 2;
inline constexpr int FEEL_COL_PLUG = 1, FEEL_COL_INST = 2, FEEL_COL_RESPONSE = 3;

std::vector<FeelRow> feel_rows(const songcore::MidiFeel& f);

int feel_max_column(const FeelRow& row);

// The row holding device `device`, or 0.
int feel_row_of_device(const songcore::MidiFeel& f, int device);

// ─── Moving a cable ──────────────────────────────────────────────────────────────────────────────

// One step up or down the list: past the end of a socket onto the next one. Returns the device's new
// index, its old one where there is nowhere to go.
int feel_step_device(songcore::MidiFeel& f, int device, int delta);

// A new box for `preferred`, else the first instrument not patched, at the end of the last socket in
// use. Returns its index, or -1 when the rig is full.
int feel_add_device(songcore::Project& p, int preferred);

struct MidiFeelState {
    const songcore::Project& project;
    songcore::FeelStats      stats{};
    int                      startRow     = 0;    // the song row the stats were measured from
    int                      cursorRow    = 0;
    int                      cursorColumn = 1;
    int                      held         = -1;   // the device whose plug is in the hand

    Theme theme = theme_classic();
};

// The screen's bottom line: what A does here, or what the numbers are.
std::string midi_feel_footer(const MidiFeelState& s);

struct MidiFeelInputResult {
    bool modified    = false;
    bool rowsChanged = false;   // a box went: the cursor may be past the end
};

class MidiFeelModule {
  public:
    static constexpr int WIDTH  = 510;
    static constexpr int HEIGHT = 392;

    // Inside the module.
    static constexpr int SETTINGS_Y = 24;
    static constexpr int TIMES_Y    = SETTINGS_Y + 21;
    static constexpr int HEADING_Y  = TIMES_Y + 27;
    static constexpr int LIST_Y     = HEADING_Y + 21;
    static constexpr int FOOTER_Y   = LIST_Y + 13 * 21 + 3;
    static constexpr int MODE_X     = 58;    // SERIES / PARALLEL

    void draw(Canvas& c, int x, int y, const MidiFeelState& s) const;

    CursorContext cursor_context(const MidiFeelState& s) const;

    // A+D-PAD and A+B. ADD and the cable are the dispatcher's.
    MidiFeelInputResult handle_input(songcore::Project& project, int cursor_row, int cursor_column,
                                     const InputAction& action) const;
};

}  // namespace pt::ui
