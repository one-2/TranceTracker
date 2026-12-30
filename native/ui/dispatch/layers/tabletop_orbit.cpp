// ORBIT's buttons. Three lanes, each a drum of the machine the cable goes to, and a ring for each:
// PULSES, ROTATE, STEPS. A turn puts the ring's hits into the pattern, on that drum only. A lane with
// hits no ring makes asks before the first turn writes over them.

#include "ui/dispatch/dispatch_common.h"

#include "songcore/drum_steps.h"
#include "tabletop/crate.h"
#include "tabletop/orbit.h"

namespace pt::ui {

namespace tt = pt::tabletop;

namespace {

// The drum of a lane: a voice of BOOM, or a pad of CRATE. `pad` is its place on the machine's pads.
int voice_of(const tt::Device& d, int pad) { return d.kind == tt::DeviceKind::CRATE ? pad : tt::PAD_VOICE[pad]; }
int pads_of(const tt::Device& d) { return d.kind == tt::DeviceKind::CRATE ? tt::CRATE_PADS : tt::PADS; }

}  // namespace

// The lane's ring set to `ring`.
void InputDispatcher::tabletop_orbit_write(int lane, tt::Ring ring, bool confirmed) {
    tt::State&      t       = s_.tabletop;
    tt::Device&     d       = t.rig.device[t.device];
    const int       pad     = t.rig.seq[t.seq].voice[lane] % pads_of(d);
    const int       voice   = voice_of(d, pad);
    const int       pattern = t.cursor().pattern;
    const bool      crate   = d.kind == tt::DeviceKind::CRATE;
    const Project&  p       = host_.project();
    const int       length  = tt::pattern_length(p, d, pattern);
    const tt::LaneSteps now = tt::lane_steps(p, d, voice, pattern, length);

    tt::Ring made;
    if (!confirmed && !tt::ring_of(now, t.ring[pattern][lane], made)) {
        t.ringAsked = ring;
        s_.confirm.open(ConfirmDialogState::Kind::ARP_OVERWRITE);   // "OVERWRITE?"
        return;
    }

    // What changes, and whether it can, before anything is written.
    bool adds = false, taken = false;
    for (int s = 0; s < now.length; ++s) {
        if (!tt::ring_on(ring, s % ring.steps) || now.hit[s]) continue;
        if (now.blocked[s]) taken = true;
        else adds = true;
    }
    const int track = crate ? tt::crate_track(d, pad) : tt::drum_track(d, voice);
    if (track < 0) {
        set_status(s_, "NO FREE TRACK", false);
        return;
    }
    const bool made_instrument = crate ? d.pads[pad] >= 0 : d.instrument >= 0;
    if (adds && !made_instrument && tt::free_instrument(p, t.rig) < 0) {
        set_status(s_, "NO FREE INSTRUMENT", false);
        return;
    }
    // A new or a shorter track gets the pattern's length first.
    if (adds && (songcore::chain_at(p, track, pattern) < 0 || !tt::step_heard(p, track, pattern, length - 1))) {
        if (!tabletop_length_fits(track, length)) return;
        tt::set_length(host_.edit_project(), track, pattern, length, t.stash);
    }
    // Before a step names the slot: from then on it is not free.
    const int id = !adds ? (crate ? d.pads[pad] : d.instrument)
                   : crate ? tabletop_pad_instrument(pad) : tabletop_instrument();

    bool wrote = false;
    for (int s = 0; s < now.length; ++s) {
        const bool want = tt::ring_on(ring, s % ring.steps) && !now.blocked[s];
        if (want == now.hit[s]) continue;
        Project& q = host_.edit_project();
        if (crate) {
            songcore::PhraseStep* step = tt::make_step(q, track, pattern, s);
            if (!step) {
                set_status(s_, "NO FREE PHRASE", false);
                break;
            }
            step->note       = want ? songcore::note_from_midi(tt::CRATE_NOTE) : songcore::Note::EMPTY();
            step->instrument = want ? id : 0;
            step->volume     = want ? tt::CRATE_PLAIN : songcore::PhraseStep{}.volume;
            wrote            = true;
        } else if (want) {
            songcore::PhraseStep* step = tt::make_step(q, track, pattern, s);
            if (!step) {
                set_status(s_, "NO FREE PHRASE", false);
                break;
            }
            wrote = songcore::drum_step_set(*step, id, songcore::drum_step_mask(*step, id) | 1 << voice) || wrote;
        } else {   // off, from whichever of the machine's tracks has it
            for (int i = 0; i < d.trackCount; ++i) {
                const songcore::PhraseStep* has = tt::find_step(q, d.tracks[i], pattern, s);
                const int mask = has ? songcore::drum_step_mask(*has, id) : 0;
                if (!(mask >> voice & 1)) continue;
                songcore::PhraseStep* step = tt::make_step(q, d.tracks[i], pattern, s);
                wrote = songcore::drum_step_set(*step, id, mask & ~(1 << voice)) || wrote;
            }
        }
    }
    t.ring[pattern][lane] = ring;
    if (wrote) mark_modified();
    if (taken) set_status(s_, "SOME STEPS ARE TAKEN", false);
}

void InputDispatcher::tabletop_orbit_gesture(Gesture g) {
    tt::State&   t     = s_.tabletop;
    tt::Seq&     seq   = t.rig.seq[t.seq];
    tt::SeqView& sv    = t.seqView[t.seq];
    const bool   wired = seq.part[0] >= 0;
    tt::DeviceView& v      = t.cursor();
    const bool      onRow  = sv.row == tt::SeqRow::PATTERN;
    const int       lane   = std::clamp(sv.key, 0, tt::ORBIT_LANES - 1);
    const auto      column = static_cast<tt::OrbitColumn>(sv.knob % tt::ORBIT_COLUMNS);
    // The drum under the cursor is the machine's picked drum: it is heard, muted and recorded as that.
    if (wired && !onRow) v.pad = seq.voice[lane] % pads_of(t.rig.device[t.device]);

    switch (g) {
        case Gesture::DPAD_LEFT:
        case Gesture::DPAD_RIGHT: {
            const int by = g == Gesture::DPAD_LEFT ? -1 : 1;
            if (!wired) return;
            if (onRow) v.slot = step_wrapping(v.slot, by, tt::SLOTS);
            else sv.knob = step_wrapping(sv.knob, by, tt::ORBIT_COLUMNS);
            return;
        }
        case Gesture::DPAD_UP:
            if (!wired || onRow) return;
            if (lane == 0) sv.row = tt::SeqRow::PATTERN;
            else sv.key = lane - 1;
            return;
        case Gesture::DPAD_DOWN:
            if (!wired) return;
            if (onRow) {
                sv.row = tt::SeqRow::KNOBS;
                sv.key = 0;
            } else {
                sv.key = std::min(lane + 1, tt::ORBIT_LANES - 1);
            }
            return;
        case Gesture::R_UP:
        case Gesture::B:      tabletop_to_table(); return;
        case Gesture::R_DOWN: tabletop_open_desk(); return;
        default: break;
    }
    if (tabletop_common(g)) return;
    if (g == Gesture::L_B) {
        tabletop_undo();
        return;
    }
    if (!wired) {
        set_status(s_, "NO CABLE TO A DRUM MACHINE", false);
        return;
    }
    const tt::Device& d = t.rig.device[t.device];
    if (g == Gesture::R_START) {
        tabletop_record_switch();
        return;
    }
    if (onRow && v.slot == tt::SLOT_REC &&
        (g == Gesture::A || g == Gesture::A_A || g == Gesture::A_LEFT || g == Gesture::A_RIGHT ||
         g == Gesture::A_UP || g == Gesture::A_DOWN || g == Gesture::A_B)) {
        tabletop_rec_gesture(g);
        return;
    }
    const bool onLength = onRow && v.slot == tt::SLOT_LENGTH;
    const auto length   = [&] { return tt::pattern_length(host_.project(), d, v.pattern); };
    const int  pads     = pads_of(d);
    const int  pad      = seq.voice[lane] % pads;

    // The lane's ring as the song holds it; where no ring makes its hits, as many pulses on 16 steps.
    const auto ring = [&] {
        const tt::LaneSteps now = tt::lane_steps(host_.project(), d, voice_of(d, pad), v.pattern, length());
        tt::Ring            out;
        if (!tt::ring_of(now, t.ring[v.pattern][lane], out))
            out = tt::Ring{tt::ORBIT_STEPS, std::min(now.hits, tt::ORBIT_STEPS), 0};
        return out;
    };
    const auto set_ring = [&](const tt::Ring& next) {
        if (!(next == ring())) tabletop_orbit_write(lane, next, /*confirmed=*/false);
    };
    // The next drum no other lane has.
    const auto pick = [&](int by) {
        int next = pad;
        for (int i = 0; i < pads; ++i) {
            next = step_wrapping(next, by, pads);
            bool used = false;
            for (int other = 0; other < tt::ORBIT_LANES; ++other)
                used = used || (other != lane && seq.voice[other] % pads == next);
            if (!used) break;
        }
        seq.voice[lane] = next;
        v.pad           = next;
        tabletop_save_layout();
        if (!host_.is_playing()) tabletop_hear();
    };
    const auto turn = [&](int small, int big) {
        if (onRow) {
            if (onLength) tabletop_set_length(length() + (big ? big * tt::BLOCK : small));
        } else if (column == tt::OrbitColumn::VOICE) {
            if (small) pick(small);
        } else {
            set_ring(tt::ring_turned(ring(), column, small + big * 4));
        }
    };

    switch (g) {
        case Gesture::A:
        case Gesture::A_A:
            if (onRow) {
                if (v.slot < tt::PATTERNS) tabletop_pattern(v.slot);
            } else if (column == tt::OrbitColumn::VOICE) {
                tabletop_hear();
            }
            break;
        case Gesture::A_LEFT:  turn(-1, 0); break;
        case Gesture::A_RIGHT: turn(+1, 0); break;
        case Gesture::A_DOWN:  turn(0, -1); break;
        case Gesture::A_UP:    turn(0, +1); break;
        case Gesture::A_B:
            if (onRow) {
                if (onLength) tabletop_set_length(tt::BLOCK);
                break;
            }
            {
                tt::Ring next = ring();
                if (column == tt::OrbitColumn::VOICE || column == tt::OrbitColumn::PULSES) next.pulses = 0;
                if (column == tt::OrbitColumn::ROTATE) next.rotate = 0;
                if (column == tt::OrbitColumn::STEPS) next.steps = tt::ORBIT_STEPS;
                // A lane with hits put by hand reads as some ring: taking them off asks all the same.
                if (column == tt::OrbitColumn::VOICE) tabletop_orbit_write(lane, next, /*confirmed=*/false);
                else set_ring(next);
            }
            break;
        case Gesture::A_START:
            if (!onRow) tabletop_hear();
            break;
        case Gesture::B_UP:   tabletop_pattern(v.pattern + 1); break;
        case Gesture::B_DOWN: tabletop_pattern(v.pattern - 1); break;
        default: break;
    }
}

}  // namespace pt::ui
