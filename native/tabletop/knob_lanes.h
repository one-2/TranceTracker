#pragma once

// What a synth's knob lane in a pattern holds, for the screen: the knobs are the engine's parameters,
// in knob_at's order. Only the synths with an engine (ACID, MONO, POLY, SUCKER) have lanes. Nothing
// here writes: layers/tabletop_lanes.cpp does.

#include "songcore/knob_lane.h"
#include "tabletop/pattern_view.h"
#include "tabletop/synth.h"

namespace pt::tabletop {

inline bool has_lane(const Device& d) { return engine_of(d.kind) != nullptr && d.trackCount > 0; }

inline const songcore::KnobLane* lane_of(const songcore::Project& p, const Device& d, int pattern) {
    return has_lane(d) ? songcore::find_lane(p, d.tracks[0], pattern) : nullptr;
}

inline bool lane_locked(const songcore::Project& p, const Device& d, int pattern) {
    const songcore::KnobLane* lane = lane_of(p, d, pattern);
    return !lane || lane->lock;
}

// The steps the lane goes round on; `locked` is the pattern's length.
inline int lane_length(const songcore::Project& p, const Device& d, int pattern, int locked) {
    const songcore::KnobLane* lane = lane_of(p, d, pattern);
    return lane && !lane->lock ? lane->length : locked;
}

// Does the step itself change `knob` (-1: any)? A lit box.
inline bool lane_holds(const songcore::Project& p, const Device& d, int pattern, int step, int knob = -1) {
    const songcore::KnobLane* lane = lane_of(p, d, pattern);
    if (!lane) return false;
    const auto at = lane->steps.find(step);
    if (at == lane->steps.end()) return false;
    if (knob < 0) return !at->second.empty();
    return at->second.count(songcore::lock_key(*engine_of(d.kind), knob, songcore::ParamPart{})) != 0;
}

// What `knob` stands at on `step`: the lane's last change up to it, else the instrument's own.
inline int lane_value(const songcore::Project& p, const Device& d, int pattern, int step, int knob) {
    const songcore::Instrument fresh;
    const songcore::Instrument& ins =
        d.instrument >= 0 ? p.instruments[static_cast<size_t>(d.instrument)] : fresh;
    songcore::StepParams now;
    now.engine = songcore::va_engine_index(kind_def(d.kind).type);
    for (int i = 0; i < knob_count(d.kind) && i < synth::va::PARAMS; ++i)
        now.value[i] = static_cast<uint8_t>(knob_at(ins, d.kind, i).value);
    if (const songcore::KnobLane* lane = lane_of(p, d, pattern)) songcore::apply_lane(now, *lane, step);
    return now.value[knob];
}

// Does every change of the step only put a knob back where the instrument has it?
inline bool lane_returns(const songcore::Project& p, const Device& d, int pattern, int step) {
    if (!lane_holds(p, d, pattern, step) || d.instrument < 0) return false;
    const songcore::Instrument& ins = p.instruments[static_cast<size_t>(d.instrument)];
    for (int i = 0; i < knob_count(d.kind); ++i)
        if (lane_holds(p, d, pattern, step, i) && lane_value(p, d, pattern, step, i) != knob_at(ins, d.kind, i).value)
            return false;
    return true;
}

// The 16 steps of the lane on the AUTO row, from 0: a locked lane's are the panel's.
inline int lane_page(const songcore::Project& p, const Device& d, int pattern, int panelPage, int ownPage,
                     int locked) {
    if (lane_locked(p, d, pattern)) return panelPage;
    return std::clamp(ownPage, 0, (lane_length(p, d, pattern, locked) - 1) / BLOCK);
}

}  // namespace pt::tabletop
