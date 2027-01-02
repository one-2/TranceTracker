// TABLETOP's effect boxes: the rack of the song's send buses, and one box's knobs and sends.

#include "ui/dispatch/tabletop_controller.h"

#include "tabletop/boxes.h"
#include "tabletop/insert.h"

namespace pt::ui {

namespace tt = pt::tabletop;

// From the shelf onto the rack: on the AUX the shelf was opened for, else the first free one.
void TabletopController::tabletop_place_box(int type) {
    tt::State&     t = s_.tabletop;
    const Project& p = host_.project();
    const bool     empty = t.boxFor >= 0 && !songcore::bus_exists(p, t.boxFor);
    const int      bus   = empty ? t.boxFor : tt::free_aux(p);
    if (bus < 0) {
        set_status(s_, "NO FREE AUX", false);
        return;
    }
    if (songcore::bus_budget_used(p, s_.caps.busBudget) + songcore::bus_cost(type) > s_.caps.busBudget) {
        set_status(s_, "NO CPU FOR BUS", false);
        return;
    }
    songcore::init_bus(host_.edit_project(), bus, type);
    host_.push_globals();
    mark_modified();
    t.boxFor = -1;
    t.rack   = bus;
    t.screen = tt::Screen::RACK;
    set_status(s_, tt::box_name(host_.project(), bus) + " ON AUX " +
                       std::to_string(bus - songcore::BUS_EXTRA_FIRST + 1), true);
}

void TabletopController::tabletop_rack_gesture(Gesture g) {
    tt::State& t = s_.tabletop;
    const auto onto = [&](int slot) { t.rack = (slot + tt::RACK_SLOTS) % tt::RACK_SLOTS; };
    switch (g) {
        case Gesture::DPAD_LEFT:  onto(t.rack - 1); break;
        case Gesture::DPAD_RIGHT: onto(t.rack + 1); break;
        case Gesture::DPAD_UP:
        case Gesture::DPAD_DOWN:  onto(t.rack + tt::RACK_COLUMNS); break;
        case Gesture::A:
        case Gesture::A_A:
            if (songcore::bus_exists(host_.project(), t.rack)) {
                t.screen  = tt::Screen::BOX;
                t.boxRow  = 0;
                t.boxKnob = 0;
            } else {
                t.boxFor = t.rack;
                t.tab    = tt::SHELF_BOXES;
                t.item   = 0;
                t.screen = tt::Screen::SHELF;
            }
            break;
        case Gesture::A_B:
            // The tracker's own question: every send to the box goes with it.
            if (t.rack < songcore::BUS_EXTRA_FIRST) {
                set_status(s_, "REV AND DEL STAY", false);
            } else if (songcore::bus_exists(host_.project(), t.rack)) {
                s_.confirm.open(ConfirmDialogState::Kind::REMOVE_BUS);
                s_.confirm.step = t.rack;
            }
            break;
        case Gesture::R_RIGHT:
        case Gesture::B:      t.screen = tt::Screen::TABLE; break;
        case Gesture::R_DOWN: tabletop_open_desk(); break;
        case Gesture::R_UP:   tabletop_to_project(); break;
        default:              tabletop_common(g); break;
    }
}

// ─── The insert jacks ────────────────────────────────────────────────────────────────────────────

void TabletopController::tabletop_open_insert() {
    tt::State& t  = s_.tabletop;
    const int  at = t.insert_here();
    if (at >= tt::INSERT_LIVE &&
        tt::channel_tracks(host_.project(), t.rig, at - tt::INSERT_LIVE) == 0) {
        set_status(s_, "NO SOUND HERE", false);
        return;
    }
    t.insertAt   = at;
    t.insertKnob = 0;
    if (tt::insert_at(host_.project(), t.rig, at).type != songcore::INSERT_NONE) {
        t.screen = tt::Screen::INSERT;
    } else {
        t.insertFor = at;
        t.item      = 0;
        t.screen    = tt::Screen::SHELF;
    }
}

void TabletopController::tabletop_write_insert(int at, const songcore::Insert& box) {
    tt::put_insert(host_.edit_project(), s_.tabletop.rig, at, box);
    if (at >= tt::INSERT_LIVE) tabletop_save_layout();
    host_.push_globals();
    mark_modified();
}

void TabletopController::tabletop_fit_insert(int type) {
    tt::State& t = s_.tabletop;
    tabletop_write_insert(t.insertFor, songcore::insert_box(type));
    t.insertFor = -1;
    t.screen    = tt::Screen::INSERT;
}

void TabletopController::tabletop_take_insert() {
    tt::State& t  = s_.tabletop;
    const int  at = t.insert_here();
    const int  was = tt::insert_at(host_.project(), t.rig, at).type;
    if (was == songcore::INSERT_NONE) return;
    tabletop_write_insert(at, songcore::Insert{});
    // MIX without its limiter: a loud mix clips at the output.
    if (tt::is_mix_strip(at) && was == songcore::INSERT_LIMIT) set_status(s_, "NO LIMIT: CAN CLIP", false);
}

void TabletopController::tabletop_insert_turn(int by, bool reset) {
    tt::State&             t   = s_.tabletop;
    const int              at  = t.insertAt;
    const songcore::Insert box = tt::insert_at(host_.project(), t.rig, at);
    const songcore::InsertType* type = songcore::insert_type(box.type);
    if (!type) return;
    const int                  k    = std::min(t.insertKnob, type->knobs - 1);
    const songcore::InsertKnob knob = type->knob[k];
    const int                  was  = tt::insert_value(host_.project(), t.rig, at, k);
    const int                  now  = reset ? knob.def : std::clamp(was + by, 0, knob.count - 1);
    if (now == was) return;
    tt::set_insert_value(host_.edit_project(), t.rig, at, k, now);
    if (at >= tt::INSERT_LIVE) tabletop_save_layout();
    host_.push_globals();
    mark_modified();
}

void TabletopController::tabletop_insert_gesture(Gesture g) {
    tt::State&                  t    = s_.tabletop;
    const songcore::InsertType* type = songcore::insert_type(tt::insert_at(host_.project(), t.rig, t.insertAt).type);
    if (!type) {   // taken out, or the song changed
        t.screen = tt::Screen::DESK;
        return;
    }
    const int k = std::min(t.insertKnob, type->knobs - 1);
    switch (g) {
        case Gesture::DPAD_LEFT:  t.insertKnob = step_wrapping(k, -1, type->knobs); break;
        case Gesture::DPAD_RIGHT: t.insertKnob = step_wrapping(k, +1, type->knobs); break;
        case Gesture::A_LEFT:  tabletop_insert_turn(-1, false); break;
        case Gesture::A_RIGHT: tabletop_insert_turn(+1, false); break;
        case Gesture::A_DOWN:  tabletop_insert_turn(-16, false); break;
        case Gesture::A_UP:    tabletop_insert_turn(+16, false); break;
        case Gesture::A_B:     tabletop_insert_turn(0, true); break;
        case Gesture::B:
        case Gesture::R_UP:    t.screen = tt::Screen::DESK; break;
        default:               tabletop_common(g); break;
    }
}

// The knob or the send under the cursor: `by`, or back to its default.
void TabletopController::tabletop_box_turn(int by, bool reset) {
    tt::State& t   = s_.tabletop;
    const int  bus = t.rack;
    if (t.boxRow == 0) {
        const Project& p     = host_.project();
        const int      knob  = std::min(t.boxKnob, tt::box_knobs(p, bus) - 1);
        if (tt::box_eq_band(p, bus, knob) >= 0) {
            tabletop_box_eq(by, reset, /*step=*/false);
            return;
        }
        const int      was   = tt::box_value(p, bus, knob);
        const int      count = tt::box_knob_count(p, bus, knob);
        const int      now   = reset ? tt::box_default(p, bus, knob) : std::clamp(was + by, 0, count - 1);
        if (now == was) return;
        Project& q = host_.edit_project();
        *tt::box_value(q, bus, knob) = now;
        // MVERB's units have their own number of programs.
        const songcore::BusFxType* fx = tt::box_fx(q, bus);
        if (fx && fx->type == songcore::BUS_MVERB && knob == 0) {
            int& prog = *tt::box_value(q, bus, songcore::BUS_MVERB_PROG);
            prog = std::min(prog, songcore::bus_mverb_programs(now) - 1);
        }
        host_.push_globals();
        mark_modified();
        return;
    }
    if (t.sendKnob >= t.rig.count) return;
    const tt::Device& d   = t.rig.device[t.sendKnob];
    const int         was = tt::device_send(host_.project(), d, bus);
    if (was < 0) {
        set_status(s_, "NO SOUND HERE", false);
        return;
    }
    const int now = reset ? 0 : std::clamp(was + by, 0, 255);
    if (now == was) return;
    for (const int id : tt::device_sounds(d)) {
        tt::send_of(host_.edit_project().instruments[static_cast<size_t>(id)], bus) = now;
        host_.push_instrument(id);
    }
    mark_modified();
}

// HI, MID or LOW of the input EQ of REV or DEL, as a strip's. `step`: A on it, the band's next point.
void TabletopController::tabletop_box_eq(int by, bool reset, bool step) {
    tt::State& t    = s_.tabletop;
    const int  bus  = t.rack;
    const int  band = tt::box_eq_band(host_.project(), bus, t.boxKnob);
    if (t.boxRow != 0 || band < 0) return;
    Project&         p    = host_.edit_project();
    const tt::Turned done = tt::turn_eq_refs(p, {tt::box_eq_ref(p, bus)}, band, by, reset, step);
    if (!done.refused.empty()) set_status(s_, done.refused, false);
    if (!done.any()) return;
    host_.push_globals();   // the preset goes with it
    mark_modified();
}

void TabletopController::tabletop_box_gesture(Gesture g) {
    tt::State&     t = s_.tabletop;
    const Project& p = host_.project();
    if (!songcore::bus_exists(p, t.rack)) {
        t.screen = tt::Screen::RACK;
        return;
    }
    const auto move = [&](int by) {
        // Along the screen: box_knob_at is its own inverse.
        const int knobs = tt::box_knobs(p, t.rack);
        if (t.boxRow == 0) {
            const int place = tt::box_knob_place(p, t.rack, std::min(t.boxKnob, knobs - 1));
            t.boxKnob       = tt::box_knob_at(p, t.rack, step_wrapping(place, by, knobs));
        }
        else if (t.rig.count > 0) t.sendKnob = step_wrapping(std::min(t.sendKnob, t.rig.count - 1), by, t.rig.count);
    };
    switch (g) {
        case Gesture::DPAD_LEFT:  move(-1); break;
        case Gesture::DPAD_RIGHT: move(+1); break;
        case Gesture::DPAD_UP:    t.boxRow = 0; break;
        case Gesture::DPAD_DOWN:
            if (t.rig.count > 0) {
                t.boxRow   = 1;
                t.sendKnob = std::min(t.sendKnob, t.rig.count - 1);
            }
            break;
        case Gesture::A:
        case Gesture::A_A:
            if (t.boxRow == 0 && tt::box_is_defeat(p, t.rack, t.boxKnob))   // a button: on, off
                tabletop_box_turn(tt::box_value(p, t.rack, t.boxKnob) ? -1 : 1, false);
            else tabletop_box_eq(0, false, /*step=*/true);
            break;
        case Gesture::A_LEFT:  tabletop_box_turn(-1, false); break;
        case Gesture::A_RIGHT: tabletop_box_turn(+1, false); break;
        case Gesture::A_DOWN:  tabletop_box_turn(-16, false); break;
        case Gesture::A_UP:    tabletop_box_turn(+16, false); break;
        case Gesture::A_B:     tabletop_box_turn(0, true); break;
        case Gesture::R_LEFT:
        case Gesture::R_RIGHT: {
            // The box before or after; REV and DEL are always there, so one is found. RET and DRIVE stay
            // RET and DRIVE, whatever number they have there.
            const bool drive = tt::box_is_drive(p, t.rack, t.boxKnob), ret = tt::box_is_return(p, t.rack, t.boxKnob);
            const int  band = tt::box_eq_band(p, t.rack, t.boxKnob);
            do t.rack = step_wrapping(t.rack, g == Gesture::R_LEFT ? -1 : 1, tt::RACK_SLOTS);
            while (!songcore::bus_exists(p, t.rack));
            t.boxKnob = drive ? tt::box_return(p, t.rack) + 1
                        : ret ? tt::box_return(p, t.rack)
                        : band >= 0 && tt::box_has_eq(t.rack)
                            ? tt::box_return(p, t.rack) + 2 + (tt::EQ_BANDS - 1 - band)
                              : std::min(t.boxKnob, tt::box_return(p, t.rack));
            break;
        }
        case Gesture::R_UP:
        case Gesture::B:      t.screen = tt::Screen::RACK; break;
        case Gesture::R_DOWN: tabletop_open_desk(); break;
        default:              tabletop_common(g); break;
    }
}

}  // namespace pt::ui
