#pragma once

// One help entry. The tables are `ui/help_text.h` and `tabletop/help_text.h`.

#include "ui/help_topic.h"

namespace pt::ui {

// Characters beside the mascot: (620 − 3 − 64 − 7) px at CHAR_W = 17. ⚠️ `modules/help_panel.cpp`
// lays out with the same numbers.
inline constexpr int HELP_MAX_CHARS = 32;

// Title characters beside the large mascot in the full overlay (pinned in `modules/help_overlay.h`).
inline constexpr int HELP_TITLE_MAX_CHARS = 26;

inline constexpr int HELP_BODY_LINES = 20;  // the full overlay's room for body…
inline constexpr int HELP_KEY_LINES = 9;    // …and for controls, one gesture per line

// `line1` names the cell, a screen's short label written out ("REV" → REVERB SEND). The full overlay
// shows it, then the body (or `line2`/`line3` where there is none), then every control. A control
// line is buttons, then what they do, short: "A+B reset to 00". The buttons take their own colour
// (`help_key_bytes`), so a capital A, B, L or R that is not a button reads as one there. The guide shows `line1` and two controls: `guide` where it is written,
// else the first two of `keys` — so the two that matter most go first. On an empty cell it shows
// `guideEmpty` where that is written: how to fill it. A null line is a blank row.
// In the body, `*` marks text the overlay draws in the highlight colour — "*6 OP* plays…". The stars
// are not drawn and take no column; they pair up within each line. A body line `""` ends a paragraph
// with a blank row; `HELP_NEW_ROW` only starts the next row, for a list of choices one per row.
inline constexpr const char* HELP_NEW_ROW = "\n";

struct HelpEntry {
    const char* line1 = "";
    const char* line2 = "";
    const char* line3 = "";
    const char* body[HELP_BODY_LINES] = {};
    const char* keys[HELP_KEY_LINES]  = {};
    const char* guide[2]              = {};
    const char* guideEmpty[2]         = {};
};

}  // namespace pt::ui
