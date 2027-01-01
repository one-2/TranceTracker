#pragma once

// A TABLETOP device's knob automation (model.h, KnobLane): the lane of a track in a pattern, its step,
// and what it sets there. A value holds until a later step of the lane changes the same control, and
// each round of the lane starts from the instrument's own settings, as a phrase's changes do.

#include <algorithm>

#include "songcore/model.h"
#include "songcore/param_lock.h"

namespace songcore {

inline constexpr int KNOB_LANE_STEPS = 64;   // the most a lane has, as a pattern

inline const KnobLane* find_lane(const Project& p, int track, int pattern) {
    for (const KnobLane& lane : p.knobLanes)
        if (lane.track == track && lane.pattern == pattern) return &lane;
    return nullptr;
}

// The lane, made locked and empty where there is none.
inline KnobLane& make_lane(Project& p, int track, int pattern) {
    for (KnobLane& lane : p.knobLanes)
        if (lane.track == track && lane.pattern == pattern) return lane;
    KnobLane lane;
    lane.track   = track;
    lane.pattern = pattern;
    p.knobLanes.push_back(std::move(lane));
    return p.knobLanes.back();
}

// A locked lane with no change says nothing: it leaves the song.
inline void prune_lanes(Project& p) {
    p.knobLanes.erase(std::remove_if(p.knobLanes.begin(), p.knobLanes.end(),
                                     [](const KnobLane& l) { return l.lock && l.steps.empty(); }),
                      p.knobLanes.end());
}

// The lane's step when the pattern is at `patternStep` and has played `count` rows.
inline int lane_step(const KnobLane& lane, int patternStep, int count) {
    const int at = lane.lock || lane.length < 1 ? patternStep : count % lane.length;
    return std::clamp(at, 0, KNOB_LANE_STEPS - 1);
}

// The lane's changes up to `step` on top of `out` (a synth's: out.engine >= 0).
inline void apply_lane(StepParams& out, const KnobLane& lane, int step) {
    for (const auto& [at, locks] : lane.steps) {
        if (at > step) break;
        apply_locks(out, locks);
    }
}

}  // namespace songcore
