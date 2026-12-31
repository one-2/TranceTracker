// TABLETOP's effect boxes: the rack of the song's send buses, and one box's knobs and sends.

#include "ui/dispatch/dispatch_common.h"

#include "tabletop/boxes.h"

namespace pt::ui {

namespace tt = pt::tabletop;

// From the shelf onto the rack: on the AUX the shelf was opened for, else the first free one.
void InputDispatcher::tabletop_place_box(int type) {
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

void InputDispatcher::tabletop_rack_gesture(Gesture g) {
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
        default:              tabletop_common(g); break;
    }
}

// The knob or the send under the cursor: `by`, or back to its default.
void InputDispatcher::tabletop_box_turn(int by, bool reset) {
    tt::State& t   = s_.tabletop;
    const int  bus = t.rack;
    if (t.boxRow == 0) {
        const Project& p     = host_.project();
        const int      knob  = std::min(t.boxKnob, tt::box_knobs(p, bus) - 1);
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

void InputDispatcher::tabletop_box_gesture(Gesture g) {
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
            const int place = tt::box_knob_at(p, t.rack, std::min(t.boxKnob, knobs - 1));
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
            do t.rack = step_wrapping(t.rack, g == Gesture::R_LEFT ? -1 : 1, tt::RACK_SLOTS);
            while (!songcore::bus_exists(p, t.rack));
            t.boxKnob = drive ? tt::box_return(p, t.rack) + 1
                        : ret ? tt::box_return(p, t.rack)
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
