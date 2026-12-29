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
    t.stash      = tt::Stash{};
    // While the song plays, each panel shows the pattern its tracks are on.
    for (int i = 0; host_.playing_song() && i < tt::DEVICES; ++i) {
        if (t.rig.device[i].trackCount == 0) continue;
        const int row = host_.playheads(t.rig.device[i].tracks[0]).songRow;
        if (row >= 0 && row < tt::PATTERNS) t.view[i].pattern = row;
    }
    for (int i = 0; i < tt::DEVICES; ++i) tabletop_clamp_page(i);
}

// A page the pattern still has.
void InputDispatcher::tabletop_clamp_page(int device) {
    tt::DeviceView& v      = s_.tabletop.view[device];
    const int       length = tt::pattern_length(host_.project(), s_.tabletop.rig.device[device], v.pattern);
    v.page = std::clamp(v.page, 0, std::max(0, (length - 1) / tt::BLOCK));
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
    const int             at    = v.at();
    Project&              p     = host_.edit_project();

    // Off, from whichever of the machine's tracks has it.
    bool removed = false;
    for (int i = 0; d.instrument >= 0 && i < d.trackCount; ++i) {
        const songcore::PhraseStep* has = tt::find_step(p, d.tracks[i], v.pattern, at);
        const int mask = has ? songcore::drum_step_mask(*has, d.instrument) : 0;
        if (!(mask >> voice & 1)) continue;
        songcore::PhraseStep* step = tt::make_step(p, d.tracks[i], v.pattern, at);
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
    const int length = tt::pattern_length(p, d, v.pattern);
    if (at >= length) {
        set_status(s_, "STEP IS PAST THE END", false);
        return;
    }
    const int id = d.instrument >= 0 ? d.instrument : tt::free_instrument(p);
    if (id < 0) {
        set_status(s_, "NO FREE INSTRUMENT", false);
        return;
    }
    // Asked of a copy, so a refusal writes nothing at all.
    const songcore::PhraseStep* has = tt::find_step(p, track, v.pattern, at);
    songcore::PhraseStep next = has ? *has : songcore::PhraseStep{};
    if (songcore::drum_step_taken(next, id)) {
        set_status(s_, "STEP HAS ANOTHER SOUND", false);
        return;
    }
    if (!songcore::drum_step_set(next, id, songcore::drum_step_mask(next, id) | 1 << voice)) {
        set_status(s_, "STEP FULL, NO FREE FX COLUMN", false);
        return;
    }
    // A new chain, or one that ends before the step, gets the machine's length first.
    const bool lengthen = songcore::chain_at(p, track, v.pattern) < 0 ? length != tt::BLOCK
                                                                      : !tt::step_heard(p, track, v.pattern, at);
    if (lengthen) {
        if (!tabletop_length_fits(track, length)) return;
        tt::set_length(p, track, v.pattern, length, s_.tabletop.stash);
    }
    songcore::PhraseStep* step = tt::make_step(p, track, v.pattern, at);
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

// ─── Length ──────────────────────────────────────────────────────────────────────────────────────

namespace {

const char* length_words(tt::LengthError e) {
    switch (e) {
        case tt::LengthError::TOO_LONG:  return "PATTERN IS OVER 64 STEPS";
        case tt::LengthError::OWN_HOP:   return "PHRASE HAS ITS OWN HOP";
        case tt::LengthError::REPEATS:   return "CHAIN REPEATS THE PHRASE";
        case tt::LengthError::STEP_FULL: return "STEP FULL, NO FREE FX COLUMN";
        case tt::LengthError::NO_PHRASE: return "NO FREE PHRASE";
        case tt::LengthError::NONE:      break;
    }
    return "";
}

}  // namespace

bool InputDispatcher::tabletop_length_fits(int track, int length) {
    int needs = 0;
    tt::LengthError e = tt::check_length(host_.project(), track, s_.tabletop.cursor().pattern, length,
                                         s_.tabletop.stash, needs);
    if (e == tt::LengthError::NONE && needs > tt::free_phrases(host_.project())) e = tt::LengthError::NO_PHRASE;
    if (e != tt::LengthError::NONE) set_status(s_, length_words(e), false);
    return e == tt::LengthError::NONE;
}

// The machine's pattern made `length` long: every track that has a chain in it, or its first track.
void InputDispatcher::tabletop_set_length(int length) {
    const tt::Device& d       = s_.tabletop.rig.device[s_.tabletop.device];
    const int         pattern = s_.tabletop.cursor().pattern;
    Project&          p       = host_.edit_project();
    length = std::clamp(length, 1, tt::ALL_STEPS);
    if (d.trackCount == 0) {
        set_status(s_, "NO FREE TRACK", false);
        return;
    }
    int tracks[tt::MAX_DEVICE_TRACKS] = {}, count = 0;
    for (int i = 0; i < d.trackCount; ++i)
        if (songcore::chain_at(p, d.tracks[i], pattern) >= 0) tracks[count++] = d.tracks[i];
    if (count == 0 && length == tt::BLOCK) return;   // an empty pattern is 16 already
    if (count == 0) tracks[count++] = d.tracks[0];

    // All of them, or none.
    int needed = 0;
    for (int i = 0; i < count; ++i) {
        if (!tabletop_length_fits(tracks[i], length)) return;
        int needs = 0;
        tt::check_length(p, tracks[i], pattern, length, s_.tabletop.stash, needs);
        needed += needs;
    }
    if (needed > tt::free_phrases(p)) {
        set_status(s_, "NO FREE PHRASE", false);
        return;
    }
    for (int i = 0; i < count; ++i) tt::set_length(p, tracks[i], pattern, length, s_.tabletop.stash);
    mark_modified();
    tabletop_clamp_page(s_.tabletop.device);
}

// ─── Patterns and the transport ──────────────────────────────────────────────────────────────────

// Puts `pattern` on the panel. While the song plays, the device's tracks queue it: it starts when
// their pattern ends, or at the next bar when it is already queued.
void InputDispatcher::tabletop_pattern(int pattern) {
    tt::DeviceView&   v = s_.tabletop.cursor();
    const tt::Device& d = s_.tabletop.rig.device[s_.tabletop.device];
    v.pattern = std::clamp(pattern, 0, tt::PATTERNS - 1);
    tabletop_clamp_page(s_.tabletop.device);
    if (!host_.playing_song() || d.trackCount == 0) return;
    host_.set_live_mode(true);
    const songcore::LiveSlot q    = host_.live_queue(d.tracks[0]);
    const bool               now  = q.armed() && !q.stop && q.targetRow == v.pattern;
    for (int i = 0; i < d.trackCount; ++i) host_.queue_live(d.tracks[i], v.pattern, now);
}

// L+START: every track goes to the pattern on the panel; stopped, it starts there.
void InputDispatcher::tabletop_queue_row() {
    const int pattern = s_.tabletop.cursor().pattern;
    for (tt::DeviceView& v : s_.tabletop.view) v.pattern = pattern;
    for (int i = 0; i < tt::DEVICES; ++i) tabletop_clamp_page(i);
    if (!host_.playing_song()) {
        if (host_.is_playing()) host_.stop();   // a chain or a phrase on its own
        host_.play_song_live(pattern, 0xFF);
        return;
    }
    host_.set_live_mode(true);
    host_.queue_live_row(pattern, live_row_armed(pattern));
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
    tt::DeviceView&   v = s_.tabletop.cursor();
    const tt::Device& d = s_.tabletop.rig.device[s_.tabletop.device];
    const auto length = [&] { return tt::pattern_length(host_.project(), d, v.pattern); };
    const auto move = [&](int by) {
        switch (v.row) {
            case tt::Row::PATTERN: v.slot = step_wrapping(v.slot, by, tt::SLOTS); break;
            case tt::Row::PADS:    v.pad = step_wrapping(v.pad, by, tt::PADS); break;
            case tt::Row::STEPS:   v.step = step_wrapping(v.step, by, tt::BLOCK); break;
        }
    };
    const bool onLength = v.row == tt::Row::PATTERN && v.slot == tt::SLOT_LENGTH;

    switch (g) {
        case Gesture::DPAD_LEFT:  move(-1); break;
        case Gesture::DPAD_RIGHT: move(+1); break;
        case Gesture::DPAD_UP:
            v.row = v.row == tt::Row::STEPS ? tt::Row::PADS : tt::Row::PATTERN;
            break;
        case Gesture::DPAD_DOWN:
            v.row = v.row == tt::Row::PATTERN ? tt::Row::PADS : tt::Row::STEPS;
            break;

        case Gesture::A:
        case Gesture::A_A:
            if (v.row == tt::Row::PATTERN) {
                if (v.slot != tt::SLOT_LENGTH) tabletop_pattern(v.slot);
            } else if (v.row == tt::Row::PADS) {
                tabletop_hear();
            } else {
                tabletop_toggle(/*remove=*/false);
            }
            break;
        case Gesture::A_LEFT:  if (onLength) tabletop_set_length(length() - 1); break;
        case Gesture::A_RIGHT: if (onLength) tabletop_set_length(length() + 1); break;
        case Gesture::A_DOWN:  if (onLength) tabletop_set_length(length() - tt::BLOCK); break;
        case Gesture::A_UP:    if (onLength) tabletop_set_length(length() + tt::BLOCK); break;
        case Gesture::A_B:
            if (v.row == tt::Row::STEPS) tabletop_toggle(/*remove=*/true);
            else if (onLength) tabletop_set_length(tt::BLOCK);
            break;
        case Gesture::A_START:
            if (v.row != tt::Row::PATTERN) tabletop_hear();
            break;

        case Gesture::B_UP:   tabletop_pattern(v.pattern + 1); break;
        case Gesture::B_DOWN: tabletop_pattern(v.pattern - 1); break;
        case Gesture::B_LEFT:
            --v.page;
            tabletop_clamp_page(s_.tabletop.device);
            break;
        case Gesture::B_RIGHT:
            ++v.page;
            tabletop_clamp_page(s_.tabletop.device);
            break;

        case Gesture::B:       close_tabletop(); break;
        case Gesture::START:   tabletop_start(); break;
        case Gesture::L_START: tabletop_queue_row(); break;
        case Gesture::SELECT:  s_.helpFull = true; break;

        case Gesture::R_A: toggle_mute_solo(/*solo=*/true); break;
        case Gesture::R_B: toggle_mute_solo(/*solo=*/false); break;
        case Gesture::L_R: restore_full_playback(); break;

        default: break;   // nothing reaches the screen behind
    }
    return GestureResult::TAKEN;
}

}  // namespace pt::ui
