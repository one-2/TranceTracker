#pragma once

// TABLETOP's letters for the navigation map, and what R+D-PAD reaches from each screen
// (ui/dispatch/layers/tabletop*.cpp). The row in the middle is what R+left and right walk; the letters
// above and below are R+up and R+down.
//
//     .  .  S  .  .      SETTINGS
//     .  .  P  .  .      PROJECT
//     .  X  T  C  .      boxes, table, cables
//     .  .  V  .  .      mixer
//
// On a device: PROJECT, the table, the devices (five of them around this one), the mixer.

#include <algorithm>
#include <string>

#include "tabletop/state.h"
#include "tabletop/boxes.h"
#include "ui/app_state.h"
#include "ui/modules/navigation_map.h"
#include "ui/navigation.h"

namespace pt::ui {

inline MapLetters tabletop_map(const AppState& s) {
    namespace tt = pt::tabletop;
    const tt::State& t = s.tabletop;
    MapLetters       m;

    const auto letter = [](const char* name) { return std::string(1, name[0]); };
    const auto device = [&](int i) { return letter(tt::kind_def(t.rig.device[i].kind).name); };
    // `n` letters across the middle row with the cursor on `at`: five of them, around it.
    const auto walk = [&](int n, int at, const auto& name) {
        const int first = std::clamp(at - 2, 0, std::max(n - NAV_COLUMNS, 0));
        for (int i = first; i < n && i < first + NAV_COLUMNS; ++i) m.cell[NAV_MAIN_ROW][i - first] = name(i);
        m.row = NAV_MAIN_ROW;
        m.col = at - first;
    };
    // Boxes, the table and the cables, with PROJECT and SETTINGS above whichever is under the cursor.
    const auto top = [&](int col, int row) {
        m.cell[NAV_MAIN_ROW][1] = "X";
        m.cell[NAV_MAIN_ROW][2] = "T";
        m.cell[NAV_MAIN_ROW][3] = "C";
        m.cell[0][col]          = "S";
        m.cell[1][col]          = "P";
        m.cell[3][col]          = "V";
        m.row                   = row;
        m.col                   = col;
    };
    const auto column = [](tt::Screen screen) {
        return screen == tt::Screen::RACK ? 1 : screen == tt::Screen::CABLES ? 3 : 2;
    };

    if (t.away) {   // on PROJECT, above the screen that was left
        top(column(t.screen), 1);
        return m;
    }
    // A screen's own letter, and the screen R+up goes to from it.
    const auto name_of = [&](tt::Screen screen) -> std::string {
        switch (screen) {
            case tt::Screen::TABLE:  return "T";
            case tt::Screen::CABLES: return "C";
            case tt::Screen::RACK:   return "X";
            case tt::Screen::DEVICE: return t.device < t.rig.count ? device(t.device) : "T";
            case tt::Screen::SEQ:    return letter(tt::SEQS[t.seq].name);
            case tt::Screen::MACRO:  return std::to_string(t.cursor().macro + 1);
            case tt::Screen::BOX:    return letter(tt::box_name(*s.project, t.rack).c_str());
            case tt::Screen::DESK:   return "V";
            case tt::Screen::INSERT: return "I";
            case tt::Screen::SHELF:  return "+";
        }
        return "";
    };

    switch (t.screen) {
        case tt::Screen::TABLE:
        case tt::Screen::CABLES:
        case tt::Screen::RACK: top(column(t.screen), NAV_MAIN_ROW); return m;
        case tt::Screen::SHELF: walk(1, 0, [&](int) { return name_of(t.screen); }); return m;
        case tt::Screen::DEVICE:
            if (!t.panel()) { top(2, NAV_MAIN_ROW); return m; }
            walk(t.rig.count, t.device, device);
            m.cell[1][m.col] = "T";
            m.cell[0][m.col] = "P";
            break;
        case tt::Screen::SEQ: {
            const int parts = tt::SEQS[t.seq].parts;
            if (parts > 1) walk(parts, t.seqView[t.seq].part, [](int i) { return std::to_string(i + 1); });
            else walk(1, 0, [&](int) { return name_of(t.screen); });
            m.cell[1][m.col] = "T";
            m.cell[0][m.col] = "P";
            break;
        }
        case tt::Screen::MACRO:
            walk(tt::MACROS, t.cursor().macro, [](int i) { return std::to_string(i + 1); });
            m.cell[1][m.col] = device(t.device);
            m.cell[0][m.col] = "T";
            break;
        case tt::Screen::BOX: {
            int buses[tt::RACK_SLOTS], n = 0, at = 0;
            for (int bus = 0; bus < tt::RACK_SLOTS; ++bus) {
                if (!songcore::bus_exists(*s.project, bus)) continue;
                if (bus == t.rack) at = n;
                buses[n++] = bus;
            }
            walk(n, at, [&](int i) { return letter(tt::box_name(*s.project, buses[i]).c_str()); });
            m.cell[1][m.col] = "X";
            m.cell[0][m.col] = "P";
            break;
        }
        case tt::Screen::INSERT:   // R+up: the mixer; no R+down
            walk(1, 0, [&](int) { return name_of(t.screen); });
            m.cell[1][m.col] = "V";
            m.cell[0][m.col] = name_of(t.deskFrom);
            return m;
        case tt::Screen::DESK:   // R+up: the screen the mixer was opened from; no R+down
            walk(1, 0, [&](int) { return name_of(t.screen); });
            m.cell[1][m.col] = name_of(t.deskFrom);
            if (t.deskFrom == tt::Screen::DEVICE || t.deskFrom == tt::Screen::SEQ) m.cell[0][m.col] = "T";
            else if (t.deskFrom == tt::Screen::BOX) m.cell[0][m.col] = "X";
            else if (t.deskFrom == tt::Screen::MACRO) m.cell[0][m.col] = device(t.device);
            else if (t.deskFrom != tt::Screen::SHELF) m.cell[0][m.col] = "P";
            return m;
    }
    m.cell[3][m.col] = "V";
    return m;
}

}  // namespace pt::ui
