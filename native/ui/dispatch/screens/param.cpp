// PARAM (a phrase's parameter changes, songcore/param_lock.h), the panel on one of its steps, and the
// panel's transport: play, stop, record, loop, undo, redo.

#include "ui/dispatch/dispatch_common.h"

#include "songcore/param_lock.h"
#include "ui/rack_view.h"
#include "ui/song_pointer.h"

namespace pt::ui {

using songcore::hex2;

namespace {

// Does the phrase play a note of instrument `id` anywhere?
bool phrase_plays(const Phrase& p, int id) {
    for (const songcore::PhraseStep& s : p.steps)
        if (songcore::step_has_note(s) && s.instrument == id) return true;
    return false;
}

}  // namespace

// ─── PARAM ───────────────────────────────────────────────────────────────────────────────────────

void InputDispatcher::open_param() {
    s_.selection.exit();
    s_.paramCursor   = {s_.phraseCursor.row, 1};
    s_.currentScreen = ScreenType::PARAM;
}

void InputDispatcher::leave_param() {
    s_.selection.exit();
    s_.phraseCursor.row = s_.paramCursor.row;
    s_.currentScreen    = ScreenType::PHRASE;
}

CursorContext InputDispatcher::param_context() const {
    const auto& locks = s_.project->phrases[static_cast<size_t>(s_.currentPhrase)]
                            .steps[static_cast<size_t>(s_.paramCursor.row)]
                            .locks;
    CursorContext c          = cc::read_only();
    c.capabilities.isEmpty   = locks.empty();
    c.capabilities.canDelete = !locks.empty();
    return c;
}

// A+B clears the slot under the cursor.
bool InputDispatcher::param_edit(const InputAction& action) {
    if (action.type != ActionType::DELETE) return false;
    const auto before = param_snapshot(s_.currentPhrase);
    host_.edit_project()
        .phrases[static_cast<size_t>(s_.currentPhrase)]
        .steps[static_cast<size_t>(s_.paramCursor.row)]
        .locks.clear();
    param_record(s_.currentPhrase, before, paramHistory_.new_group());
    return true;
}

int InputDispatcher::param_clip(ClipOp op, const SelectionBounds& b) {
    Project&  p  = host_.edit_project();
    const int id = s_.currentPhrase;
    switch (op) {
        case ClipOp::COPY:
            clip_.copy_param_slots(p, id, b.topLeftRow, b.bottomRightRow);
            return 0;
        case ClipOp::CUT:
            clip_.copy_param_slots(p, id, b.topLeftRow, b.bottomRightRow);
            return clip_.delete_param_slots(p, id, b.topLeftRow, b.bottomRightRow);
        case ClipOp::DELETE:
            return clip_.delete_param_slots(p, id, b.topLeftRow, b.bottomRightRow);
    }
    return 0;
}

GestureResult InputDispatcher::param_screen(Gesture g) {
    switch (g) {
        case Gesture::DPAD_UP:
        case Gesture::DPAD_DOWN:
        case Gesture::SELECT:    // help
        case Gesture::START:     // the phrase, as on PHRASE
        case Gesture::R_START:   // the song
            return GestureResult::PASS;

        case Gesture::DPAD_LEFT:
            if (s_.selection.active) return GestureResult::PASS;
            leave_param();
            return GestureResult::TAKEN;

        case Gesture::A:
            if (!s_.selection.active) open_step_panel();
            return GestureResult::TAKEN;

        case Gesture::B:
        case Gesture::A_B:
        case Gesture::L_A:
        case Gesture::L_B: {
            if (g == Gesture::B && !s_.selection.active) {
                leave_param();
                return GestureResult::TAKEN;
            }
            const auto before = param_snapshot(s_.currentPhrase);
            if (grid_clipboard(g, &InputDispatcher::param_clip, s_.currentPhrase) == GestureResult::PASS)
                return GestureResult::PASS;   // A+B on one slot: the generic delete, param_edit
            param_record(s_.currentPhrase, before, paramHistory_.new_group());
            return GestureResult::TAKEN;
        }

        case Gesture::SELECT_B:
        case Gesture::SELECT_A:
            s_.selection.exit();
            param_undo(/*redo=*/g == Gesture::SELECT_A, /*wholeGroup=*/true);
            return GestureResult::TAKEN;

        // Which phrase, as on PHRASE.
        case Gesture::B_LEFT:
        case Gesture::B_RIGHT:
        case Gesture::B_UP:
        case Gesture::B_DOWN:
            s_.selection.exit();
            return phrase_screen(g);

        // Off to another screen: from PHRASE, whose right-hand page this is.
        case Gesture::R_UP:
        case Gesture::R_DOWN:
        case Gesture::R_LEFT:
        case Gesture::R_RIGHT:
            leave_param();
            return GestureResult::PASS;

        // The step's note sound, as it plays there.
        case Gesture::A_START: {
            const Phrase& phrase = s_.project->phrases[static_cast<size_t>(s_.currentPhrase)];
            int           ins    = songcore::step_instrument(phrase, s_.paramCursor.row);
            if (ins < 0) ins = s_.currentInstrument;
            host_.preview_step_params(songcore::step_params(s_.project->instruments[static_cast<size_t>(ins)],
                                                            phrase, s_.paramCursor.row));
            host_.set_preview_track(audition_track());
            host_.preview_instrument(ins);
            return GestureResult::TAKEN;
        }
        case Gesture::STOP_PREVIEW:
            host_.stop_preview();
            host_.preview_step_params({});
            return GestureResult::TAKEN;

        default:
            return GestureResult::TAKEN;
    }
}

// ─── Undo ────────────────────────────────────────────────────────────────────────────────────────

std::vector<StepLocks> InputDispatcher::param_snapshot(int phrase) const {
    std::vector<StepLocks> out;
    for (const songcore::PhraseStep& s : s_.project->phrases[static_cast<size_t>(phrase)].steps)
        out.push_back(s.locks);
    return out;
}

void InputDispatcher::param_record(int phrase, const std::vector<StepLocks>& before, uint32_t group) {
    const Phrase& p = s_.project->phrases[static_cast<size_t>(phrase)];
    for (size_t i = 0; i < before.size() && i < p.steps.size(); ++i)
        paramHistory_.record(phrase, static_cast<int>(i), before[i], p.steps[i].locks, group);
}

void InputDispatcher::param_undo(bool redo, bool wholeGroup) {
    int       step = 0;
    Project&  p    = host_.edit_project();
    const int n    = redo ? paramHistory_.redo(p, wholeGroup, step) : paramHistory_.undo(p, wholeGroup, step);
    if (n == 0) {
        set_status(s_, redo ? "NOTHING TO REDO" : "NOTHING TO UNDO", false);
        return;
    }
    mark_dirty_and_arm_autosave();
    const std::string what = redo ? "REDONE: " : "UNDONE: ";
    set_status(s_, what + (n > 1 ? std::to_string(n) + " STEPS" : "STEP " + songcore::hex2(step).substr(1)), true);
}

// ─── The panel on a step ─────────────────────────────────────────────────────────────────────────

void InputDispatcher::open_step_panel() {
    const Phrase& phrase = s_.project->phrases[static_cast<size_t>(s_.currentPhrase)];
    int           ins    = songcore::step_instrument(phrase, s_.paramCursor.row);
    if (ins < 0) ins = s_.currentInstrument;
    if (songcore::va_engine_index(s_.project->instruments[static_cast<size_t>(ins)].instrumentType) < 0) {
        set_status(s_, "NO PANEL: NOT A SYNTH", false);
        return;
    }
    s_.rack                = {};
    s_.rack.step           = s_.paramCursor.row;
    s_.rack.stepPhrase     = s_.currentPhrase;
    s_.rack.visit          = paramHistory_.new_group();
    s_.rack.backInstrument = s_.currentInstrument;
    s_.currentInstrument   = ins;
    s_.currentScreen       = ScreenType::RACK;
}

void InputDispatcher::leave_step_panel() {
    s_.currentInstrument = s_.rack.backInstrument;
    s_.currentScreen     = ScreenType::PARAM;
    s_.rack.step         = -1;
    host_.preview_step_params({});
}

int InputDispatcher::rack_step_on_panel(int& phrase) const {
    if (s_.rack.step >= 0) {
        phrase = s_.rack.stepPhrase;
        return s_.rack.step;
    }
    if (!rack_taking() || s_.rack.track < 0) return -1;
    const songcore::PlaybackPosition at = host_.playheads(s_.rack.track);
    if (at.phraseId != s_.rack.phrase || at.phraseStep < 0) return -1;
    phrase = at.phraseId;
    return at.phraseStep;
}

// One control on one step: set it, or take the step's change of it away.
bool InputDispatcher::rack_change_step(int phrase, int step, const InputAction& action, bool remove) {
    const Instrument& ins = s_.project->instruments[static_cast<size_t>(s_.currentInstrument)];
    const int         va  = songcore::va_engine_index(ins.instrumentType);
    if (va < 0) return false;
    const synth::va::Engine& e      = synth::va::engine(va);
    const int                cursor = s_.rackCursor[va];
    const std::string        key    = rack_key(va, cursor);
    int                      param  = 0;
    songcore::ParamPart      part;
    if (!songcore::lock_parse(key, e, param, part)) return false;

    Project&        p      = host_.edit_project();
    Phrase&         target = p.phrases[static_cast<size_t>(phrase)];
    StepLocks&      locks  = target.steps[static_cast<size_t>(step)].locks;
    const StepLocks before = locks;
    if (remove) {
        if (locks.erase(key) == 0) return false;
    } else {
        Instrument view = rack_view(ins, target, step);
        if (!pt::ui::rack_edit(view, cursor, action)) return false;
        locks[key] = songcore::part_get(part, static_cast<uint8_t>(songcore::va_value(view, e, param)),
                                        e.params[param].top);
    }
    const bool take = s_.rack.step < 0;
    paramHistory_.record(phrase, step, before, locks, take ? s_.rack.take : s_.rack.visit);

    const songcore::StepParams now = songcore::step_params(ins, target, step);
    if (take) host_.hold_step_params(s_.rack.track, now, static_cast<uint16_t>(1u << param));
    else      host_.preview_step_params(now);   // an audition that is sounding hears it
    return true;
}

// ─── The take ────────────────────────────────────────────────────────────────────────────────────

bool InputDispatcher::rack_taking() const {
    return s_.rack.armed && s_.rack.step < 0 && s_.currentScreen == ScreenType::RACK && host_.is_playing();
}

void InputDispatcher::rack_end_take(const char* status) {
    s_.rack.armed = false;
    s_.rack.track = -1;
    if (status) set_status(s_, status, true);
}

void InputDispatcher::poll_param_record() {
    AppState::RackState& r = s_.rack;
    if (!r.armed) return;
    // Only the instrument on the panel is armed.
    if (s_.currentScreen != ScreenType::RACK || r.instrument != s_.currentInstrument || r.step >= 0) {
        rack_end_take(nullptr);
        return;
    }
    if (!host_.is_playing()) {
        if (r.track >= 0) rack_end_take("RECORD END");   // it was taking: the transport stopped
        return;
    }
    if (r.track < 0) {   // waiting for a track to play the armed instrument
        for (int t = 0; t < 8; ++t) {
            const songcore::PlaybackPosition at = host_.playheads(t);
            if (at.phraseId < 0 || at.phraseStep < 0) continue;
            if (songcore::step_instrument(s_.project->phrases[static_cast<size_t>(at.phraseId)], at.phraseStep) !=
                r.instrument)
                continue;
            r.track    = t;
            r.phrase   = at.phraseId;
            r.lastStep = at.phraseStep;
            set_status(s_, "RECORDING", true);
            return;
        }
        return;
    }
    const songcore::PlaybackPosition at = host_.playheads(r.track);
    if (at.phraseStep < 0) return;
    // The playhead came round: the loop's end.
    if (at.phraseStep < r.lastStep || at.phraseId != r.phrase) {
        if (!s_.settings.recordLoop) {
            rack_end_take("RECORD END");
            return;
        }
        r.phrase = at.phraseId;
    }
    r.lastStep = at.phraseStep;
}

void InputDispatcher::rack_press_button(int button) {
    AppState::RackState& r = s_.rack;
    switch (static_cast<RackButton>(button)) {
        case RackButton::PLAY:
            if (host_.is_playing()) return;
            r.track = -1;
            host_.play_phrase(s_.currentPhrase, songcore::track_of_phrase(*s_.project, s_.currentPhrase,
                                                                          s_.currentChain, pointer_track(s_)));
            return;
        case RackButton::STOP:
            host_.stop();
            if (r.armed) rack_end_take("RECORD END");
            return;
        case RackButton::REC: {
            if (r.armed) {
                rack_end_take("RECORD OFF");
                return;
            }
            r.armed      = true;
            r.instrument = s_.currentInstrument;
            r.take       = paramHistory_.new_group();
            r.track      = -1;
            const bool plays = phrase_plays(s_.project->phrases[static_cast<size_t>(s_.currentPhrase)], r.instrument);
            if (host_.is_playing()) set_status(s_, "ARMED", true);   // RECORDING once its note plays
            else if (plays)         set_status(s_, "ARMED: PRESS PLAY", true);
            else                    set_status(s_, "NOT IN PHRASE " + hex2(s_.currentPhrase), false);
            return;
        }
        case RackButton::LOOP:
            s_.settings.recordLoop = s_.settings.recordLoop ? 0 : 1;
            set_status(s_, s_.settings.recordLoop ? "REC GOES ON" : "REC ONE ROUND", true);
            return;
        case RackButton::UNDO:      param_undo(false, false); return;
        case RackButton::REDO:      param_undo(true, false); return;
        case RackButton::UNDO_TAKE: param_undo(false, true); return;
        case RackButton::REDO_TAKE: param_undo(true, true); return;
        case RackButton::COUNT:     return;
    }
}

}  // namespace pt::ui
