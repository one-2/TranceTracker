// The rack: a synth engine's panel (ui/modules/rack.h), opened from INSTRUMENT's drawing.

#include "ui/dispatch/dispatch_common.h"

namespace pt::ui {

void InputDispatcher::open_rack() {
    s_.currentScreen = ScreenType::RACK;
}

GestureResult InputDispatcher::rack_screen(Gesture g) {
    switch (g) {
        // The D-pad moves (cursor_move.h); A + D-pad and A+B are the generic edit of the control.
        case Gesture::DPAD_UP:
        case Gesture::DPAD_DOWN:
        case Gesture::DPAD_LEFT:
        case Gesture::DPAD_RIGHT:
        case Gesture::A_UP:
        case Gesture::A_DOWN:
        case Gesture::A_LEFT:
        case Gesture::A_RIGHT:
        case Gesture::A_B:
        case Gesture::SELECT:    // help on the control
        case Gesture::R_START:   // the song, as from INSTRUMENT
            return GestureResult::PASS;

        // Back to INSTRUMENT with its cursor where it was: not `leave_to`, which may reset it.
        case Gesture::B:
            s_.currentScreen = ScreenType::INSTRUMENT;
            return GestureResult::TAKEN;

        // Both play the instrument: START alone has no phrase to play here.
        case Gesture::START:
        case Gesture::A_START:       return instrument_audition(Gesture::A_START);
        case Gesture::STOP_PREVIEW:  return instrument_audition(g);

        // Nothing moves off the panel by R + D-pad, and there is nothing to select, copy or mute.
        default:
            return GestureResult::TAKEN;
    }
}

CursorContext InputDispatcher::rack_context() const {
    const Instrument& ins = s_.project->instruments[static_cast<size_t>(s_.currentInstrument)];
    const int         va  = songcore::va_engine_index(ins.instrumentType);
    return va < 0 ? cc::none() : pt::ui::rack_context(ins, s_.rackCursor[va]);
}

bool InputDispatcher::rack_edit(const InputAction& action) {
    Instrument& ins = host_.edit_project().instruments[static_cast<size_t>(s_.currentInstrument)];
    const int   va  = songcore::va_engine_index(ins.instrumentType);
    return va >= 0 && pt::ui::rack_edit(ins, s_.rackCursor[va], action);
}

}  // namespace pt::ui
