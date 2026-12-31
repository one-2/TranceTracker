// ARP (ui/modules/arp_editor.h): R+A on PHRASE opens it over the phrase on screen.

#include "ui/dispatch/dispatch_common.h"

#include "songcore/traversal.h"
#include "ui/song_pointer.h"

namespace pt::ui {

namespace {

songcore::ArpModel arp_model(const AppState& s) { return static_cast<songcore::ArpModel>(s.settings.arpModel); }

/** Any cell of any step written: a command alone is work too. */
bool phrase_has_content(const Phrase& p) {
    const songcore::PhraseStep blank;
    for (const songcore::PhraseStep& s : p.steps) {
        if (s.note != blank.note || s.volume != blank.volume || s.instrument != blank.instrument) return true;
        if (!s.locks.empty()) return true;
        for (size_t i = 0; i < s.fx.size(); ++i)
            if (s.fx[i] != blank.fx[i]) return true;
    }
    return false;
}

}  // namespace

GestureResult InputDispatcher::arp_layer(Gesture g) {
    ArpEditorState&        e     = s_.arp;
    songcore::ArpSettings& arp   = s_.settings.arp;
    const songcore::ArpModel model = arp_model(s_);

    const auto move = [&](int delta) {
        const int n = static_cast<int>(ArpRow::COUNT);
        int row = static_cast<int>(e.row);
        do { row = step_wrapping(row, delta, n); } while (!arp_row_visible(static_cast<ArpRow>(row), model));
        e.row = static_cast<ArpRow>(row);
    };
    const auto edit = [&](int direction, bool big) {
        const songcore::ArpResult r = songcore::arp_generate(model, arp);
        arp_edit(arp, model, e.row, e.column, direction, big, r.used, r.usedBefore);
        arp_refresh_preview();
    };
    const auto shift_start = [&](int by) {
        arp.start += by;
        arp_refresh_preview();
    };
    const auto phrase = [&](int to) {
        s_.currentPhrase    = to;
        s_.lastEditedPhrase = to;
        arp_stop_preview();
    };
    // R+←/→: the phrase beside this one, with the pattern carried on into it.
    const auto part = [&](int direction) {
        const int to = s_.currentPhrase + direction;
        if (to < 0 || to >= songcore::POOL_PHRASES) return;
        const songcore::ArpResult r = songcore::arp_generate(model, arp);
        arp.start += direction > 0 ? r.used : -r.usedBefore;
        phrase(to);
    };

    switch (g) {
        case Gesture::DPAD_UP:   move(-1); break;
        case Gesture::DPAD_DOWN: move(+1); break;
        case Gesture::DPAD_LEFT:
        case Gesture::DPAD_RIGHT:
            if (arp_row_has_columns(e.row))
                e.column = step_wrapping(e.column, g == Gesture::DPAD_LEFT ? -1 : 1, ARP_NOTE_COLUMNS);
            break;

        case Gesture::A_UP:    edit(+1, true); break;
        case Gesture::A_DOWN:  edit(-1, true); break;
        case Gesture::A_LEFT:  edit(-1, false); break;
        case Gesture::A_RIGHT: edit(+1, false); break;
        case Gesture::A_B:
            arp_reset(arp, model, e.row, e.column);
            arp_refresh_preview();
            break;

        case Gesture::A:
        case Gesture::A_A:
            if (e.row == ArpRow::NOTES1 || e.row == ArpRow::NOTES2) {
                const int i = arp_note_index(e.row, e.column);
                if (arp.notes[static_cast<size_t>(i)] < 0) arp_insert_note(arp, i);
                arp_refresh_preview();
            } else if (e.row == ArpRow::SEED) {
                // A new draw, never the one on screen.
                arp.seed = (arp.seed + 1 + songcore::Rng().next_int(255)) & 0xFF;
                arp_refresh_preview();
            } else if (e.row == ArpRow::WRITE) {
                arp_write(/*confirmed=*/false);
            }
            break;

        case Gesture::B:
            arp_stop_preview();
            e.isOpen = false;
            break;
        case Gesture::B_LEFT:  phrase(step_wrapping(s_.currentPhrase, -1, songcore::POOL_PHRASES)); break;
        case Gesture::B_RIGHT: phrase(step_wrapping(s_.currentPhrase, +1, songcore::POOL_PHRASES)); break;
        case Gesture::B_UP:    phrase(page_clamping(s_.currentPhrase, +1, songcore::POOL_PHRASES)); break;
        case Gesture::B_DOWN:  phrase(page_clamping(s_.currentPhrase, -1, songcore::POOL_PHRASES)); break;

        case Gesture::L_LEFT:  shift_start(-1); break;
        case Gesture::L_RIGHT: shift_start(+1); break;
        case Gesture::R_LEFT:  part(-1); break;
        case Gesture::R_RIGHT: part(+1); break;

        case Gesture::L_A:
            if (!arp_take_phrase_notes()) set_status(s_, "NO NOTES IN PHRASE", false);
            arp_refresh_preview();
            break;

        // Hear the arpeggio, over a playing song too (the preview stops it); the next START stops it.
        case Gesture::START:
            if (host_.is_playing() && e.previewing) arp_stop_preview();
            else arp_start_preview();
            break;

        case Gesture::SELECT: return GestureResult::PASS;   // HELP
        default: break;
    }
    arp.start = std::clamp(arp.start, -999, 999);
    return GestureResult::TAKEN;
}

void InputDispatcher::open_arp() {
    s_.selection.exit();
    s_.arp        = {};
    s_.arp.isOpen = true;
    // A chord entered before is kept, so the next phrase carries on with it.
    if (!songcore::arp_has_notes(s_.settings.arp) && !arp_take_phrase_notes())
        s_.settings.arp.instrument = s_.currentInstrument;
}

bool InputDispatcher::arp_take_phrase_notes() {
    songcore::ArpSettings next = s_.settings.arp;
    next.notes.fill(-1);
    next.velocities.fill(0x7F);
    int count = 0;
    for (const songcore::PhraseStep& step : host_.project().phrases[static_cast<size_t>(s_.currentPhrase)].steps) {
        const int midi = songcore::note_to_midi(step.note);
        if (midi < 12 || count == songcore::ARP_NOTES ||
            std::find(next.notes.begin(), next.notes.end(), midi) != next.notes.end())
            continue;
        if (count == 0) next.instrument = step.instrument;
        next.notes[static_cast<size_t>(count)]      = midi;
        next.velocities[static_cast<size_t>(count)] = std::clamp(step.volume, 0, 127);
        ++count;
    }
    if (count == 0) return false;
    next.start      = 0;
    s_.settings.arp = next;
    return true;
}

void InputDispatcher::arp_write(bool confirmed) {
    const songcore::ArpResult r = songcore::arp_generate(arp_model(s_), s_.settings.arp);
    if (r.error) {
        set_status(s_, r.error, false);
        return;
    }
    Phrase& p = host_.edit_project().phrases[static_cast<size_t>(s_.currentPhrase)];
    if (!confirmed && phrase_has_content(p)) {
        s_.confirm.open(ConfirmDialogState::Kind::ARP_OVERWRITE);
        return;
    }
    p.steps.assign(r.steps.begin(), r.steps.end());
    mark_modified();
    set_status(s_, "WRITTEN TO PHRASE " + songcore::hex2(s_.currentPhrase), true);
}

void InputDispatcher::arp_start_preview() {
    const songcore::ArpResult r = songcore::arp_generate(arp_model(s_), s_.settings.arp);
    if (r.error) {
        set_status(s_, r.error, false);
        return;
    }
    Phrase p(s_.currentPhrase);
    p.steps.assign(r.steps.begin(), r.steps.end());
    host_.play_stand_in(p, s_.currentPhrase,
                        songcore::track_of_phrase(*s_.project, s_.currentPhrase, s_.currentChain,
                                                  pointer_track(s_)));
    s_.arp.previewing = true;
}

// An edit under a running preview is heard: the new steps go in, or it stops.
void InputDispatcher::arp_refresh_preview() {
    if (!s_.arp.previewing || !host_.is_playing()) return;
    const songcore::ArpResult r = songcore::arp_generate(arp_model(s_), s_.settings.arp);
    if (r.error) {
        arp_stop_preview();
        return;
    }
    Phrase p(s_.currentPhrase);
    p.steps.assign(r.steps.begin(), r.steps.end());
    host_.set_stand_in(p);
}

void InputDispatcher::arp_stop_preview() {
    if (s_.arp.previewing && host_.is_playing()) host_.stop();
    s_.arp.previewing = false;
}

}  // namespace pt::ui
