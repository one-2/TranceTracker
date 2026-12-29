// The rack: a synth engine's panel (ui/modules/rack.h), opened from INSTRUMENT's drawing, or from
// PARAM for one step (screens/param.cpp).

#include "ui/dispatch/dispatch_common.h"

#include "ui/rack_view.h"

namespace pt::ui {

void InputDispatcher::open_rack() {
    s_.rack          = {};
    s_.currentScreen = ScreenType::RACK;
}

GestureResult InputDispatcher::rack_screen(Gesture g) {
    const bool step     = s_.rack.step >= 0;                  // PARAM's step is on the panel
    const bool onButton = !step && s_.rack.button >= 0;       // the cursor is on the transport
    switch (g) {
        // The D-pad moves (cursor_move.h); A + D-pad is the generic edit of the control.
        case Gesture::DPAD_UP:
        case Gesture::DPAD_DOWN:
        case Gesture::DPAD_LEFT:
        case Gesture::DPAD_RIGHT:
        case Gesture::SELECT:    // help on the control
        case Gesture::R_START:   // the song, as from INSTRUMENT
            return GestureResult::PASS;

        case Gesture::A_UP:
        case Gesture::A_DOWN:
        case Gesture::A_LEFT:
        case Gesture::A_RIGHT:
            return onButton ? GestureResult::TAKEN : GestureResult::PASS;

        // A quick second press of a button is a press too.
        case Gesture::A:
        case Gesture::A_A:
            if (onButton) rack_press_button(s_.rack.button);
            return onButton ? GestureResult::TAKEN : GestureResult::PASS;

        // On a step, or while taking, A+B takes the step's change away. Else it resets the control.
        case Gesture::A_B: {
            if (onButton) return GestureResult::TAKEN;
            if (!step) {
                poll_param_record();
                if (!rack_taking()) return GestureResult::PASS;
            }
            int       phrase = 0;
            const int at     = rack_step_on_panel(phrase);
            if (at >= 0 && rack_change_step(phrase, at, InputAction::none(), /*remove=*/true)) mark_modified();
            return GestureResult::TAKEN;
        }

        // Back where the panel was opened from: not `leave_to`, which may reset the cursor.
        case Gesture::B:
            if (step) {
                leave_step_panel();
            } else {
                rack_end_take(nullptr);
                s_.currentScreen = ScreenType::INSTRUMENT;
            }
            return GestureResult::TAKEN;

        // START stops a song, else plays the instrument: it alone has no phrase to play here.
        case Gesture::START:
            if (host_.is_playing()) {
                host_.stop();
                poll_param_record();
                return GestureResult::TAKEN;
            }
            [[fallthrough]];
        case Gesture::A_START: {
            songcore::StepParams sp;
            if (step)
                sp = songcore::step_params(s_.project->instruments[static_cast<size_t>(s_.currentInstrument)],
                                           s_.project->phrases[static_cast<size_t>(s_.rack.stepPhrase)],
                                           s_.rack.step);
            host_.preview_step_params(sp);
            return instrument_audition(Gesture::A_START);
        }
        case Gesture::STOP_PREVIEW:
            host_.preview_step_params({});
            return instrument_audition(g);

        // Nothing moves off the panel by R + D-pad, and there is nothing to select, copy or mute.
        default:
            return GestureResult::TAKEN;
    }
}

CursorContext InputDispatcher::rack_context() const {
    const Instrument& ins = s_.project->instruments[static_cast<size_t>(s_.currentInstrument)];
    const int         va  = songcore::va_engine_index(ins.instrumentType);
    if (va < 0 || (s_.rack.step < 0 && s_.rack.button >= 0)) return cc::none();
    int       phrase = 0;
    const int at     = rack_step_on_panel(phrase);
    if (at < 0) return pt::ui::rack_context(ins, s_.rackCursor[va]);
    return pt::ui::rack_context(rack_view(ins, s_.project->phrases[static_cast<size_t>(phrase)], at),
                                s_.rackCursor[va]);
}

bool InputDispatcher::rack_edit(const InputAction& action) {
    if (s_.rack.step >= 0) return rack_change_step(s_.rack.stepPhrase, s_.rack.step, action, false);
    if (s_.rack.button >= 0) return false;

    // While taking, a moved control is written on the step that plays, and the instrument is left alone.
    poll_param_record();
    if (rack_taking()) {
        int       phrase = 0;
        const int at     = rack_step_on_panel(phrase);
        if (at < 0) {
            set_status(s_, "PHRASE HAS NONE OF IT", false);
            return false;
        }
        if (songcore::step_instrument(s_.project->phrases[static_cast<size_t>(phrase)], at) !=
            s_.currentInstrument) {
            set_status(s_, "STEP PLAYS ANOTHER", false);
            return false;
        }
        return rack_change_step(phrase, at, action, false);
    }

    Instrument& ins = host_.edit_project().instruments[static_cast<size_t>(s_.currentInstrument)];
    const int   va  = songcore::va_engine_index(ins.instrumentType);
    return va >= 0 && pt::ui::rack_edit(ins, s_.rackCursor[va], action);
}

}  // namespace pt::ui
