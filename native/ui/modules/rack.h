#pragma once

// The rack: one full-screen panel per synth engine, laid out like the machine it copies (ACID TB-303,
// POLY Juno-106, MONO SH-101, the fourth engine an Alpha Juno). INSTRUMENT's synth drawing opens it.
// Original drawing, no maker names and no logos, in the theme's colours.
//
// A panel control is a view of one engine parameter, or of one part of a parameter that packs two
// settings (a hex digit of HPF.NS, the pulse switches in POLY's SWITCH). Every part of every parameter
// has its control; tools/tests/rack_tests checks that, and that each one changes the sound.

#include <cstdint>
#include <string>

#include "songcore/model.h"
#include "songcore/param_lock.h"
#include "ui/canvas.h"
#include "ui/cursor.h"
#include "ui/help_topic.h"
#include "ui/theme.h"

namespace pt::ui {

enum class RackKind { KNOB, SLIDER, SWITCH };

// How a control reads its value out of the parameter's byte (songcore/param_lock.h).
using RackField = songcore::ParamField;

struct RackControl {
    const char*        label;
    const char*        param;   // the engine's name for it (synth::va::Param::name)
    RackKind           kind;
    HelpTopic          help;
    RackField          field = RackField::BITS;
    int                shift = 0, mask = 0xFF, unit = 1;
    int                count = 0;                 // values of a part; 0 = the whole byte, 00..top
    const char* const* names = nullptr;           // a SWITCH's positions, `count` of them
};

// A titled group of the next `count` controls, in row `row`. `count` 0: the display.
struct RackSection {
    const char* title;
    int         row;
    int         count;
};

struct RackPanel {
    const char*        kind;       // under the engine's name: what sort of machine it is
    const RackControl* controls;
    int                controlCount;
    const RackSection* sections;
    int                sectionCount;
    int                rows;
};

// A knob of radius `r`; `turn` 0..1. The tabletop draws it too.
void draw_knob(Canvas& c, int cx, int cy, int r, double turn, bool centre_mark, const Theme& t);

// `engine` is songcore::va_engine_index.
const RackPanel& rack_panel(int engine);

struct RackRect {
    int x, y, w, h;
};

// Where control `index` stands on the 640×480 canvas.
RackRect rack_cell(int engine, int index);

// The control the D-pad lands on from `index`. `dr` and `dc` are −1, 0 or +1, one of them 0. Left and
// right walk the row and stop at its ends; up and down wrap, to the nearest control of that row.
int rack_move(int engine, int index, int dr, int dc);

// What `control` shows for the parameter byte `byte`, of a parameter whose highest value is `top`.
int rack_get(const RackControl& control, uint8_t byte, uint8_t top);
// The control's part of its parameter byte, and the key a step stores a change of it under.
songcore::ParamPart rack_part(const RackControl& control);
std::string         rack_key(int engine, int index);
// The control a stored key belongs to, or null (another build's).
const RackControl*  rack_key_control(const std::string& key);

// ── The transport under the panel ────────────────────────────────────────────────────────────────
enum class RackButton { PLAY, STOP, REC, LOOP, UNDO, REDO, UNDO_TAKE, REDO_TAKE, COUNT };
inline constexpr int RACK_BUTTONS = static_cast<int>(RackButton::COUNT);
RackRect  rack_button_cell(int button);
HelpTopic rack_button_topic(int button);
// The D-pad with the transport under the panel: `button` is -1 on a control. Up and down go round
// through the transport.
void rack_move_with_transport(int engine, int& control, int& button, int dr, int dc);

// What the panel shows besides the instrument.
struct RackChrome {
    int      button = -1;           // under the cursor; -1 = the cursor is on a control
    bool     playing = false, armed = false, recording = false, loop = false;
    int      step = -1;             // ≥ 0: PARAM's step is on the panel, and no transport
    int      phrase = 0, changes = 0;
    uint64_t marked = 0;            // a bit per control the step changes
    std::string status;             // the app's status line: the panel covers it
    bool        statusGood = true;
};

// The byte with that part set to `value`.
uint8_t rack_set(const RackControl& control, uint8_t byte, uint8_t top, int value);
// How many values the control has now (MONO's amounts depend on their switch).
int rack_count(const RackControl& control, uint8_t byte, uint8_t top);

// The cell under the rack's cursor, and an edit of it. An instrument with no engine has neither.
CursorContext rack_context(const songcore::Instrument& ins, int index);
bool          rack_edit(songcore::Instrument& ins, int index, const InputAction& action);
HelpTopic     rack_topic(const songcore::Instrument& ins, int index);

class RackModule {
public:
    static constexpr int WIDTH  = DESIGN_W;
    static constexpr int HEIGHT = DESIGN_H;

    // The whole screen. `cursor` is a control's index.
    void draw(Canvas& c, const songcore::Instrument& ins, int cursor, const Theme& t,
              const RackChrome& chrome = {}) const;
};

}  // namespace pt::ui
