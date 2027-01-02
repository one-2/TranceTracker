// TABLETOP's knob lanes (songcore/knob_lane.h). With REC on and the song playing, a knob turn goes on the
// step that plays. OVERDUB adds to what the lane holds; without it the take clears the steps it passes,
// and the knobs turned since REC came on are held. Per step, the same lane is written and cleared by hand.

#include "ui/dispatch/tabletop_controller.h"

#include "tabletop/knob_lanes.h"

namespace pt::ui {

namespace tt = pt::tabletop;

namespace {

// `knob` turned from `was`: by `by`, to `to`, or back to its default.
int turned(const tt::Knob& k, int was, int by, bool reset, int to) {
    if (reset) return k.def;
    const int want = std::clamp(to >= 0 ? to : was + by, 0, k.top);
    return synth::va::snap(static_cast<uint8_t>(was), want, static_cast<uint8_t>(k.top));
}

std::string knob_key(const tt::Device& d, int knob) {
    return songcore::lock_key(*tt::engine_of(d.kind), knob, songcore::ParamPart{});
}

}  // namespace

void TabletopController::tabletop_overdub_switch() {
    tt::Recorder& r = s_.tabletop.rec;
    r.overdub = !r.overdub;
    r.knobs   = 0;   // a replacing take holds only what is turned while it replaces
    set_status(s_, r.overdub ? "OVERDUB ON" : "OVERDUB OFF", true);
}

bool TabletopController::tabletop_lane_records(int device) const {
    const tt::State& t = s_.tabletop;
    return t.open && t.rec.armed && !t.rec.song && host_.playing_song() && device >= 0 &&
           device == tabletop_record_device() && tt::has_lane(t.rig.device[device]);
}

int TabletopController::tabletop_lane_step(int device) {
    const tt::State& t = s_.tabletop;
    if (device < 0 || device >= t.rig.count || !tt::has_lane(t.rig.device[device])) return -1;
    const tt::Device& d       = t.rig.device[device];
    int               pattern = 0, step = 0;
    if (!tabletop_record_position(d.tracks[0], -1, pattern, step, nullptr) || pattern != t.view[device].pattern)
        return -1;
    const songcore::KnobLane* lane = tt::lane_of(host_.project(), d, pattern);
    return lane ? songcore::lane_step(*lane, step, std::max(host_.playheads(d.tracks[0]).laneCount, 0)) : step;
}

// ─── A take ──────────────────────────────────────────────────────────────────────────────────────

void TabletopController::tabletop_lane_mark() {
    tt::Recorder& r      = s_.tabletop.rec;
    const int     device = tabletop_record_device();
    if (device < 0 || !tt::has_lane(s_.tabletop.rig.device[device])) return;
    const int track = s_.tabletop.rig.device[device].tracks[0];
    int       pattern = 0, step = 0;
    if (!tabletop_record_position(track, -1, pattern, step, nullptr)) return;
    r.laneRow  = pattern;
    r.laneSeen = host_.playheads(track).laneCount;
}

void TabletopController::tabletop_lane_sync() {
    tt::Recorder& r      = s_.tabletop.rec;
    const int     device = tabletop_record_device();
    if (r.song || device < 0 || !tt::has_lane(s_.tabletop.rig.device[device])) return;
    const tt::Device& d       = s_.tabletop.rig.device[device];
    const int         track   = d.tracks[0];
    int               pattern = 0, step = 0;
    if (!tabletop_record_position(track, -1, pattern, step, nullptr)) return;
    const int count = host_.playheads(track).laneCount;
    if (count < 0) return;
    if (pattern != r.laneRow) {
        r.lane_forget();
        r.laneRow = pattern;
    }

    if (!r.overdub && count != r.laneSeen) {
        // Every row played since the last frame. A pattern just entered: from its first step.
        int from = r.laneSeen >= 0 && count > r.laneSeen ? r.laneSeen + 1 : count < 4 ? 0 : count;
        from = std::max(from, count - songcore::KNOB_LANE_STEPS + 1);
        const int length = std::max(tt::pattern_length(host_.project(), d, pattern), 1);
        for (int k = from; k <= count; ++k) {
            const songcore::KnobLane* lane = tt::lane_of(host_.project(), d, pattern);
            if (!lane) break;
            const int at = lane->lock ? ((step - (count - k)) % length + length) % length : k % lane->length;
            std::map<std::string, int> now;
            // The lane starts again from the instrument: what is held goes on its first step.
            for (int i = 0; at == 0 && i < tt::knob_count(d.kind); ++i)
                if (r.knobs >> i & 1) now[knob_key(d, i)] = r.knobValue[i];
            tabletop_lane_put(track, pattern, at, now, /*take=*/true);
        }
    }
    r.laneSeen = count;

    // The rows walked ahead still hold what the take is about to clear: the hand stays on the knob.
    if (!r.overdub && r.knobs) {
        songcore::StepParams held;
        held.engine = songcore::va_engine_index(tt::kind_def(d.kind).type);
        held.mask   = r.knobs;
        std::copy(std::begin(r.knobValue), std::end(r.knobValue), held.value);
        host_.hold_step_params(track, held, r.knobs);
    }
}

void TabletopController::tabletop_lane_play(int knob, int by, bool reset, int to) {
    tt::State&        t      = s_.tabletop;
    tt::Recorder&     r      = t.rec;
    const int         device = tabletop_record_device();
    const tt::Device& d      = t.rig.device[device];
    const int         track  = d.tracks[0];
    int               pattern = 0, step = 0;
    if (!tabletop_record_position(track, -1, pattern, step, nullptr)) {
        set_status(s_, "THIS TRACK IS NOT PLAYING YET", false);
        return;
    }
    if (tabletop_instrument(device) < 0) return;
    const songcore::KnobLane* lane = tt::lane_of(host_.project(), d, pattern);
    const int at  = lane ? songcore::lane_step(*lane, step, std::max(host_.playheads(track).laneCount, 0)) : step;
    const int was = !r.overdub && r.laneRow == pattern && (r.knobs >> knob & 1)
                        ? r.knobValue[knob]
                        : tt::lane_value(host_.project(), d, pattern, at, knob);
    const tt::Knob k = tt::knob_at(host_.project().instruments[static_cast<size_t>(d.instrument)], d.kind, knob);
    const int now = turned(k, was, by, reset, to);
    if (now == was) return;

    std::map<std::string, int> locks;
    if (const songcore::KnobLane* has = tt::lane_of(host_.project(), d, pattern))
        if (const auto found = has->steps.find(at); found != has->steps.end()) locks = found->second;
    locks[knob_key(d, knob)] = now;
    tabletop_lane_put(track, pattern, at, locks, /*take=*/true);

    r.laneRow = pattern;
    r.knobs |= static_cast<uint16_t>(1u << knob);
    r.knobValue[knob] = static_cast<uint8_t>(now);
    // Heard at once; the rows not yet walked take it from the lane.
    songcore::StepParams held;
    held.engine = songcore::va_engine_index(tt::kind_def(d.kind).type);
    held.mask   = static_cast<uint16_t>(1u << knob);
    held.value[knob] = static_cast<uint8_t>(now);
    host_.hold_step_params(track, held, held.mask);
    set_status(s_, std::string(k.name) + " " + songcore::hex2(now) + " ON STEP " + std::to_string(at + 1), true);
}

// The one place a lane's step changes: empty `locks` clears it.
void TabletopController::tabletop_lane_put(int track, int pattern, int step, const std::map<std::string, int>& locks,
                                        bool take) {
    const songcore::KnobLane* has = songcore::find_lane(host_.project(), track, pattern);
    std::map<std::string, int> before;
    if (has)
        if (const auto at = has->steps.find(step); at != has->steps.end()) before = at->second;
    if (before == locks) return;
    Project&            p    = host_.edit_project();
    songcore::KnobLane& lane = songcore::make_lane(p, track, pattern);
    if (locks.empty()) lane.steps.erase(step);
    else lane.steps[step] = locks;
    songcore::prune_lanes(p);
    if (take) {
        tt::Change c;
        c.kind        = tt::Change::LANE;
        c.at          = track;
        c.from        = pattern;
        c.row         = step;
        c.knobsBefore = before;
        c.knobsAfter  = locks;
        tabletop_record_take().push_back(std::move(c));
        s_.tabletop.rec.turned = true;
    }
    mark_modified();
}

// ─── By hand ─────────────────────────────────────────────────────────────────────────────────────

bool TabletopController::tabletop_lane_turn(int step, int knob, int by, bool reset, int to) {
    tt::State& t = s_.tabletop;
    if (!t.panel() || !tt::has_lane(t.rig.device[t.device]) || step < 0 || step >= songcore::KNOB_LANE_STEPS ||
        knob < 0 || knob >= tt::knob_count(t.rig.device[t.device].kind) || tabletop_instrument() < 0)
        return false;
    const tt::Device& d       = t.rig.device[t.device];
    const int         pattern = t.cursor().pattern;
    const tt::Knob    k = tt::knob_at(host_.project().instruments[static_cast<size_t>(d.instrument)], d.kind, knob);
    const int         was = tt::lane_value(host_.project(), d, pattern, step, knob);
    const int         now = turned(k, was, by, reset, to);

    const auto locks_of = [&](int at) {
        std::map<std::string, int> locks;
        if (const songcore::KnobLane* has = tt::lane_of(host_.project(), d, pattern))
            if (const auto found = has->steps.find(at); found != has->steps.end()) locks = found->second;
        return locks;
    };
    // A value holds in the lane until the next change: the step after gets back what it had. At the end
    // of the lane the next round starts from the instrument.
    const int  next  = step + 1;
    const int  end   = tt::lane_length(host_.project(), d, pattern,
                                       tt::pattern_length(host_.project(), d, pattern));
    const bool give  = next < end && !tt::lane_holds(host_.project(), d, pattern, next, knob);
    const int  after = give ? tt::lane_value(host_.project(), d, pattern, next, knob) : 0;

    // A step that does not change the knob yet takes it where it stands, turned or not.
    std::map<std::string, int> locks = locks_of(step);
    locks[knob_key(d, knob)]         = now;
    tabletop_lane_put(d.tracks[0], pattern, step, locks, /*take=*/false);
    if (give && after != now) {
        locks                    = locks_of(next);
        locks[knob_key(d, knob)] = after;
        tabletop_lane_put(d.tracks[0], pattern, next, locks, /*take=*/false);
    }
    set_status(s_, std::string(k.name) + " " + songcore::hex2(now) + " ON STEP " + std::to_string(step + 1), true);
    return true;
}

void TabletopController::tabletop_lane_clear(int step, int knob) {
    tt::State& t = s_.tabletop;
    if (!t.panel() || !tt::has_lane(t.rig.device[t.device])) return;
    const tt::Device& d       = t.rig.device[t.device];
    const int         pattern = t.cursor().pattern;
    const auto locks_of = [&](int at) {
        std::map<std::string, int> locks;
        if (const songcore::KnobLane* has = tt::lane_of(host_.project(), d, pattern))
            if (const auto found = has->steps.find(at); found != has->steps.end()) locks = found->second;
        return locks;
    };
    std::map<std::string, int> locks = locks_of(step);
    if (knob >= 0) locks.erase(knob_key(d, knob));
    else locks.clear();
    tabletop_lane_put(d.tracks[0], pattern, step, locks, /*take=*/false);

    // A change on the next step that now says what already holds goes with it.
    std::map<std::string, int> next = locks_of(step + 1);
    for (int i = 0; i < tt::knob_count(d.kind); ++i)
        if ((knob < 0 || knob == i) && tt::lane_holds(host_.project(), d, pattern, step + 1, i) &&
            tt::lane_value(host_.project(), d, pattern, step + 1, i) ==
                tt::lane_value(host_.project(), d, pattern, step, i))
            next.erase(knob_key(d, i));
    tabletop_lane_put(d.tracks[0], pattern, step + 1, next, /*take=*/false);
}

// ─── Setting a step ──────────────────────────────────────────────────────────────────────────────

bool TabletopController::tabletop_lane_edit_gesture(Gesture g) {
    tt::State&      t      = s_.tabletop;
    tt::DeviceView& v      = t.cursor();
    const int       knobs  = tt::knob_count(t.rig.device[t.device].kind);
    const int       perRow = tt::knobs_per_row(knobs);
    switch (g) {
        case Gesture::DPAD_LEFT:  v.knob = step_wrapping(v.knob, -1, knobs); return true;
        case Gesture::DPAD_RIGHT: v.knob = step_wrapping(v.knob, +1, knobs); return true;
        case Gesture::DPAD_UP:
            if (v.knob >= perRow) v.knob -= perRow;
            return true;
        case Gesture::DPAD_DOWN:
            if (v.knob < perRow && knobs > perRow) v.knob = std::min(v.knob + perRow, knobs - 1);
            return true;
        case Gesture::A:
        case Gesture::A_A:
        case Gesture::A_RELEASE:      // the A that opened the step, let go
        case Gesture::STOP_PREVIEW: return true;
        case Gesture::A_LEFT:  tabletop_knob(-1, false); return true;
        case Gesture::A_RIGHT: tabletop_knob(+1, false); return true;
        case Gesture::A_DOWN:  tabletop_knob(-16, false); return true;
        case Gesture::A_UP:    tabletop_knob(+16, false); return true;
        case Gesture::A_B:     tabletop_lane_clear(t.laneEdit, v.knob); return true;
        case Gesture::A_START: tabletop_hear(); return true;
        case Gesture::B:       t.laneEdit = -1; return true;
        default:               return tabletop_common(g);
    }
}

void TabletopController::tabletop_lane_lock(bool lock) {
    tt::State& t = s_.tabletop;
    if (!t.panel() || !tt::has_lane(t.rig.device[t.device])) return;
    const tt::Device& d       = t.rig.device[t.device];
    const int         pattern = t.cursor().pattern;
    if (tt::lane_locked(host_.project(), d, pattern) == lock) return;
    const int length = std::max(tt::pattern_length(host_.project(), d, pattern), 1);
    Project&            p    = host_.edit_project();
    songcore::KnobLane& lane = songcore::make_lane(p, d.tracks[0], pattern);
    lane.lock = lock;
    if (!lock && lane.length == 0) lane.length = length;
    songcore::prune_lanes(p);
    mark_modified();
    set_status(s_, lock ? "LANE LOCKED" : "LANE UNLOCKED", true);
}

void TabletopController::tabletop_lane_length(int steps) {
    tt::State& t = s_.tabletop;
    if (!t.panel() || tt::lane_locked(host_.project(), t.rig.device[t.device], t.cursor().pattern)) return;
    songcore::KnobLane& lane = songcore::make_lane(host_.edit_project(), t.rig.device[t.device].tracks[0],
                                                   t.cursor().pattern);
    lane.length = std::clamp(steps, 1, songcore::KNOB_LANE_STEPS);
    mark_modified();
}

}  // namespace pt::ui
