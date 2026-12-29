// TABLETOP (native/tabletop/, docs/TABLETOP.md): a popup over PROJECT with its own buttons. It writes
// only the steps and commands it shows, and the chains, phrases and instrument a new step needs.

#include "ui/dispatch/dispatch_common.h"

#include "songcore/drum_steps.h"
#include "tabletop/pattern_view.h"
#include "tabletop/rig.h"

namespace pt::ui {

namespace tt = pt::tabletop;

void InputDispatcher::open_tabletop() {
    tt::State& t = s_.tabletop;
    t.open       = true;
    t.rig        = tt::read_rig(host_.project());
    t.liveBefore = host_.live_mode();
}

// Stopped, SONG's LIVE mode goes back to what it was. Playing, it stays: the song must not move on.
void InputDispatcher::close_tabletop() {
    s_.tabletop.open = false;
    if (!host_.is_playing()) host_.set_live_mode(s_.tabletop.liveBefore);
}

// The track that R+B and R+A act on: the one the drum under the cursor plays on.
int InputDispatcher::tabletop_track() const {
    const tt::State& t = s_.tabletop;
    return tt::drum_track(t.rig.device[t.device], tt::PAD_VOICE[t.cursor().pad]);
}

// The device's instrument, taking a free slot and making it one where there is none. -1: none free.
int InputDispatcher::tabletop_instrument() {
    tt::Device& d = s_.tabletop.rig.device[s_.tabletop.device];
    if (d.instrument >= 0) return d.instrument;
    const int slot = tt::free_instrument(host_.project());
    if (slot < 0) {
        set_status(s_, "NO FREE INSTRUMENT", false);
        return -1;
    }
    const tt::KindDef& kind = tt::KINDS[s_.tabletop.device];
    host_.set_instrument_type(slot, kind.type, /*keepSettings=*/true);
    host_.edit_project().instruments[static_cast<size_t>(slot)].name = kind.name;
    host_.push_instrument(slot);
    d.instrument = slot;
    mark_modified();
    return slot;
}

void InputDispatcher::tabletop_hear() {
    const int id = tabletop_instrument();
    if (id < 0) return;
    const tt::DeviceView& v = s_.tabletop.cursor();
    const int track = tabletop_track();
    host_.set_preview_track(songcore::chain_at(host_.project(), track, v.pattern) >= 0 ? track : -1);
    host_.preview_note(id, songcore::Note{tt::PAD_VOICE[v.pad], 4}, /*durationFrames=*/0);
}

// The drum under the cursor on the step under it: on, or off. `remove` only takes it off.
void InputDispatcher::tabletop_toggle(bool remove) {
    tt::Device&           d     = s_.tabletop.rig.device[s_.tabletop.device];
    const tt::DeviceView& v     = s_.tabletop.cursor();
    const int             voice = tt::PAD_VOICE[v.pad];
    Project&              p     = host_.edit_project();

    // Off, from whichever of the machine's tracks has it.
    bool removed = false;
    for (int i = 0; d.instrument >= 0 && i < d.trackCount; ++i) {
        const songcore::PhraseStep* at = tt::find_step(p, d.tracks[i], v.pattern, v.step);
        const int mask = at ? songcore::drum_step_mask(*at, d.instrument) : 0;
        if (!(mask >> voice & 1)) continue;
        songcore::PhraseStep* step = tt::make_step(p, d.tracks[i], v.pattern, v.step);
        if (step && songcore::drum_step_set(*step, d.instrument, mask & ~(1 << voice))) removed = true;
    }
    if (removed) {
        mark_modified();
        return;
    }
    if (remove) return;

    const int track = tt::drum_track(d, voice);
    if (track < 0) {
        set_status(s_, "NO FREE TRACK", false);
        return;
    }
    const int id = d.instrument >= 0 ? d.instrument : tt::free_instrument(p);
    if (id < 0) {
        set_status(s_, "NO FREE INSTRUMENT", false);
        return;
    }
    // Asked of a copy, so a refusal writes nothing at all.
    const songcore::PhraseStep* at = tt::find_step(p, track, v.pattern, v.step);
    songcore::PhraseStep next = at ? *at : songcore::PhraseStep{};
    if (songcore::drum_step_taken(next, id)) {
        set_status(s_, "STEP HAS ANOTHER SOUND", false);
        return;
    }
    if (!songcore::drum_step_set(next, id, songcore::drum_step_mask(next, id) | 1 << voice)) {
        set_status(s_, "STEP FULL, NO FREE FX COLUMN", false);
        return;
    }
    songcore::PhraseStep* step = tt::make_step(p, track, v.pattern, v.step);
    if (!step) {
        set_status(s_, "NO FREE PHRASE", false);
        return;
    }
    // Before the step names the slot: from then on it is not free.
    tabletop_instrument();
    *step = next;
    mark_modified();
    // A new hit is heard, unless the song already plays.
    if (!host_.is_playing()) tabletop_hear();
}

// START: the pattern plays in LIVE mode, or everything stops.
void InputDispatcher::tabletop_start() {
    if (host_.is_playing()) {
        host_.stop();
        host_.set_live_mode(s_.tabletop.liveBefore);
        return;
    }
    host_.play_song_live(s_.tabletop.cursor().pattern, 0xFF);
}

GestureResult InputDispatcher::tabletop_layer(Gesture g) {
    tt::DeviceView& v = s_.tabletop.cursor();
    const auto move = [&](int by) {
        if (v.row == tt::Row::PADS) v.pad = step_wrapping(v.pad, by, tt::PADS);
        else                        v.step = step_wrapping(v.step, by, tt::BLOCK);
    };

    switch (g) {
        case Gesture::DPAD_LEFT:  move(-1); break;
        case Gesture::DPAD_RIGHT: move(+1); break;
        case Gesture::DPAD_UP:    v.row = tt::Row::PADS; break;
        case Gesture::DPAD_DOWN:  v.row = tt::Row::STEPS; break;

        case Gesture::A:
        case Gesture::A_A:
            if (v.row == tt::Row::PADS) tabletop_hear();
            else tabletop_toggle(/*remove=*/false);
            break;
        case Gesture::A_B:
            if (v.row == tt::Row::STEPS) tabletop_toggle(/*remove=*/true);
            break;
        case Gesture::A_START: tabletop_hear(); break;

        case Gesture::B:     close_tabletop(); break;
        case Gesture::START: tabletop_start(); break;
        case Gesture::SELECT: s_.helpFull = true; break;

        case Gesture::R_A: toggle_mute_solo(/*solo=*/true); break;
        case Gesture::R_B: toggle_mute_solo(/*solo=*/false); break;
        case Gesture::L_R: restore_full_playback(); break;

        default: break;   // nothing reaches the screen behind
    }
    return GestureResult::TAKEN;
}

}  // namespace pt::ui
