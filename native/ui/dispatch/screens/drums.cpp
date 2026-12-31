// BOOM's panel: the drum rows of the phrase on screen (ui/modules/drum_panel.h). It takes its own
// presses; START, SELECT and R+D-PAD go on to the generic path.

#include "ui/dispatch/dispatch_common.h"

#include "songcore/drum_steps.h"

namespace pt::ui {

namespace {

// A column a row has a cell in: the accent row has no knobs, and a drum only those it has.
bool drum_cell_exists(int row, int column) {
    if (column == DRUM_COL_NAME || column == DRUM_COL_LEVEL || column >= DRUM_COL_STEP) return true;
    int k = 0;
    return row > 0 && drum_knob_at(row - 1, column, k) != DrumKnob::NONE;
}

// The nearest cell at or left of `column`.
int drum_column(int row, int column) {
    while (!drum_cell_exists(row, column)) --column;
    return column;
}

}  // namespace

void InputDispatcher::open_drum_panel() {
    s_.drumCursor    = DrumPanelCursor{};
    s_.currentScreen = ScreenType::BOOM;
}

// A on a step adds or removes the drum's hit, or the step's accent; on a name it mutes the drum.
void InputDispatcher::drum_panel_press() {
    const int id = s_.currentInstrument, row = s_.drumCursor.row, col = s_.drumCursor.column;
    Project& p = host_.edit_project();
    Instrument& ins = p.instruments[static_cast<size_t>(id)];
    if (col == DRUM_COL_NAME) {
        if (row == 0) return;
        ins.drum.mute ^= static_cast<uint16_t>(1u << (row - 1));
        host_.push_instrument(id);
        mark_modified();
        return;
    }
    if (col < DRUM_COL_STEP) return;

    songcore::PhraseStep& step =
        p.phrases[static_cast<size_t>(s_.currentPhrase)].steps[static_cast<size_t>(col - DRUM_COL_STEP)];
    if (songcore::drum_step_taken(step, id)) {
        set_status(s_, "STEP HAS ANOTHER SOUND", false);
        return;
    }
    const int mask = songcore::drum_step_mask(step, id);
    if (row == 0) {
        if (mask == 0) {
            set_status(s_, "PUT A HIT THERE FIRST", false);
            return;
        }
        step.volume = step.volume >= songcore::BOOM_ACCENT_VOLUME ? songcore::BOOM_PLAIN_VOLUME
                                                                  : songcore::BOOM_ACCENT_VOLUME;
        mark_modified();
        return;
    }
    const int v = row - 1;
    if (!songcore::drum_step_set(step, id, mask ^ (1 << v))) {
        set_status(s_, "STEP FULL, NO FREE FX COLUMN", false);
        return;
    }
    mark_modified();
    s_.lastEditedInstrument = id;
    // A new hit is heard, unless the song already plays.
    if (!(mask >> v & 1) && !host_.is_playing()) play_drum(v);
}

void InputDispatcher::play_drum(int v) {
    host_.set_preview_track(audition_track());
    host_.preview_note(s_.currentInstrument, songcore::Note{v, 4}, /*durationFrames=*/0);
}

// A+D-PAD turns a knob; `to_default` is A+B. A step's A+D-PAD does nothing: its A already acted.
void InputDispatcher::drum_panel_turn(int by, bool large, bool to_default) {
    const int id = s_.currentInstrument, row = s_.drumCursor.row, col = s_.drumCursor.column;
    if (col == DRUM_COL_NAME || col >= DRUM_COL_STEP) return;
    Project& p = host_.edit_project();
    synth::drums::Patch& patch = p.instruments[static_cast<size_t>(id)].drum;
    const synth::drums::Patch before = patch, fresh;
    const int v = row - 1;
    const int step = by * (large ? 16 : 1);
    const auto byte = [&](uint8_t& value, uint8_t dflt) {
        value = static_cast<uint8_t>(to_default ? dflt : std::clamp(value + step, 0, 0xFF));
    };
    int k = 0;
    if (row == 0) {
        byte(patch.accent, fresh.accent);
    } else {
        switch (drum_knob_at(v, col, k)) {
            case DrumKnob::LEVEL: byte(patch.level[v], fresh.level[v]); break;
            case DrumKnob::TONE:
                patch.knob[v][k] = static_cast<uint8_t>(
                    to_default ? fresh.knob[v][k] : std::clamp(patch.knob[v][k] + by, 0, synth::drums::STEPS - 1));
                break;
            case DrumKnob::SWITCH:
                // Either way flips it: there are two sounds.
                patch.other = static_cast<uint16_t>(to_default ? patch.other & ~(1u << v) : patch.other ^ (1u << v));
                break;
            case DrumKnob::NONE: break;
        }
    }
    if (patch != before) {
        host_.push_instrument(id);
        mark_modified();
    }
}

GestureResult InputDispatcher::drum_screen(Gesture g) {
    DrumPanelCursor& cur = s_.drumCursor;
    const Instrument& ins = host_.project().instruments[static_cast<size_t>(s_.currentInstrument)];
    // A project loaded under the panel may hold another sound in this slot.
    if (ins.instrumentType != songcore::InstrumentType::BOOM) {
        s_.currentScreen = ScreenType::INSTRUMENT;
        return GestureResult::PASS;
    }
    const auto move_row = [&](int by) {
        cur.row    = (cur.row + by + DRUM_ROWS) % DRUM_ROWS;
        cur.column = drum_column(cur.row, cur.column);
    };
    const auto move_column = [&](int by) {
        do cur.column = (cur.column + by + DRUM_COLS) % DRUM_COLS;
        while (!drum_cell_exists(cur.row, cur.column));
    };

    switch (g) {
        case Gesture::DPAD_UP:    move_row(-1); break;
        case Gesture::DPAD_DOWN:  move_row(+1); break;
        case Gesture::DPAD_LEFT:  move_column(-1); break;
        case Gesture::DPAD_RIGHT: move_column(+1); break;

        case Gesture::A:
        case Gesture::A_A:     drum_panel_press(); break;
        case Gesture::A_LEFT:  drum_panel_turn(-1, false, false); break;
        case Gesture::A_RIGHT: drum_panel_turn(+1, false, false); break;
        case Gesture::A_DOWN:  drum_panel_turn(-1, true, false); break;
        case Gesture::A_UP:    drum_panel_turn(+1, true, false); break;
        case Gesture::A_B:     drum_panel_turn(0, false, true); break;

        case Gesture::A_START:
            if (cur.row > 0) play_drum(cur.row - 1);
            break;

        case Gesture::B: s_.currentScreen = ScreenType::INSTRUMENT; break;

        case Gesture::B_LEFT:
        case Gesture::B_RIGHT: {
            const int last = static_cast<int>(host_.project().phrases.size()) - 1;
            s_.currentPhrase = std::clamp(s_.currentPhrase + (g == Gesture::B_LEFT ? -1 : 1), 0, last);
            break;
        }

        case Gesture::START:
        case Gesture::SELECT:
        case Gesture::A_RELEASE:
        case Gesture::STOP_PREVIEW:
            return GestureResult::PASS;

        // To another screen, as from INSTRUMENT, where the panel was opened.
        case Gesture::R_UP:
        case Gesture::R_DOWN:
        case Gesture::R_LEFT:
        case Gesture::R_RIGHT:
            s_.currentScreen = ScreenType::INSTRUMENT;
            return GestureResult::PASS;

        default: break;   // no selection, clipboard or mute chords here
    }
    return GestureResult::TAKEN;
}

// The generic edits never reach a cell here: the screen takes every gesture that would.
CursorContext InputDispatcher::drum_context() const { return cc::none(); }
bool InputDispatcher::drum_edit(const InputAction&) { return false; }

}  // namespace pt::ui
