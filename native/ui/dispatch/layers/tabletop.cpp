// TABLETOP (native/tabletop/, docs/TABLETOP.md): a popup over PROJECT with its own buttons. It writes
// only the steps and commands it shows, and the chains, phrases and instrument a new step needs.

#include "ui/dispatch/dispatch_common.h"

#include "songcore/drum_steps.h"
#include "tabletop/pattern_view.h"
#include "tabletop/rig.h"
#include "tabletop/synth.h"

namespace pt::ui {

namespace tt = pt::tabletop;

void InputDispatcher::open_tabletop() {
    tt::State& t = s_.tabletop;
    t.open       = true;
    t.screen     = tt::Screen::TABLE;
    t.rig        = tt::song_rig(host_.project());
    t.held       = -1;
    t.liveBefore = host_.live_mode();
    t.stash      = tt::Stash{};
    // A view stays where it was while the same kind of device stands there.
    for (int i = 0; i < t.rig.count; ++i)
        if (t.view[i].kind != static_cast<int>(t.rig.device[i].kind))
            t.view[i] = tt::fresh_view(t.rig.device[i].kind, t.view[0].pattern);
    t.cell   = std::clamp(t.cell, 0, tt::table_count(t.rig) - 1);
    t.device = std::clamp(t.cell, 0, std::max(t.rig.count - 1, 0));
    // While the song plays, each panel shows the pattern its tracks are on.
    for (int i = 0; host_.playing_song() && i < t.rig.count; ++i) {
        if (t.rig.device[i].trackCount == 0) continue;
        const int row = host_.playheads(t.rig.device[i].tracks[0]).songRow;
        if (row >= 0 && row < tt::PATTERNS) t.view[i].pattern = row;
    }
    for (int i = 0; i < t.rig.count; ++i) tabletop_clamp_page(i);
}

// A page the pattern still has.
void InputDispatcher::tabletop_clamp_page(int device) {
    if (device >= s_.tabletop.rig.count) return;
    tt::DeviceView& v      = s_.tabletop.view[device];
    const int       length = tt::pattern_length(host_.project(), s_.tabletop.rig.device[device], v.pattern);
    v.page = std::clamp(v.page, 0, std::max(0, (length - 1) / tt::BLOCK));
}

// Stopped, SONG's LIVE mode goes back to what it was. Playing, it stays: the song must not move on.
void InputDispatcher::close_tabletop() {
    s_.tabletop.open = false;
    if (!host_.is_playing()) host_.set_live_mode(s_.tabletop.liveBefore);
}

// The track that R+B and R+A act on: the desk's strip, or the device's. On BOOM's panel it is the one
// the drum under the cursor plays on. -1: none.
int InputDispatcher::tabletop_track() const {
    const tt::State& t = s_.tabletop;
    if (t.desk()) return t.strip_track();
    if (t.screen == tt::Screen::TABLE) {
        if (tt::table_item(t.rig, t.cell) != tt::Item::DEVICE) return -1;
        return t.rig.device[t.cell].trackCount > 0 ? t.rig.device[t.cell].tracks[0] : -1;
    }
    if (!t.panel()) return -1;
    const tt::Device& d = t.rig.device[t.device];
    if (d.kind == tt::DeviceKind::DRUM) return tt::drum_track(d, tt::PAD_VOICE[t.cursor().pad]);
    return d.trackCount > 0 ? d.tracks[0] : -1;
}

// The table, with its cursor on the device that was open.
void InputDispatcher::tabletop_to_table() {
    tt::State& t = s_.tabletop;
    t.screen     = tt::Screen::TABLE;
    if (t.device < t.rig.count) t.cell = t.device;
}

void InputDispatcher::tabletop_open_desk() {
    s_.tabletop.deskFrom = s_.tabletop.screen;
    s_.tabletop.screen   = tt::Screen::DESK;
}

void InputDispatcher::tabletop_device(int by) {
    s_.tabletop.device = step_wrapping(s_.tabletop.device, by, s_.tabletop.rig.count);
    s_.tabletop.cell   = s_.tabletop.device;
    tabletop_clamp_page(s_.tabletop.device);
}

// The table into the song.
void InputDispatcher::tabletop_save_layout() {
    const songcore::TableLayout layout = tt::to_layout(s_.tabletop.rig);
    if (host_.project().tabletop == layout) return;
    host_.edit_project().tabletop = layout;
    mark_modified();
}

// Puts the shelf's device on the table.
void InputDispatcher::tabletop_place(tt::DeviceKind kind) {
    tt::State& t = s_.tabletop;
    switch (tt::place_device(host_.project(), t.rig, kind)) {
        case tt::PlaceError::TABLE_FULL: set_status(s_, "THE TABLE IS FULL", false); return;
        case tt::PlaceError::NO_TRACKS: {
            const int need = tt::kind_def(kind).tracks;
            set_status(s_, need == 1 ? std::string("NO FREE TRACK")
                                     : "NEEDS " + std::to_string(need) + " FREE TRACKS", false);
            return;
        }
        case tt::PlaceError::NONE: break;
    }
    const int at = t.rig.count - 1;
    int       pattern = t.cursor().pattern;
    const tt::Device& d = t.rig.device[at];
    if (host_.playing_song()) {
        const int row = host_.playheads(d.tracks[0]).songRow;
        if (row >= 0 && row < tt::PATTERNS) pattern = row;
    }
    t.view[at] = tt::fresh_view(kind, pattern);
    t.device   = at;
    tabletop_clamp_page(at);
    tabletop_to_table();
    tabletop_save_layout();
}

// Takes the device under the table's cursor off it. Its steps stay in the song.
void InputDispatcher::tabletop_remove() {
    tt::State& t = s_.tabletop;
    if (tt::table_item(t.rig, t.cell) != tt::Item::DEVICE) return;
    for (int i = t.cell; i + 1 < t.rig.count; ++i) t.view[i] = t.view[i + 1];
    t.view[t.rig.count - 1] = tt::DeviceView{};
    t.view[t.rig.count - 1].pattern = t.cursor().pattern;
    tt::remove_device(t.rig, t.cell);
    t.device = std::clamp(t.cell, 0, std::max(t.rig.count - 1, 0));
    tabletop_save_layout();
    set_status(s_, "OFF THE TABLE. STEPS STAY", true);
}

// The device's instrument, taking a free slot and making it one where there is none. -1: none free.
int InputDispatcher::tabletop_instrument() {
    tt::Device& d = s_.tabletop.rig.device[s_.tabletop.device];
    if (d.instrument >= 0) return d.instrument;
    const int slot = tt::free_instrument(host_.project(), s_.tabletop.rig);
    if (slot < 0) {
        set_status(s_, "NO FREE INSTRUMENT", false);
        return -1;
    }
    const tt::KindDef& kind = tt::kind_def(d.kind);
    host_.set_instrument_type(slot, kind.type, /*keepSettings=*/true);
    host_.edit_project().instruments[static_cast<size_t>(slot)].name = kind.name;
    host_.push_instrument(slot);
    d.instrument = slot;
    if (host_.project().tabletop.present) tabletop_save_layout();
    mark_modified();
    return slot;
}

void InputDispatcher::tabletop_hear() {
    const int id = tabletop_instrument();
    if (id < 0) return;
    const tt::DeviceView& v     = s_.tabletop.cursor();
    const int             track = tabletop_track();
    songcore::Note        note{tt::PAD_VOICE[v.pad], 4};
    if (s_.tabletop.rig.device[s_.tabletop.device].kind != tt::DeviceKind::DRUM) {
        // The step's note, else the one a new step would take.
        const songcore::PhraseStep* own = tabletop_own_note();
        note = own ? own->note : songcore::note_from_midi(v.note);
    }
    const bool cell = track >= 0 && songcore::chain_at(host_.project(), track, v.pattern) >= 0;
    host_.set_preview_track(cell ? track : -1);
    host_.preview_note(id, note, /*durationFrames=*/0);
}

// ─── A step to write ─────────────────────────────────────────────────────────────────────────────

// Can the step under the cursor be written on `track`? A new chain, or one that ends before the step,
// gets the device's length first.
bool InputDispatcher::tabletop_step_fits(int track, int length) {
    const Project&        p = host_.project();
    const tt::DeviceView& v = s_.tabletop.cursor();
    const bool lengthen = songcore::chain_at(p, track, v.pattern) < 0 ? length != tt::BLOCK
                                                                      : !tt::step_heard(p, track, v.pattern, v.at());
    return !lengthen || tabletop_length_fits(track, length);
}

songcore::PhraseStep* InputDispatcher::tabletop_step(int track, int length) {
    Project&              p = host_.edit_project();
    const tt::DeviceView& v = s_.tabletop.cursor();
    if (!tabletop_step_fits(track, length)) return nullptr;
    const bool lengthen = songcore::chain_at(p, track, v.pattern) < 0 ? length != tt::BLOCK
                                                                      : !tt::step_heard(p, track, v.pattern, v.at());
    if (lengthen) tt::set_length(p, track, v.pattern, length, s_.tabletop.stash);
    songcore::PhraseStep* step = tt::make_step(p, track, v.pattern, v.at());
    if (!step) set_status(s_, "NO FREE PHRASE", false);
    return step;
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
    const int id = d.instrument >= 0 ? d.instrument : tt::free_instrument(p, s_.tabletop.rig);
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
    songcore::PhraseStep* step = tabletop_step(track, length);
    if (!step) return;
    // Before the step names the slot: from then on it is not free.
    tabletop_instrument();
    *step = next;
    mark_modified();
    // A new hit is heard, unless the song already plays.
    if (!host_.is_playing()) tabletop_hear();
}

// ─── The synths ──────────────────────────────────────────────────────────────────────────────────

songcore::PhraseStep* InputDispatcher::tabletop_own_note() {
    const tt::Device&     d = s_.tabletop.rig.device[s_.tabletop.device];
    const tt::DeviceView& v = s_.tabletop.cursor();
    if (d.instrument < 0 || d.trackCount == 0) return nullptr;
    const songcore::PhraseStep* has = tt::find_step(host_.project(), d.tracks[0], v.pattern, v.at());
    if (!has || !songcore::step_has_note(*has) || has->instrument != d.instrument) return nullptr;
    return tt::make_step(host_.edit_project(), d.tracks[0], v.pattern, v.at());   // it is there
}

// A: the step's note off, else a note on it.
void InputDispatcher::tabletop_note() {
    tt::Device&     d = s_.tabletop.rig.device[s_.tabletop.device];
    tt::DeviceView& v = s_.tabletop.cursor();
    if (songcore::PhraseStep* own = tabletop_own_note()) {
        v.note            = songcore::note_to_midi(own->note);   // A again brings it back
        own->note         = songcore::Note::EMPTY();
        own->instrument   = 0;
        own->volume       = songcore::PhraseStep{}.volume;
        tt::set_slide(*own, false);
        mark_modified();
        return;
    }
    if (d.trackCount == 0) {
        set_status(s_, "NO FREE TRACK", false);
        return;
    }
    const Project& p      = host_.project();
    const int      track  = d.tracks[0];
    const int      length = tt::pattern_length(p, d, v.pattern);
    if (v.at() >= length) {
        set_status(s_, "STEP IS PAST THE END", false);
        return;
    }
    if (const songcore::PhraseStep* has = tt::find_step(p, track, v.pattern, v.at()))
        if (songcore::step_has_note(*has)) {
            set_status(s_, "STEP HAS ANOTHER SOUND", false);
            return;
        }
    if (d.instrument < 0 && tt::free_instrument(p, s_.tabletop.rig) < 0) {
        set_status(s_, "NO FREE INSTRUMENT", false);
        return;
    }
    songcore::PhraseStep* step = tabletop_step(track, length);
    if (!step) return;
    const int id     = tabletop_instrument();   // before the step names the slot
    step->note       = songcore::note_from_midi(v.note);
    step->instrument = id;
    songcore::new_note_volume(host_.project().instruments[static_cast<size_t>(id)], *step);
    mark_modified();
    if (!host_.is_playing()) tabletop_hear();
}

// A+B: a note or an OFF is taken away; an empty step gets an OFF, which ends the note before it.
void InputDispatcher::tabletop_erase() {
    tt::Device&     d = s_.tabletop.rig.device[s_.tabletop.device];
    tt::DeviceView& v = s_.tabletop.cursor();
    if (tabletop_own_note()) {
        tabletop_note();
        return;
    }
    if (d.trackCount == 0) return;
    const Project& p      = host_.project();
    const int      track  = d.tracks[0];
    const int      length = tt::pattern_length(p, d, v.pattern);
    const songcore::PhraseStep* has = tt::find_step(p, track, v.pattern, v.at());
    if (has && songcore::step_has_note(*has)) {
        set_status(s_, "STEP HAS ANOTHER SOUND", false);
        return;
    }
    if (v.at() >= length) return;
    const bool off = has && songcore::note_is_off(has->note);
    if (songcore::PhraseStep* step = tabletop_step(track, length)) {
        step->note = off ? songcore::Note::EMPTY() : songcore::Note::OFF();
        mark_modified();
    }
}

void InputDispatcher::tabletop_pitch(int semitones) {
    songcore::PhraseStep* step = tabletop_own_note();
    if (!step) return;
    const int was = songcore::note_to_midi(step->note);
    const int now = std::clamp(was + semitones, tt::LOW_NOTE, tt::HIGH_NOTE);
    if (now == was) return;
    step->note                  = songcore::note_from_midi(now);
    s_.tabletop.cursor().note   = now;
    mark_modified();
    if (!host_.is_playing()) tabletop_hear();
}

void InputDispatcher::tabletop_accent() {
    songcore::PhraseStep* step = tabletop_own_note();
    if (!step) {
        set_status(s_, "NO NOTE ON THIS STEP", false);
        return;
    }
    step->volume = step->volume >= tt::ACCENT_FROM ? tt::ACCENT_OFF : tt::ACCENT_ON;
    mark_modified();
}

void InputDispatcher::tabletop_slide() {
    songcore::PhraseStep* step = tabletop_own_note();
    if (!step) {
        set_status(s_, "NO NOTE ON THIS STEP", false);
        return;
    }
    if (tt::set_slide(*step, !tt::has_slide(*step))) mark_modified();
    else set_status(s_, "STEP FULL, NO FREE FX COLUMN", false);
}

// The knob under the cursor: `by` up or down, or back to its default. The first turn makes the
// instrument.
void InputDispatcher::tabletop_knob(int by, bool reset) {
    const tt::Device&          d    = s_.tabletop.rig.device[s_.tabletop.device];
    const int                  knob = s_.tabletop.cursor().knob;
    const songcore::Instrument fresh;
    const songcore::Instrument& ins =
        d.instrument >= 0 ? host_.project().instruments[static_cast<size_t>(d.instrument)] : fresh;
    const tt::Knob k = tt::knob_at(ins, d.kind, knob);
    if (k.field >= tt::Field::CC_A && tt::knob_cc(ins, k.field) < 0) {
        set_status(s_, "SET THE CC ON INSTRUMENT", false);
        return;
    }
    if (!reset && (k.field == tt::Field::CUT || k.field == tt::Field::RES) && ins.filterType == "off") {
        set_status(s_, "TURN FILT UP FIRST", false);
        return;
    }
    int now = reset ? k.def : std::clamp(k.value + by, std::min(k.def, 0), k.top);
    if (!reset && k.field == tt::Field::VA)
        now = synth::va::snap(k.value, std::clamp(k.value + by, 0, 255), static_cast<uint8_t>(k.top));
    if (now == k.value) return;
    const int id = tabletop_instrument();
    if (id < 0) return;
    tt::set_knob(host_.edit_project().instruments[static_cast<size_t>(id)], d.kind, knob, now);
    host_.push_instrument(id);
    mark_modified();
}

// ─── The desk ────────────────────────────────────────────────────────────────────────────────────

// REV, DEL and PAN are the instrument's own values; the faders are the track's and the song's volume.
void InputDispatcher::tabletop_desk_turn(int by, bool reset) {
    const tt::State& t   = s_.tabletop;
    const tt::DeskRow row = t.desk_row();
    if (row == tt::DeskRow::MUTE) return;
    Project& p = host_.edit_project();

    int* value = nullptr;
    int  def   = 0xFF;
    int  instrument = -1;
    if (row == tt::DeskRow::FADER) {
        value = t.strip == tt::STRIP_MIX ? &p.masterVolume : &p.tracks[static_cast<size_t>(t.strip_track())].volume;
    } else {
        instrument = tt::strip_instrument(p, t.rig, t.strip_track());
        if (instrument < 0) {
            set_status(s_, "NO SOUND HERE", false);
            return;
        }
        songcore::Instrument& ins = p.instruments[static_cast<size_t>(instrument)];
        value = row == tt::DeskRow::REV ? &ins.reverbSend : row == tt::DeskRow::DEL ? &ins.delaySend : &ins.pan;
        def   = row == tt::DeskRow::PAN ? songcore::Instrument{}.pan : 0;
    }
    const int now = reset ? def : std::clamp(*value + by, 0, 255);
    if (now == *value) return;
    *value = now;
    if (instrument >= 0) host_.push_instrument(instrument);
    else host_.push_globals();
    mark_modified();
}

void InputDispatcher::tabletop_desk_gesture(Gesture g) {
    tt::State& t = s_.tabletop;
    const int  row = static_cast<int>(t.desk_row());
    switch (g) {
        case Gesture::DPAD_LEFT:  t.strip = step_wrapping(t.strip, -1, tt::STRIPS + 1); break;
        case Gesture::DPAD_RIGHT: t.strip = step_wrapping(t.strip, +1, tt::STRIPS + 1); break;
        case Gesture::DPAD_UP:
            if (t.strip != tt::STRIP_MIX) t.deskRow = static_cast<tt::DeskRow>(std::max(row - 1, 0));
            break;
        case Gesture::DPAD_DOWN:
            if (t.strip != tt::STRIP_MIX)
                t.deskRow = static_cast<tt::DeskRow>(std::min(row + 1, static_cast<int>(tt::DeskRow::FADER)));
            break;

        case Gesture::A:
        case Gesture::A_A:
            if (t.desk_row() == tt::DeskRow::MUTE) {
                toggle_mute_solo(/*solo=*/false);
                on_r_combo_commit();   // not part of an R chord: nothing to take back
            }
            break;
        case Gesture::A_LEFT:  tabletop_desk_turn(-1, false); break;
        case Gesture::A_RIGHT: tabletop_desk_turn(+1, false); break;
        case Gesture::A_DOWN:  tabletop_desk_turn(-16, false); break;
        case Gesture::A_UP:    tabletop_desk_turn(+16, false); break;
        case Gesture::A_B:     tabletop_desk_turn(0, true); break;

        case Gesture::B:
        case Gesture::R_UP:
            t.screen = t.deskFrom;
            break;
        default: tabletop_common(g); break;
    }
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

void InputDispatcher::tabletop_all_show(int pattern) {
    for (tt::DeviceView& v : s_.tabletop.view) v.pattern = pattern;
    for (int i = 0; i < s_.tabletop.rig.count; ++i) tabletop_clamp_page(i);
}

// Puts `pattern` on the panel. While the song plays, the device's tracks queue it: it starts when
// their pattern ends, or at the next bar when it is already queued.
void InputDispatcher::tabletop_pattern(int pattern) {
    tt::DeviceView&   v = s_.tabletop.cursor();
    const tt::Device& d = s_.tabletop.rig.device[s_.tabletop.device];
    v.pattern = std::clamp(pattern, 0, tt::PATTERNS - 1);
    tabletop_clamp_page(s_.tabletop.device);
    // Stopped, the pattern is every panel's: START plays one SONG row.
    if (!host_.playing_song()) {
        tabletop_all_show(v.pattern);
        return;
    }
    if (d.trackCount == 0) return;
    host_.set_live_mode(true);
    const songcore::LiveSlot q    = host_.live_queue(d.tracks[0]);
    const bool               now  = q.armed() && !q.stop && q.targetRow == v.pattern;
    for (int i = 0; i < d.trackCount; ++i) host_.queue_live(d.tracks[i], v.pattern, now);
}

// L+START: every track goes to the pattern on the panel; stopped, it starts there.
void InputDispatcher::tabletop_queue_row() {
    const int pattern = s_.tabletop.cursor().pattern;
    tabletop_all_show(pattern);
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
    const int pattern = s_.tabletop.cursor().pattern;
    tabletop_all_show(pattern);
    host_.play_song_live(pattern, 0xFF);
}

// ─── The screens' buttons ────────────────────────────────────────────────────────────────────────

// What every screen but the shelf does with the transport and the mutes.
bool InputDispatcher::tabletop_common(Gesture g) {
    switch (g) {
        case Gesture::START:   tabletop_start(); return true;
        case Gesture::L_START: tabletop_queue_row(); return true;
        case Gesture::SELECT:  s_.helpFull = true; return true;
        case Gesture::R_A:     toggle_mute_solo(/*solo=*/true); return true;
        case Gesture::R_B:     toggle_mute_solo(/*solo=*/false); return true;
        case Gesture::L_R:     restore_full_playback(); return true;
        default:               return false;
    }
}

void InputDispatcher::tabletop_table_gesture(Gesture g) {
    tt::State& t     = s_.tabletop;
    const int  count = tt::table_count(t.rig);
    const auto onto  = [&](int cell) {
        t.cell = cell;
        if (cell < t.rig.count) t.device = cell;
    };
    switch (g) {
        case Gesture::DPAD_LEFT:  onto(step_wrapping(t.cell, -1, count)); break;
        case Gesture::DPAD_RIGHT: onto(step_wrapping(t.cell, +1, count)); break;
        case Gesture::DPAD_UP:
            if (t.cell >= tt::TABLE_COLUMNS) onto(t.cell - tt::TABLE_COLUMNS);
            break;
        case Gesture::DPAD_DOWN:
            if (t.cell + tt::TABLE_COLUMNS < count) onto(t.cell + tt::TABLE_COLUMNS);
            break;
        case Gesture::A:
        case Gesture::A_A:
            switch (tt::table_item(t.rig, t.cell)) {
                case tt::Item::DEVICE:
                    t.device = t.cell;
                    t.screen = tt::Screen::DEVICE;
                    tabletop_clamp_page(t.device);
                    break;
                case tt::Item::MIXER: tabletop_open_desk(); break;
                case tt::Item::ADD:   t.screen = tt::Screen::SHELF; break;
            }
            break;
        case Gesture::A_B:    tabletop_remove(); break;
        case Gesture::R_RIGHT:
            t.screen = tt::Screen::CABLES;
            t.held   = -1;
            break;
        case Gesture::R_DOWN: tabletop_open_desk(); break;
        case Gesture::B:      close_tabletop(); break;
        default:              tabletop_common(g); break;
    }
}

void InputDispatcher::tabletop_shelf_gesture(Gesture g) {
    tt::State&     t = s_.tabletop;
    tt::DeviceKind list[tt::KIND_COUNT];
    const int      n = tt::shelf_list(t.tab, s_.caps.midi, list);
    switch (g) {
        case Gesture::DPAD_UP:   t.item = step_wrapping(t.item, -1, n); break;
        case Gesture::DPAD_DOWN: t.item = step_wrapping(t.item, +1, n); break;
        case Gesture::DPAD_LEFT:
        case Gesture::DPAD_RIGHT:
            t.tab  = step_wrapping(t.tab, g == Gesture::DPAD_LEFT ? -1 : 1, tt::SHELF_KINDS);
            t.item = 0;
            break;
        case Gesture::A:
        case Gesture::A_A:    tabletop_place(list[std::min(t.item, n - 1)]); break;
        case Gesture::B:      t.screen = tt::Screen::TABLE; break;
        case Gesture::START:  tabletop_start(); break;
        case Gesture::SELECT: s_.helpFull = true; break;
        default:              break;
    }
}

// The cables from the tracks into the mixer. A takes one up and plugs it in elsewhere.
void InputDispatcher::tabletop_cable_gesture(Gesture g) {
    tt::State& t = s_.tabletop;
    switch (g) {
        case Gesture::DPAD_UP:   t.jack = step_wrapping(t.jack, -1, tt::INPUTS); break;
        case Gesture::DPAD_DOWN: t.jack = step_wrapping(t.jack, +1, tt::INPUTS); break;
        case Gesture::A:
        case Gesture::A_A:
            if (t.held < 0) {
                t.held = t.jack;
            } else {
                tt::move_cable(t.rig, t.held, t.jack);
                t.held = -1;
                tabletop_save_layout();
            }
            break;
        // The cable here, or the one in the hand, back to its own input.
        case Gesture::A_B: {
            const int at = t.held >= 0 ? t.held : t.jack;
            tt::move_cable(t.rig, at, t.rig.input[at]);
            t.held = -1;
            tabletop_save_layout();
            break;
        }
        case Gesture::B:
            if (t.held >= 0) t.held = -1;
            else tabletop_to_table();
            break;
        case Gesture::R_LEFT:
            t.held = -1;
            tabletop_to_table();
            break;
        case Gesture::R_DOWN:
            t.held = -1;
            tabletop_open_desk();
            break;
        case Gesture::START:  tabletop_start(); break;
        case Gesture::SELECT: s_.helpFull = true; break;
        default:              break;
    }
}

GestureResult InputDispatcher::tabletop_layer(Gesture g) {
    switch (s_.tabletop.screen) {
        case tt::Screen::TABLE: tabletop_table_gesture(g); break;
        case tt::Screen::SHELF: tabletop_shelf_gesture(g); break;
        case tt::Screen::DESK:  tabletop_desk_gesture(g); break;
        case tt::Screen::CABLES: tabletop_cable_gesture(g); break;
        case tt::Screen::DEVICE:
            if (s_.tabletop.panel()) tabletop_panel_gesture(g);
            else s_.tabletop.screen = tt::Screen::TABLE;
            break;
    }
    return GestureResult::TAKEN;   // nothing reaches the screen behind
}

void InputDispatcher::tabletop_panel_gesture(Gesture g) {
    tt::DeviceView&   v    = s_.tabletop.cursor();
    const tt::Device& d    = s_.tabletop.rig.device[s_.tabletop.device];
    const bool        drum = d.kind == tt::DeviceKind::DRUM;
    const int         knobs = drum ? 0 : tt::knob_count(d.kind);
    const int  perRow = tt::knobs_per_row(knobs);
    const auto length = [&] { return tt::pattern_length(host_.project(), d, v.pattern); };
    const auto move   = [&](int by) {
        switch (v.row) {
            case tt::Row::PATTERN: v.slot = step_wrapping(v.slot, by, tt::SLOTS); break;
            case tt::Row::PADS:    v.pad = step_wrapping(v.pad, by, tt::PADS); break;
            case tt::Row::KNOBS:   v.knob = step_wrapping(v.knob, by, knobs); break;
            case tt::Row::STEPS:
            case tt::Row::ACCENT:
            case tt::Row::SLIDE:   v.step = step_wrapping(v.step, by, tt::BLOCK); break;
        }
    };
    const bool onLength = v.row == tt::Row::PATTERN && v.slot == tt::SLOT_LENGTH;
    const bool onKnob   = v.row == tt::Row::KNOBS;
    // A with a direction: the value under the cursor.
    const auto turn = [&](int small, int big) {
        if (onLength) tabletop_set_length(length() + (big ? big * tt::BLOCK : small));
        else if (onKnob) tabletop_knob(big ? big * 16 : small, /*reset=*/false);
        else if (!drum && v.row == tt::Row::STEPS) tabletop_pitch(big ? big * 12 : small);
    };

    switch (g) {
        case Gesture::DPAD_LEFT:  move(-1); break;
        case Gesture::DPAD_RIGHT: move(+1); break;
        case Gesture::DPAD_UP:
            if (onKnob && v.knob >= perRow) v.knob -= perRow;
            else v.row = tt::row_beside(d.kind, v.row, -1);
            break;
        case Gesture::DPAD_DOWN:
            if (onKnob && v.knob < perRow && knobs > perRow) v.knob = std::min(v.knob + perRow, knobs - 1);
            else v.row = tt::row_beside(d.kind, v.row, +1);
            break;

        case Gesture::A:
        case Gesture::A_A:
            switch (v.row) {
                case tt::Row::PATTERN:
                    if (v.slot != tt::SLOT_LENGTH) tabletop_pattern(v.slot);
                    break;
                case tt::Row::PADS:   tabletop_hear(); break;
                case tt::Row::KNOBS:  break;
                case tt::Row::STEPS:
                    if (drum) tabletop_toggle(/*remove=*/false);
                    else tabletop_note();
                    break;
                case tt::Row::ACCENT: tabletop_accent(); break;
                case tt::Row::SLIDE:  tabletop_slide(); break;
            }
            break;
        case Gesture::A_LEFT:  turn(-1, 0); break;
        case Gesture::A_RIGHT: turn(+1, 0); break;
        case Gesture::A_DOWN:  turn(0, -1); break;
        case Gesture::A_UP:    turn(0, +1); break;
        case Gesture::A_B:
            if (v.row == tt::Row::STEPS) {
                if (drum) tabletop_toggle(/*remove=*/true);
                else tabletop_erase();
            } else if (onKnob) {
                tabletop_knob(0, /*reset=*/true);
            } else if (onLength) {
                tabletop_set_length(tt::BLOCK);
            }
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
        case Gesture::R_LEFT:  tabletop_device(-1); break;
        case Gesture::R_RIGHT: tabletop_device(+1); break;
        case Gesture::R_DOWN:  tabletop_open_desk(); break;

        case Gesture::R_UP:
        case Gesture::B:       tabletop_to_table(); break;

        default:               tabletop_common(g); break;
    }
}

}  // namespace pt::ui
