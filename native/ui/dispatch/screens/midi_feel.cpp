// MIDI FEEL: its buttons.

#include "ui/dispatch/dispatch_common.h"

#include "songcore/feel_measure.h"
#include "songcore/render.h"   // song_section_start
#include "ui/navigation.h"

#include <algorithm>

namespace pt::ui {

// ─── The buttons ─────────────────────────────────────────────────────────────────────────────────

GestureResult InputDispatcher::midi_feel_screen(Gesture g) {
    // A plug in the hand: the D-pad moves it (A may still be down), A drops it, B puts it back.
    if (s_.feelHeld >= 0) {
        switch (g) {
            case Gesture::DPAD_UP:
            case Gesture::A_UP:   midi_feel_move(-1); return GestureResult::TAKEN;
            case Gesture::DPAD_DOWN:
            case Gesture::A_DOWN: midi_feel_move(+1); return GestureResult::TAKEN;
            case Gesture::A:      s_.feelHeld = -1;   return GestureResult::TAKEN;
            case Gesture::B: {
                Project& p = host_.edit_project();
                s_.feelHeld = -1;
                if (p.midiFeel.devices != s_.feelBackup) {
                    p.midiFeel.devices = s_.feelBackup;
                    midi_feel_changed();
                }
                clamp_midi_feel_cursor();
                return GestureResult::TAKEN;
            }
            case Gesture::DPAD_LEFT:
            case Gesture::DPAD_RIGHT:
            case Gesture::A_LEFT:
            case Gesture::A_RIGHT:
            case Gesture::A_B:    return GestureResult::TAKEN;
            default:              return GestureResult::PASS;
        }
    }
    switch (g) {
        case Gesture::A: midi_feel_action();             return GestureResult::TAKEN;
        case Gesture::B: leave_to(s_.feelReturnScreen);  return GestureResult::TAKEN;
        default:         return GestureResult::PASS;
    }
}

void InputDispatcher::open_midi_feel() {
    s_.feelHeld = -1;
    clamp_midi_feel_cursor();
    midi_feel_measure();
    s_.feelReturnScreen = s_.currentScreen;
    go_to_screen(s_, {ScreenType::MIDI_FEEL, s_.previousColumn});
}

void InputDispatcher::midi_feel_action() {
    const std::vector<FeelRow> rows = feel_rows(s_.project->midiFeel);
    if (s_.feelCursor.row < 0 || s_.feelCursor.row >= static_cast<int>(rows.size())) return;
    const FeelRow& r = rows[static_cast<size_t>(s_.feelCursor.row)];

    if (r.kind == FeelRow::Kind::DEVICE && s_.feelCursor.column == FEEL_COL_PLUG) {
        midi_feel_take(r.device);
    } else if (r.kind == FeelRow::Kind::ADD) {
        Project&  p = host_.edit_project();
        const int d = feel_add_device(p, s_.currentInstrument);
        if (d < 0) return;
        midi_feel_changed();
        s_.feelCursor = {feel_row_of_device(p.midiFeel, d), FEEL_COL_INST};
    }
}

void InputDispatcher::midi_feel_take(int device) {
    s_.feelHeld   = device;
    s_.feelBackup = s_.project->midiFeel.devices;
    s_.feelCursor = {feel_row_of_device(s_.project->midiFeel, device), FEEL_COL_PLUG};
}

void InputDispatcher::midi_feel_move(int delta) {
    Project&                              p      = host_.edit_project();
    const std::vector<songcore::FeelDevice> before = p.midiFeel.devices;
    s_.feelHeld = feel_step_device(p.midiFeel, s_.feelHeld, delta);
    if (p.midiFeel.devices != before) midi_feel_changed();
    s_.feelCursor = {feel_row_of_device(p.midiFeel, s_.feelHeld), FEEL_COL_PLUG};
}

void InputDispatcher::midi_feel_changed() {
    mark_modified();
    midi_feel_measure();
}

void InputDispatcher::midi_feel_measure() {
    s_.feelStartRow = songcore::song_section_start(*s_.project, s_.songCursor.row);
    s_.feelStats    = songcore::measure_feel(*s_.project, host_.sample_rate(), s_.feelStartRow);
}

void InputDispatcher::clamp_midi_feel_cursor() {
    const std::vector<FeelRow> rows = feel_rows(s_.project->midiFeel);
    s_.feelCursor.row    = std::clamp(s_.feelCursor.row, 0, static_cast<int>(rows.size()) - 1);
    s_.feelCursor.column = std::clamp(s_.feelCursor.column, 1,
                                      feel_max_column(rows[static_cast<size_t>(s_.feelCursor.row)]));
}

// ─── The cursor and the edit ─────────────────────────────────────────────────────────────────────

CursorContext InputDispatcher::midi_feel_context() const {
    MidiFeelState fs{*s_.project};
    fs.cursorRow    = s_.feelCursor.row;
    fs.cursorColumn = s_.feelCursor.column;
    fs.held         = s_.feelHeld;
    return midiFeel_.cursor_context(fs);
}

bool InputDispatcher::midi_feel_edit(const InputAction& action) {
    if (s_.feelHeld >= 0) return false;
    Project& p = host_.edit_project();
    const MidiFeelInputResult r =
        midiFeel_.handle_input(p, s_.feelCursor.row, s_.feelCursor.column, action);
    if (r.rowsChanged) clamp_midi_feel_cursor();
    // The caller marks the song; the delays are read off the song as it now is.
    if (r.modified) midi_feel_measure();
    return r.modified;
}

}  // namespace pt::ui
