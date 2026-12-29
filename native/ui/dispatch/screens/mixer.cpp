// MIXER and EFFECTS: their buttons. Their MUTE and SOLO chords are shared with SONG (dispatch/chords.cpp).

#include "ui/dispatch/dispatch_common.h"

#include "ui/fx_preset_bank.h"
#include "ui/fx_preset_io.h"     // .ptr / .ptd
#include "ui/mixer_cell_layout.h"

#include <algorithm>
#include <string>

namespace pt::ui {

// A opens the EQ editor from the master EQ cell and the send editor from the two returns, on the
// release; nothing else here answers a bare A.
GestureResult InputDispatcher::mixer_screen(Gesture g) {
    switch (g) {
        case Gesture::A:
            open_sub_screen_at_cursor(/*peek=*/false);
            return GestureResult::TAKEN;
        default:
            return GestureResult::PASS;
    }
}

GestureResult InputDispatcher::effects_screen(Gesture g) {
    switch (g) {
        // A preset line's SAVE and LOAD; an input EQ cell and TIME answer on the release.
        case Gesture::A:
            if (!effects_preset_action(s_.effectsCursorRow)) open_sub_screen_at_cursor(/*peek=*/false);
            return GestureResult::TAKEN;

        default:
            return GestureResult::PASS;
    }
}

// ─── EFFECTS: a preset line's SAVE and LOAD ──────────────────────────────────────────────────────

bool InputDispatcher::effects_preset_action(int row) {
    // LOAD starts at the built-in folder (config.json has no key for either).
    switch (row) {
        case EffectModule::ROW_REV_SAVE:
            preset_open_save(PresetRow::REVERB);
            return true;
        case EffectModule::ROW_REV_LOAD:
            open_file_browser(AppState::BrowserPurpose::LOAD_REVERB, fs_.reverbs_directory(),
                              {REVERB_FILE_EXT});
            return true;
        case EffectModule::ROW_DLY_SAVE:
            preset_open_save(PresetRow::DELAY);
            return true;
        case EffectModule::ROW_DLY_LOAD:
            open_file_browser(AppState::BrowserPurpose::LOAD_DELAY, fs_.delays_directory(),
                              {DELAY_FILE_EXT});
            return true;
        default:
            return false;
    }
}

bool InputDispatcher::effects_release_action(int row, bool peek) {
    const songcore::Project& p = host_.project();
    // An optional bus's cells: REMOVE asks first; TIME and INP EQ answer as REV's and DEL's do.
    if (effects_is_bus_row(row)) {
        const int bus = effects_row_bus(row), field = effects_row_field(row);
        if (bus < songcore::BUS_EXTRA_FIRST || !songcore::bus_exists(p, bus)) return false;
        const songcore::BusSlot& slot = p.fxSlots[static_cast<size_t>(bus)];
        if (field == EFFECTS_FIELD_REMOVE) {
            if (!peek) {
                s_.confirm.open(ConfirmDialogState::Kind::REMOVE_BUS);
                s_.confirm.step = bus;
            }
            return true;
        }
        if (field == EffectModule::ROW_DLY_TIME) {
            if (!peek) {
                songcore::DelayCells& d = host_.edit_project().fxSlots[static_cast<size_t>(bus)].delay;
                d.sync = !d.sync;
                if (d.sync) d.time = std::min(std::max(d.time, 0), 11);
                mark_modified();
            }
            return true;
        }
        if (field == EffectModule::ROW_REV_EQ || field == EffectModule::ROW_DLY_EQ) {
            if (!peek) open_eq_editor(std::max(0, slot.inputEq), EqCallerContext::bus_in(bus));
            return true;
        }
        return false;
    }
    // TIME toggles free ↔ synced; the value is re-clamped into the 12 note lengths on the way in.
    if (row == EffectModule::ROW_DLY_TIME) {
        if (!peek) {
            songcore::Project& e = host_.edit_project();
            e.delay.sync = !e.delay.sync;
            if (e.delay.sync) e.delay.time = std::min(std::max(e.delay.time, 0), 11);
            mark_modified();
        }
        return true;
    }
    // ⚠️ An unassigned EQ is −1 (bypass), which is not a slot; the editor opens on slot 0.
    if (row == EffectModule::ROW_REV_EQ) {
        if (!peek) open_eq_editor(std::max(0, p.reverbInputEq), EqCallerContext::reverb_in());
        return true;
    }
    if (row == EffectModule::ROW_DLY_EQ) {
        if (!peek) open_eq_editor(std::max(0, p.delayInputEq), EqCallerContext::delay_in());
        return true;
    }
    return false;
}

bool InputDispatcher::save_reverb_preset_as(const std::string& dir, const std::string& typed_text) {
    // Sanitized filename, raw name in the file and on the row; empty falls back to the shown name, then
    // "REVERB" (never the dotfile .ptr).
    const std::string shown = reverb_preset_display_name(host_.project());
    const std::string want  = !typed_text.empty() ? typed_text : !shown.empty() ? shown : "REVERB";
    const std::string safe  = safe_name(want);

    // The row adopts the name it was saved under — the only thing on screen naming the file.
    if (host_.project().reverbPreset != want) {
        host_.edit_project().reverbPreset = want;
        mark_modified();
    }

    const bool ok = save_reverb_file(fs_, dir + "/" + safe + ".ptr", reverb_cells_of(host_.project()));
    set_status(s_, ok ? "REVERB SAVED" : "SAVE FAILED", ok);
    return ok;
}

bool InputDispatcher::save_delay_preset_as(const std::string& dir, const std::string& typed_text) {
    // As the reverb's.
    const std::string shown = delay_preset_display_name(host_.project());
    const std::string want  = !typed_text.empty() ? typed_text : !shown.empty() ? shown : "DELAY";
    const std::string safe  = safe_name(want);

    if (host_.project().delayPreset != want) {
        host_.edit_project().delayPreset = want;
        mark_modified();
    }

    const bool ok = save_delay_file(fs_, dir + "/" + safe + ".ptd", delay_cells_of(host_.project()));
    set_status(s_, ok ? "DELAY SAVED" : "SAVE FAILED", ok);
    return ok;
}

// ─── The optional buses: add and remove ─────────────────────────────────────────────────────────

void InputDispatcher::ask_add_bus(int bus) {
    s_.confirm.open(ConfirmDialogState::Kind::ADD_BUS, ConfirmDialogState::BUS_REVERB_CHOICE);
    s_.confirm.step = bus;
    s_.confirm.budgetFree =
        s_.caps.busBudget - songcore::bus_budget_used(*s_.project, s_.caps.busBudget);
}

void InputDispatcher::add_bus(int bus, int type) {
    if (bus < songcore::BUS_EXTRA_FIRST || bus >= songcore::BUS_COUNT) return;
    songcore::Project& p = host_.edit_project();
    songcore::init_bus(p, bus, type);
    mark_modified();
}

void InputDispatcher::remove_bus(int bus) {
    songcore::Project& p = host_.edit_project();
    songcore::remove_bus(p, bus);
    mark_modified();
    host_.push_params();   // the instruments' sends into it, as well as the globals
    close_send_editor();
    // Neither cursor may stand on a cell that is gone.
    if (s_.currentScreen == ScreenType::MIXER && s_.mixerMasterRow == 1 &&
        !mixer_cell_exists(1, s_.mixerCursorColumn, &p))
        s_.mixerCursorColumn = mixer_add_column(p);
    if (effects_section_of(effects_lines(&p), s_.effectsCursorRow) < 0)
        s_.effectsCursorRow = EffectModule::ROW_MASTER_TYPE;
}

// ─── The cursor and the edit ─────────────────────────────────────────────────────────────────────

CursorContext InputDispatcher::mixer_context() const {
    const Project& p = *s_.project;
    MixerState ms{p};
    ms.cursorColumn   = s_.mixerCursorColumn;
    ms.mixerMasterRow = s_.mixerMasterRow;
    return mixer_.cursor_context(ms);
}

// MIXER and EFFECTS take the whole PROJECT: their fields are scattered across it.
bool InputDispatcher::mixer_edit(const InputAction& action) {
    Project& p = host_.edit_project();
    return mixer_.handle_input(p, s_.mixerMasterRow, s_.mixerCursorColumn, action).modified;
}

songcore::MapTarget InputDispatcher::mixer_knob() const {
    const Project& p = *s_.project;
    MixerState ms{p};
    ms.cursorColumn   = s_.mixerCursorColumn;
    ms.mixerMasterRow = s_.mixerMasterRow;
    return mixer_.map_target(ms);
}

CursorContext InputDispatcher::effects_context() const {
    const Project& p = *s_.project;
    EffectState es{p};
    es.cursorRow  = s_.effectsCursorRow;
    es.instrument = s_.currentInstrument;
    es.reverb    = s_.presetRows[static_cast<size_t>(PresetRow::REVERB)];
    es.delay     = s_.presetRows[static_cast<size_t>(PresetRow::DELAY)];
    return effects_.cursor_context(es);
}

bool InputDispatcher::effects_edit(const InputAction& action) {
    Project& p = host_.edit_project();
    const EffectInputResult r =
        effects_.handle_input(p, s_.effectsCursorRow, action, s_.currentInstrument);
    if (r.instrument >= 0) host_.push_instrument(r.instrument);
    if (r.presetRow != PresetRow::NONE) return preset_step(r.presetRow, r.presetIndex);
    return r.modified;
}

songcore::MapTarget InputDispatcher::effects_knob() const {
    const Project& p = *s_.project;
    EffectState es{p};
    es.cursorRow = s_.effectsCursorRow;
    return effects_.map_target(es);
}

}  // namespace pt::ui
