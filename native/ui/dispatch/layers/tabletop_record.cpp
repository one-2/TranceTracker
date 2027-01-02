// TABLETOP's recording. REC arms the device on screen. Stopped, a pad or a key writes the step under
// the cursor and the cursor moves on; playing, it writes the step nearest to it. A take to SONG writes
// the chain each of the device's tracks played, a row a pass. A take stops at the end of one loop,
// unless REC is set to go on, and undo puts back what it replaced.

#include "ui/dispatch/tabletop_controller.h"

#include "songcore/drum_steps.h"
#include "tabletop/crate.h"
#include "tabletop/pattern_edit.h"
#include "tabletop/record.h"
#include "tabletop/step_edit.h"
#include "tabletop/synth.h"

namespace pt::ui {

namespace tt = pt::tabletop;

int TabletopController::tabletop_record_device() const {
    const tt::State& t = s_.tabletop;
    if (!t.open) return -1;
    if (t.panel()) return t.device;
    if (t.screen == tt::Screen::SEQ && t.rig.seq[t.seq].placed) return t.rig.seq[t.seq].part[t.seqView[t.seq].part];
    return -1;
}

void TabletopController::tabletop_record_end() {
    tt::Recorder& r = s_.tabletop.rec;
    if (r.open && !r.wrote && !r.turned && !r.takes.empty()) r.takes.pop_back();   // chains made to record on only
    r.end();
}

void TabletopController::tabletop_record_add(const tt::Snapshot& was, bool note) {
    tt::Recorder& r = s_.tabletop.rec;
    tt::Take      changes;
    tt::changes_since(host_.project(), was, changes);
    if (changes.empty()) return;
    tt::Take& take = tabletop_record_take();
    take.insert(take.end(), changes.begin(), changes.end());
    r.wrote = r.wrote || note;
    mark_modified();
}

tt::Take& TabletopController::tabletop_record_take() {
    tt::Recorder& r = s_.tabletop.rec;
    if (!r.open) {
        if (static_cast<int>(r.takes.size()) >= tt::MAX_TAKES) r.takes.erase(r.takes.begin());
        r.takes.emplace_back();
        r.open = true;
    }
    return r.takes.back();
}

void TabletopController::tabletop_record_cells() {
    const int device = tabletop_record_device();
    if (device < 0) return;
    tt::State&        t       = s_.tabletop;
    const tt::Device& d       = t.rig.device[device];
    const int         pattern = t.view[device].pattern;
    const int         length  = tt::pattern_length(host_.project(), d, pattern);
    const tt::Snapshot was    = tt::snapshot(host_.project());
    for (int i = 0; i < d.trackCount; ++i) {
        if (songcore::chain_at(host_.project(), d.tracks[i], pattern) >= 0) continue;
        int needs = 0;
        if (tt::check_length(host_.project(), d.tracks[i], pattern, length, t.stash, needs) == tt::LengthError::NONE &&
            needs <= tt::free_phrases(host_.project()))
            tt::set_length(host_.edit_project(), d.tracks[i], pattern, length, t.stash);
    }
    tabletop_record_add(was, /*note=*/false);
}

void TabletopController::tabletop_record_launch() {
    const int device = tabletop_record_device();
    if (device < 0 || !host_.playing_song()) return;
    tabletop_record_cells();
    const tt::Device& d       = s_.tabletop.rig.device[device];
    const int         pattern = s_.tabletop.view[device].pattern;
    for (int i = 0; i < d.trackCount; ++i) {
        const int track = d.tracks[i];
        const int row   = host_.playheads(track).songRow;
        if (row == pattern || row >= tt::PATTERNS) continue;   // there already, or SONG's own rows
        const songcore::LiveSlot q = host_.live_queue(track);
        if (q.armed() && !q.stop && q.targetRow == pattern) continue;
        host_.set_live_mode(true);
        host_.queue_live(track, pattern, false);
    }
}

void TabletopController::tabletop_record_switch() {
    tt::State&    t = s_.tabletop;
    tt::Recorder& r = t.rec;
    tabletop_record_tick();   // what the buttons changed since the last frame comes first
    if (r.armed) {
        tabletop_record_end();
        r.armed = false;
        set_status(s_, "REC OFF", true);
        return;
    }
    const int device = tabletop_record_device();
    if (device < 0) return;
    if (t.rig.device[device].trackCount == 0) {
        set_status(s_, "NO FREE TRACK", false);
        return;
    }
    tabletop_record_end();
    // A synth gets its instrument now, so that a keyboard is heard from its first key.
    if (!r.song && !tt::is_drum(t.rig.device[device].kind) && tabletop_instrument() < 0) return;
    r.armed   = true;
    r.device  = device;
    r.playing = host_.playing_song();
    r.lane_forget();
    tabletop_lane_mark();   // the step already playing is not passed
    if (r.playing && !r.song) tabletop_record_launch();
    set_status(s_, r.loop ? "REC ON, UNTIL STOPPED" : "REC ON, ONE LOOP", true);
}

void TabletopController::tabletop_undo() {
    tt::Recorder& r = s_.tabletop.rec;
    tabletop_record_end();
    r.armed = false;
    if (r.takes.empty()) {
        set_status(s_, "NO TAKE TO UNDO", false);
        return;
    }
    tt::undo_take(host_.edit_project(), r.takes.back());
    r.takes.pop_back();
    mark_modified();
    for (int i = 0; i < s_.tabletop.rig.count; ++i) tabletop_clamp_page(i);
    set_status(s_, "TAKE UNDONE", true);
}

// ─── Wipe and duplicate ──────────────────────────────────────────────────────────────────────────

bool TabletopController::tabletop_on_steps() {
    tt::State& t = s_.tabletop;
    if (t.screen == tt::Screen::SEQ && t.rig.seq[t.seq].placed) {
        tabletop_seq_sync();
        const tt::SeqRow row = t.seqView[t.seq].row;
        if (t.rig.seq[t.seq].part[t.seqView[t.seq].part] < 0) return false;
        // ORBIT's rings are its steps.
        if (t.seq == static_cast<int>(tt::SeqKind::ORBIT)) return row != tt::SeqRow::PATTERN;
        return row == tt::SeqRow::STEPS || row == tt::SeqRow::CHORD;
    }
    if (t.screen != tt::Screen::DEVICE || !t.panel()) return false;
    const tt::Row row = t.cursor().row;
    return row == tt::Row::STEPS || row == tt::Row::ACCENT || row == tt::Row::SLIDE || row == tt::Row::CHORD;
}

void TabletopController::tabletop_wipe() {
    tt::State& t = s_.tabletop;
    const int  pattern = t.cursor().pattern;
    tabletop_record_end();
    const tt::Snapshot was = tt::snapshot(host_.project());
    tt::wipe_pattern(host_.edit_project(), t.rig.device[t.device], pattern, t.stash);
    tabletop_record_add(was, /*note=*/true);   // one take, for L+B
    const bool wiped = t.rec.open;
    tabletop_record_end();
    set_status(s_, wiped ? "PATTERN " + std::to_string(pattern + 1) + " WIPED" : std::string("ALREADY EMPTY"),
               wiped);
}

void TabletopController::tabletop_duplicate() {
    tt::State&        t    = s_.tabletop;
    const tt::Device& d    = t.rig.device[t.device];
    const int         from = t.cursor().pattern;
    if (tt::pattern_empty(host_.project(), d, from)) {
        set_status(s_, "PATTERN IS EMPTY", false);
        return;
    }
    const int to = tt::next_empty_pattern(host_.project(), d, from);
    if (to < 0) {
        set_status(s_, "NO EMPTY PATTERN", false);
        return;
    }
    tabletop_record_end();
    const tt::Snapshot was = tt::snapshot(host_.project());
    if (!tt::copy_pattern(host_.edit_project(), d, from, to)) {
        set_status(s_, "NO FREE PHRASE", false);
        return;
    }
    tabletop_record_add(was, /*note=*/true);
    // The knob lanes went along; L+B takes their steps back too.
    for (int i = 0; i < d.trackCount; ++i) {
        const songcore::KnobLane* lane = songcore::find_lane(host_.project(), d.tracks[i], to);
        if (!lane) continue;
        for (const auto& [step, knobs] : lane->steps) {
            tt::Change c;
            c.kind       = tt::Change::LANE;
            c.at         = d.tracks[i];
            c.from       = to;
            c.row        = step;
            c.knobsAfter = knobs;
            tabletop_record_take().push_back(c);
            t.rec.wrote = true;
            mark_modified();
        }
    }
    tabletop_record_end();
    // What the sequencers hold beside the steps goes along.
    std::copy(std::begin(t.ring[from]), std::end(t.ring[from]), std::begin(t.ring[to]));
    std::copy(std::begin(t.knobNote[from]), std::end(t.knobNote[from]), std::begin(t.knobNote[to]));
    tabletop_pattern(to);
    set_status(s_, "PATTERN " + std::to_string(from + 1) + " COPIED TO " + std::to_string(to + 1), true);
}

void TabletopController::tabletop_rec_gesture(Gesture g) {
    tt::Recorder& r = s_.tabletop.rec;
    switch (g) {
        case Gesture::A:
        case Gesture::A_A: tabletop_record_switch(); break;
        case Gesture::A_LEFT:
        case Gesture::A_RIGHT:
            tabletop_record_end();
            r.armed = false;
            r.song  = !r.song;
            set_status(s_, r.song ? "REC TO SONG ROWS" : "REC NOTES", true);
            break;
        case Gesture::A_UP:
        case Gesture::A_DOWN:
            r.loop = !r.loop;
            set_status(s_, r.loop ? "REC GOES ON UNTIL STOPPED" : "REC STOPS AFTER ONE LOOP", true);
            break;
        case Gesture::A_B: tabletop_undo(); break;
        default: break;
    }
}

// ─── Where the song is ───────────────────────────────────────────────────────────────────────────

// The pattern that `track` plays and its step at `frame` (-1: now). With `round`, the step nearest to
// the frame, and `round` says that it is the first step of the next loop. False: it plays no pattern.
bool TabletopController::tabletop_record_position(int track, int64_t frame, int& pattern, int& step, bool* round) {
    if (track < 0 || !host_.playing_song()) return false;
    const songcore::PlaybackPosition at = host_.playheads(track);
    if (at.songRow < 0 || at.songRow >= tt::PATTERNS || at.phraseStep < 0) return false;
    const Project& p     = host_.project();
    const int      chain = songcore::chain_at(p, track, at.songRow);
    if (chain < 0) return false;
    int block = 0;
    while (block < tt::BLOCKS && tt::block_row(p.chains[static_cast<size_t>(chain)], block) != at.chainRow) ++block;
    if (block == tt::BLOCKS) return false;
    pattern = at.songRow;
    step    = block * tt::BLOCK + at.phraseStep;
    if (!round) return true;
    *round = false;
    int64_t clock = 0, row = -1, next = -1;
    host_.row_frames(track, clock, row, next);
    if (frame < 0) frame = clock;
    const int length = tt::cell_length(p, track, pattern);
    if (next >= 0 && row >= 0 && next - frame < frame - row && ++step >= length) {
        step   = 0;
        *round = true;
    }
    return true;
}

// ─── A note ──────────────────────────────────────────────────────────────────────────────────────

// One note of the device on the panel into step `at` of `pattern`. `key` is BOOM's voice, CRATE's pad,
// or a MIDI note. `velocity` is -1 for a button. False: refused, and the status line says why.
bool TabletopController::tabletop_record_note(int key, int velocity, int track, int pattern, int at) {
    tt::State&        t     = s_.tabletop;
    const tt::Device& d     = t.rig.device[t.device];
    const bool        drum  = d.kind == tt::DeviceKind::DRUM;
    const bool        crate = d.kind == tt::DeviceKind::CRATE;
    const Project&    p     = host_.project();
    // A drum machine's hit goes to the track that has it, else to one with room for it.
    if (drum || crate) {
        const int slot = crate ? d.pads[key] : d.instrument >= 0 ? d.instrument : tt::free_instrument(p, t.rig);
        if (slot < 0 && (drum || tt::free_instrument(p, t.rig) < 0)) {
            set_status(s_, "NO FREE INSTRUMENT", false);
            return false;
        }
        int on = -1;
        for (int i = 0; slot >= 0 && i < d.trackCount && on < 0; ++i) {
            const songcore::PhraseStep* s = tt::find_step(p, d.tracks[i], pattern, at);
            const bool hit = s && (drum ? (songcore::drum_step_mask(*s, slot) >> key & 1) != 0
                                        : tt::step_plays(*s, slot));
            if (hit) on = d.tracks[i];
        }
        const int length = tt::pattern_length(p, d, pattern);
        const bool accent = drum && tabletop_drum_accent(t.device, pattern, at);
        songcore::PhraseStep* step = on >= 0 ? tt::make_step(host_.edit_project(), on, pattern, at)
                                             : tabletop_hit_step(t.device, slot, key, pattern, at, length);
        if (!step) return false;
        // Before the step names the slot: from then on it is not free.
        const int id = crate ? tabletop_pad_instrument(key) : tabletop_instrument();
        if (id < 0) return false;
        if (drum) {
            if (on < 0) songcore::drum_step_set(*step, id, songcore::drum_step_mask(*step, id) | 1 << key);
            if (accent) songcore::drum_step_set_accent(*step, id, true);
        } else {
            tt::add_pad(*step, songcore::note_from_midi(tt::CRATE_NOTE), id,
                        velocity >= 0x70 && s_.settings.midiVelocity ? tt::CRATE_ACCENT : tt::CRATE_PLAIN,
                        d.trackCount == 1);
        }
        return true;
    }

    const songcore::PhraseStep* has = tt::find_step(p, track, pattern, at);
    const bool note = has && songcore::step_has_note(*has);

    // Asked first, so a refusal writes nothing at all.
    if (note && has->instrument != d.instrument) {
        set_status(s_, "STEP HAS ANOTHER SOUND", false);
        return false;
    }
    if (d.instrument < 0 && tt::free_instrument(p, t.rig) < 0) {
        set_status(s_, "NO FREE INSTRUMENT", false);
        return false;
    }

    // A cell with no chain gets the device's length first.
    const int length = tt::pattern_length(p, d, pattern);
    if (songcore::chain_at(p, track, pattern) < 0 && length != tt::BLOCK) {
        int needs = 0;
        if (tt::check_length(p, track, pattern, length, t.stash, needs) == tt::LengthError::NONE)
            tt::set_length(host_.edit_project(), track, pattern, length, t.stash);
    }
    songcore::PhraseStep* step = tt::make_step(host_.edit_project(), track, pattern, at);
    if (!step) {
        set_status(s_, "NO FREE PHRASE", false);
        return false;
    }
    // Before the step names the slot: from then on it is not free.
    const int id = tabletop_instrument();
    if (id < 0) return false;
    step->note       = songcore::note_from_midi(key);
    step->instrument = id;
    if (!note) songcore::new_note_volume(host_.project().instruments[static_cast<size_t>(id)], *step);
    if (velocity >= 0 && s_.settings.midiVelocity) step->volume = std::min(velocity, 0x7F);
    return true;
}

void TabletopController::tabletop_record_advance() {
    tt::State&        t    = s_.tabletop;
    tt::Recorder&     r    = t.rec;
    tt::DeviceView&   v    = t.cursor();
    const tt::Device& d    = t.rig.device[t.device];
    const int length = std::max(tt::pattern_length(host_.project(), d, v.pattern), 1);
    int       next   = v.at() + 1;
    r.moveOn = false;
    if (next >= length) {
        next = 0;
        const bool loop = r.loop;
        tabletop_record_end();   // one pass is one take, to undo one at a time
        if (!loop) {
            r.armed = false;
            set_status(s_, "TAKE DONE", true);
        }
    }
    v.page = next / tt::BLOCK;
    v.step = next % tt::BLOCK;
}

void TabletopController::tabletop_record_hit(int key, int velocity, int64_t frame, bool advance) {
    tt::State&    t = s_.tabletop;
    tt::Recorder& r = t.rec;
    tabletop_record_tick();
    const int device = tabletop_record_device();
    if (!r.armed || r.song || device < 0 || device != t.device) return;
    const tt::Device& d     = t.rig.device[device];
    const int         track = d.kind == tt::DeviceKind::DRUM    ? tt::drum_track(d, key)
                              : d.kind == tt::DeviceKind::CRATE ? tt::crate_track(d, key)
                              : d.trackCount > 0                ? d.tracks[0]
                                                                : -1;
    if (track < 0) {
        set_status(s_, "NO FREE TRACK", false);
        return;
    }
    if (host_.playing_song()) {
        int  pattern = 0, at = 0;
        bool round   = false;
        if (!tabletop_record_position(track, frame, pattern, at, &round)) {
            set_status(s_, "THIS TRACK IS NOT PLAYING YET", false);
            return;
        }
        const bool         first = !r.wrote;
        const tt::Snapshot was   = tt::snapshot(host_.project());
        if (!tabletop_record_note(key, velocity, track, pattern, at)) return;
        // A key of the screen (no velocity) is never let go: its note is one step.
        if (velocity < 0 && tabletop_rests())
            tt::rest_after(host_.edit_project(), track, pattern, at, tt::pattern_length(host_.project(), d, pattern));
        tabletop_record_add(was, /*note=*/true);
        if (first) r.forward = round;
        if (!tt::is_drum(d.kind)) {
            r.noteTrack   = track;
            r.noteKey     = key;
            r.noteAt      = at;
            r.notePattern = pattern;
        }
        return;
    }
    const tt::DeviceView& v = t.cursor();
    if (v.at() >= tt::pattern_length(host_.project(), d, v.pattern)) {
        set_status(s_, "STEP IS PAST THE END", false);
        return;
    }
    const tt::Snapshot was = tt::snapshot(host_.project());
    if (!tabletop_record_note(key, velocity, track, v.pattern, v.at())) return;
    if (tabletop_rests())
        tt::rest_after(host_.edit_project(), track, v.pattern, v.at(), tt::pattern_length(host_.project(), d, v.pattern));
    tabletop_record_add(was, /*note=*/true);
    if (advance) tabletop_record_advance();
    else r.moveOn = true;
}

// ─── The MIDI keyboard ───────────────────────────────────────────────────────────────────────────

// What a live key plays while a device is on screen. A drum machine's pads are played by the table.
void TabletopController::tabletop_play_keys(int& instrument, int& track, int& voices) const {
    const int device = tabletop_record_device();
    if (device < 0) return;
    const tt::Device& d = s_.tabletop.rig.device[device];
    instrument = tt::is_drum(d.kind) ? -1 : d.instrument;
    track      = d.trackCount > 0 ? d.tracks[0] : track;
    voices     = 1;
}

void TabletopController::tabletop_midi_key(const songcore::MidiInMessage& msg, int64_t frame) {
    if (!msg.is_note_on() && !msg.is_note_off()) return;
    tt::State&    t = s_.tabletop;
    tt::Recorder& r = t.rec;
    tabletop_record_tick();
    const int device = tabletop_record_device();
    if (device < 0) return;
    const tt::Device& d     = t.rig.device[device];
    const bool        drum  = d.kind == tt::DeviceKind::DRUM;
    const bool        crate = d.kind == tt::DeviceKind::CRATE;

    if (msg.is_note_off()) {
        r.held = std::max(r.held - 1, 0);
        // Step record: the cursor moves when every key is up, so keys held together share a step.
        if (r.held == 0 && r.moveOn && !host_.playing_song()) tabletop_record_advance();
        // Live: a synth's note ends where the key was let go, on a later step that is empty.
        int pattern = 0, at = 0;
        if (r.armed && r.noteKey == msg.data1 && !tt::is_drum(d.kind) && d.trackCount > 0 &&
            r.noteTrack == d.tracks[0]) {
            bool round = false;
            const bool placed = tabletop_record_position(r.noteTrack, frame, pattern, at, &round) && pattern == r.notePattern;
            if (placed && at != r.noteAt) {
                const songcore::PhraseStep* has = tt::find_step(host_.project(), r.noteTrack, pattern, at);
                if (has && has->note == songcore::Note::EMPTY()) {
                    const tt::Snapshot was = tt::snapshot(host_.project());
                    if (songcore::PhraseStep* step = tt::make_step(host_.edit_project(), r.noteTrack, pattern, at))
                        step->note = songcore::Note::OFF();
                    tabletop_record_add(was, /*note=*/true);
                }
            } else if (placed && tabletop_rests()) {
                // Let go on the step it was written on: it ends with that step.
                const tt::Snapshot was = tt::snapshot(host_.project());
                tt::rest_after(host_.edit_project(), r.noteTrack, pattern, at,
                               tt::pattern_length(host_.project(), d, pattern));
                tabletop_record_add(was, /*note=*/true);
            }
            r.noteKey = -1;
        }
        return;
    }

    ++r.held;
    const int midi = msg.data1;
    // The drum machines take the twelve keys of any octave: BOOM's voices and CRATE's pads from C up.
    int key = drum ? midi % 12 : crate ? midi % 12 : std::clamp(midi, tt::LOW_NOTE, tt::HIGH_NOTE);
    if ((drum && key >= synth::drums::VOICES) || (crate && key >= tt::CRATE_PADS)) return;
    if (drum || crate) {
        tt::DeviceView& v = t.cursor();
        if (crate) v.pad = key;
        for (int i = 0; drum && i < tt::PADS; ++i)
            if (tt::PAD_VOICE[i] == key) v.pad = i, v.ac = false;
        tabletop_hear();
    }
    tabletop_record_hit(key, msg.data2, frame, /*advance=*/false);
}

// ─── Each frame ──────────────────────────────────────────────────────────────────────────────────

void TabletopController::tabletop_record_tick() {
    tt::State&    t = s_.tabletop;
    tt::Recorder& r = t.rec;
    if (!t.open) return;
    const int  device  = tabletop_record_device();
    const bool playing = host_.playing_song();
    if (device != r.device) {
        // Another device on screen: it is the armed one now, and the take on the last one is over.
        const bool done = r.open && (r.wrote || r.turned) && !r.loop;
        tabletop_record_end();
        r.lane_forget();
        r.device = device;
        r.held   = 0;
        if (done) {
            r.armed = false;
            set_status(s_, "TAKE DONE", true);
        } else if (r.armed && !r.song) {
            tabletop_record_launch();
        }
    }
    if (playing != r.playing) {
        r.playing = playing;
        r.lane_forget();
        if (!playing) {
            tabletop_record_end();
            r.armed = false;   // STOP ends recording
            return;
        }
        // START: a step take is over. Chains just made to record on stay with the take to come.
        if (r.wrote || r.turned) tabletop_record_end();
    }
    if (!r.armed || device < 0 || !playing) return;
    if (r.song) {
        tabletop_record_song();
        return;
    }

    // NOTES: watch the armed pattern come round.
    const tt::Device& d = t.rig.device[device];
    for (int i = 0; i < d.trackCount; ++i) {
        int pattern = 0, step = 0;
        if (!tabletop_record_position(d.tracks[i], -1, pattern, step, nullptr)) continue;
        int64_t clock = 0, row = -1, next = -1;
        host_.row_frames(d.tracks[i], clock, row, next);
        tt::Recorder::Seen& was = r.seen[0];
        const bool round = was.start >= 0 && row != was.start && (step <= was.step || pattern != was.songRow);
        was.start   = row;
        was.step    = step;
        was.songRow = pattern;
        if (round && (r.wrote || r.turned)) {
            if (r.forward) {
                r.forward = false;   // the note was written ahead, on the loop that now starts
            } else {
                const tt::Recorder::Seen at = was;
                const bool loop = r.loop;
                tabletop_record_end();   // one pass is one take, to undo one at a time
                r.seen[0] = at;
                if (!loop) {
                    r.armed = false;
                    set_status(s_, "TAKE DONE", true);
                }
            }
        }
        break;
    }
    if (r.armed) tabletop_lane_sync();   // after the loop's end: a take of one loop stops before it
}

void TabletopController::tabletop_record_song() {
    tt::State&        t = s_.tabletop;
    tt::Recorder&     r = t.rec;
    const tt::Device& d = t.rig.device[r.device];
    bool playing = false, done = true;
    for (int k = 0; k < d.trackCount; ++k) {
        const int                        track = d.tracks[k];
        const songcore::PlaybackPosition at    = host_.playheads(track);
        if (at.songRow < 0 || at.phraseStep < 0) continue;
        int64_t clock = 0, row = -1, next = -1;
        host_.row_frames(track, clock, row, next);
        tt::Recorder::Seen& s    = r.seen[k];
        const Project&      p    = host_.project();
        const int           step = at.chainRow * tt::BLOCK + at.phraseStep;
        const bool          first = s.start < 0;
        const bool round = !first && row != s.start && (step <= s.step || at.songRow != s.songRow);
        playing = true;

        if (round && s.whole && !s.done && s.chain >= 0) {
            // A pass is over: its chain goes into SONG, or silence where the track was muted.
            if (s.row < 0) {
                const int from = tt::take_row(p, d.tracks, d.trackCount);
                for (int i = 0; i < d.trackCount; ++i) r.seen[i].row = from;
            }
            if (s.row >= tt::SONG_ROWS) {
                tabletop_record_end();
                r.armed = false;
                set_status(s_, "SONG IS FULL", false);
                return;
            }
            const tt::Snapshot was   = tt::snapshot(p);
            int                chain = s.chain;
            if (s.muted * 2 > s.ticks) {
                chain = tt::silent_chain(host_.edit_project(), tt::cell_length(p, track, s.songRow));
                if (chain < 0) {
                    tabletop_record_end();
                    r.armed = false;
                    set_status(s_, "NO FREE CHAIN", false);
                    return;
                }
            }
            std::vector<int>& refs = host_.edit_project().tracks[static_cast<size_t>(track)].chainRefs;
            if (static_cast<int>(refs.size()) <= s.row) refs.resize(static_cast<size_t>(s.row) + 1, -1);
            refs[static_cast<size_t>(s.row)] = chain;
            set_status(s_, "TAKE: SONG ROW " + songcore::hex2(s.row), true);
            ++s.row;
            tabletop_record_add(was, /*note=*/true);
            s.done = !r.loop;
        }
        if (first || round) {
            s.whole = round || step == 0;
            s.ticks = s.muted = 0;
            s.chain = songcore::chain_at(host_.project(), track, at.songRow);
        }
        s.start   = row;
        s.step    = step;
        s.songRow = at.songRow;
        ++s.ticks;
        s.muted += host_.project().tracks[static_cast<size_t>(track)].mute;
        done = done && s.done;
    }
    if (playing && done) {
        tabletop_record_end();
        r.armed = false;
    }
}

}  // namespace pt::ui
