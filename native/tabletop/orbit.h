#pragma once

// ORBIT, the ring sequencer: three lanes, each a drum of the machine its cable goes to. A ring spreads
// PULSES hits as evenly as they go over STEPS steps, turned by ROTATE, and repeats over the pattern.
// The hits are in the song and nowhere else: a ring is read back from them.

#include "songcore/drum_steps.h"
#include "tabletop/crate.h"
#include "tabletop/pattern_view.h"

namespace pt::tabletop {

inline constexpr int ORBIT_STEPS = 16;   // the longest ring, and a new one

enum class OrbitColumn { VOICE, PULSES, ROTATE, STEPS };
inline constexpr int ORBIT_COLUMNS = 4;

struct Ring {
    int steps  = ORBIT_STEPS;
    int pulses = 0;
    int rotate = 0;
    bool operator==(const Ring& o) const { return steps == o.steps && pulses == o.pulses && rotate == o.rotate; }
};

inline bool ring_on(const Ring& r, int step) {
    const int k = ((step - r.rotate) % r.steps + r.steps) % r.steps;
    return k * r.pulses % r.steps < r.pulses;
}

// A ring turned by `by` in one of its three values: STEPS 1 to 16, PULSES none to STEPS, ROTATE round.
inline Ring ring_turned(Ring r, OrbitColumn column, int by) {
    if (column == OrbitColumn::STEPS) r.steps = std::clamp(r.steps + by, 1, ORBIT_STEPS);
    if (column == OrbitColumn::PULSES) r.pulses += by;
    if (column == OrbitColumn::ROTATE) r.rotate += by;
    r.pulses = std::clamp(r.pulses, 0, r.steps);
    r.rotate = (r.rotate % r.steps + r.steps) % r.steps;
    return r;
}

// A lane's voice is a drum of BOOM, or a pad of CRATE.

// Does the step play the lane's voice?
inline bool orbit_hit(const songcore::Project& p, const Device& d, int voice, int pattern, int step) {
    if (d.kind == DeviceKind::CRATE) {
        const int track = crate_track(d, voice);
        const songcore::PhraseStep* s = track < 0 ? nullptr : find_step(p, track, pattern, step);
        return s && d.pads[voice] >= 0 && songcore::step_has_note(*s) && s->instrument == d.pads[voice];
    }
    for (int i = 0; d.instrument >= 0 && i < d.trackCount; ++i) {
        const songcore::PhraseStep* s = find_step(p, d.tracks[i], pattern, step);
        if (s && (songcore::drum_step_mask(*s, d.instrument) >> voice & 1)) return true;
    }
    return false;
}

// Is there no room for the voice on a step that does not play it? A ring leaves such a step alone.
inline bool orbit_blocked(const songcore::Project& p, const Device& d, int voice, int pattern, int step) {
    const int track = d.kind == DeviceKind::CRATE ? crate_track(d, voice) : drum_track(d, voice);
    if (track < 0) return true;
    const songcore::PhraseStep* s = find_step(p, track, pattern, step);
    if (!s) return false;
    // A CRATE track plays one pad at a time, and a ring replaces none.
    if (d.kind == DeviceKind::CRATE) return songcore::step_has_note(*s) && !orbit_hit(p, d, voice, pattern, step);
    if (d.instrument < 0) return songcore::step_has_note(*s);
    if (songcore::drum_step_taken(*s, d.instrument)) return true;
    songcore::PhraseStep next = *s;
    return !songcore::drum_step_set(next, d.instrument, songcore::drum_step_mask(next, d.instrument) | 1 << voice);
}

// What the song holds of one lane, over the pattern's steps.
struct LaneSteps {
    bool hit[ALL_STEPS]     = {};
    bool blocked[ALL_STEPS] = {};
    int  length = 0;
    int  hits   = 0;
};

inline LaneSteps lane_steps(const songcore::Project& p, const Device& d, int voice, int pattern, int length) {
    LaneSteps out;
    out.length = std::clamp(length, 0, ALL_STEPS);
    for (int s = 0; s < out.length; ++s) {
        out.hit[s]     = orbit_hit(p, d, voice, pattern, s);
        out.blocked[s] = !out.hit[s] && orbit_blocked(p, d, voice, pattern, s);
        out.hits += out.hit[s];
    }
    return out;
}

inline bool ring_fits(const Ring& r, const LaneSteps& lane) {
    for (int s = 0; s < lane.length; ++s)
        if (!lane.blocked[s] && lane.hit[s] != ring_on(r, s % r.steps)) return false;
    return true;
}

// The ring the lane's hits make: `last` when they still do, else one of 16 steps, else the longest.
// False when no ring makes them: they were put by hand.
inline bool ring_of(const LaneSteps& lane, const Ring& last, Ring& out) {
    if (ring_fits(last, lane)) {
        out = last;
        return true;
    }
    for (int steps = ORBIT_STEPS; steps > 0; --steps)
        for (int pulses = 0; pulses <= steps; ++pulses)
            for (int rotate = 0; rotate < steps; ++rotate) {
                const Ring r{steps, pulses, rotate};
                if (ring_fits(r, lane)) {
                    out = r;
                    return true;
                }
            }
    return false;
}

}  // namespace pt::tabletop
