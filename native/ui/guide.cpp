#include "ui/guide.h"

#include <array>
#include <cstring>
#include <iterator>

#include "ui/app_state.h"
#include "ui/canvas.h"
#include "ui/clipboard.h"
#include "ui/help_text.h"
#include "ui/helpers.h"
#include "ui/navigation.h"
#include "ui/overlays.h"
#include "ui/song_pointer.h"
#include "ui/value_hint.h"

namespace pt::ui {

namespace {

using Lines = std::array<std::string, 2>;

Lines lines_of(const char* const pair[2]) { return {pair[0], pair[1]}; }

bool starts_with(const char* line, const char* prefix) {
    return std::strncmp(line, prefix, std::strlen(prefix)) == 0;
}

// "R+→ opens this chain": a control that only moves between screens. The R page lists those itself.
bool moves_between_screens(const char* line) {
    return starts_with(line, "R+") && detail::help_arrow_at(line + 2);
}

// Adds to `out` the controls of `e` that open with `chord` ("B+"), until it holds `limit`.
// `moves`: those that only move between screens too.
void add_chord_lines(Lines& out, size_t& count, size_t limit, const HelpEntry& e, const char* chord,
                     bool moves) {
    for (const char* key : e.keys) {
        if (count >= limit) return;
        if (key == nullptr || !starts_with(key, chord) || (!moves && moves_between_screens(key))) continue;
        if (count > 0 && out[0] == key) continue;   // the cell and its screen may say the same
        out[count++] = key;
    }
}

// The cell's own, then its screen's.
Lines chord_lines(const HelpEntry& cell, const HelpEntry& screen, const char* chord, size_t limit = 2,
                  bool moves = false) {
    Lines  out;
    size_t count = 0;
    add_chord_lines(out, count, limit, cell, chord, moves);
    add_chord_lines(out, count, limit, screen, chord, moves);
    return out;
}

// `button`'s chords, else what it does alone ("B back"). False, `keys` untouched, when neither is listed.
bool button_lines(Lines& keys, const HelpEntry& cell, const HelpEntry& screen, const char* chord,
                  const char* alone) {
    for (const char* prefix : {chord, alone}) {
        const Lines found = chord_lines(cell, screen, prefix);
        if (!found[0].empty()) {
            keys = found;
            return true;
        }
    }
    return false;
}

// Four of these fit on a line with their arrows.
const char* short_screen_name(ScreenType screen) {
    switch (screen) {
        case ScreenType::INSTRUMENT: return "INST";
        case ScreenType::INST_POOL:  return "POOL";
        default:                     return screen_label(screen);
    }
}

// The popups with no help entries for their buttons. `title` and `keys` are left alone elsewhere.
void popup_lines(const AppState& s, const HelpEntry& cell, std::string& title, Lines& keys) {
    const OverlayRow* top = top_overlay(s);
    if (top == nullptr) return;
    switch (top->id) {
        case Overlay::TAKE:
            title = s.take.recorded ? "RECORDED" : "RENDERED";
            keys  = lines_of(s.take.converting ? GUIDE_TAKE_BUSY : GUIDE_TAKE);
            break;
        case Overlay::RENDER_DIALOG:
            title = "RENDER";
            keys  = lines_of(s.aHeld ? GUIDE_RENDER_A : s.rHeld ? GUIDE_RENDER_R : GUIDE_RENDER);
            break;
        case Overlay::FX_HELPER:
            title = "FX COMMAND";
            keys  = lines_of(GUIDE_PICK);
            break;
        case Overlay::MAP_PICKER:
            title = "DESTINATION";
            keys  = lines_of(GUIDE_PICK);
            break;
        case Overlay::STRETCH:
            // The sample editor's own lines do not work under the box: the cell's, else the box's.
            title = cell.line1;
            if (s.selectHeld)
                keys = lines_of(GUIDE_SELECT);
            else if (!(s.aHeld && button_lines(keys, cell, help_entry(HelpTopic::NONE), "A+", "A ")))
                keys = lines_of(GUIDE_STRETCH);
            break;
        default: break;
    }
}

// Where R+D-PAD goes from here: "←CHAIN →INST ↑GROOVE ↓MIXER". A direction that leads nowhere is left
// out; empty on a popup and under a layer, where none does. Asked of the functions that move.
std::string screen_moves(const AppState& s) {
    if (top_overlay(s) != nullptr) return {};
    // Above TABLETOP, the moves are its map's (dispatch/chords.cpp).
    if (s.tabletop.away && s.currentScreen == ScreenType::PROJECT) return "↑SETTINGS ↓TABLETOP";
    if (s.tabletop.away && s.currentScreen == ScreenType::SETTINGS) return "↓PROJECT";
    NavState from = nav_state_of(s);
    // BOOM's panel is off the grid: R+D-PAD leaves it as from INSTRUMENT, where it was opened.
    if (from.currentScreen == ScreenType::BOOM) from.currentScreen = ScreenType::INSTRUMENT;
    const struct {
        const char* arrow;
        NavResult   to;
        bool        gated;   // NAV = SONG lets R+RIGHT in only through a filled cell
    } moves[] = {
        {"←", navigate_left(from), false},
        {"→", navigate_right(from), true},
        {"↑", navigate_up(from), false},
        {"↓", navigate_down(from), false},
    };
    std::string out;
    for (const auto& m : moves) {
        if (m.to.screen == from.currentScreen) continue;
        if (!out.empty()) out += ' ';
        out += m.arrow;
        if (m.gated && !song_relative_entry_allowed(s, m.to.screen))
            out += m.to.screen == ScreenType::CHAIN ? "no chain" : "no phrase";
        else
            out += short_screen_name(m.to.screen);
    }
    return out;
}

// "2x3 from PHRASE": what L+A would paste, and the screen it was copied on.
std::string clipboard_words(const Clipboard* clip) {
    if (clip == nullptr || !clip->has_data()) return "Empty";
    const char* from = "";
    switch (clip->type()) {
        case ClipboardType::PHRASE_STEPS: from = "PHRASE"; break;
        case ClipboardType::CHAIN_ROWS:   from = "CHAIN";  break;
        case ClipboardType::SONG_CELLS:   from = "SONG";   break;
        case ClipboardType::TABLE_ROWS:   from = "TABLE";  break;
        case ClipboardType::PARAM_SLOTS:  from = "PARAM";  break;
    }
    return std::to_string(clip->width()) + "x" + std::to_string(clip->height()) + " from " + from;
}

const GuideScreenLines* l_lines_for(HelpTopic screen) {
    for (const GuideScreenLines& row : GUIDE_L)
        if (row.screen == screen) return &row;
    return nullptr;
}

}  // namespace

bool guide_held(const AppState& s) {
    if (s.tabletop.open && s.tabletop.manual >= 0) return false;   // the manual prints its buttons
    const OverlayRow* top = top_overlay(s);
    // These popups name a held button here; the others print their buttons themselves.
    if (top != nullptr) {
        switch (top->id) {
            case Overlay::THEME:
            case Overlay::EQ:
            case Overlay::SEND:
            case Overlay::ARP:
            case Overlay::TAKE:
            case Overlay::RENDER_DIALOG:
            case Overlay::STRETCH:
            case Overlay::FX_HELPER:
            case Overlay::MAP_PICKER:
            case Overlay::TABLETOP: break;
            default: return false;
        }
    }
    if (top == nullptr && s.currentScreen == ScreenType::FILE_BROWSER) {
        const BrowserMode mode = s.fileBrowser.mode;
        if (mode == BrowserMode::DELETE || mode == BrowserMode::SET_HOME || mode == BrowserMode::FORGET_ROOT)
            return false;
        return s.lHeld || s.rHeld;
    }
    return s.aHeld || s.bHeld || s.lHeld || s.rHeld || s.selectHeld || s.startHeld;
}

bool guide_up(const AppState& s) {
    if (s.tabletop.open && s.tabletop.manual >= 0) return false;
    return s.theme.visualizerType == VisualizerType::GUIDE || guide_held(s);
}

GuideLines guide_lines(const Canvas& c, const AppState& s) {
    const HelpTopic  screenTopic = help_screen(s);
    const HelpEntry& cell        = help_entry(help_topic(s));
    const HelpEntry& screen      = help_entry(screenTopic);
    // LIVE changes what START does on SONG, and nowhere else.
    const bool live = s.liveMode && s.currentScreen == ScreenType::SONG && top_overlay(s) == nullptr;

    // Nothing held: how to fill an empty cell, else the two controls the entry puts first.
    std::string title = live ? GUIDE_LIVE_TITLE : cell.line1;
    Lines       keys;
    if (live) {
        keys = lines_of(GUIDE_LIVE);
    } else {
        const bool         empty = s.cellUnderCursor && s.cellUnderCursor().capabilities.isEmpty;
        const char* const* idle  = empty && cell.guideEmpty[0] != nullptr ? cell.guideEmpty
                                   : cell.guide[0] != nullptr              ? cell.guide
                                                                           : cell.keys;
        keys = {idle[0] != nullptr ? idle[0] : "", idle[1] != nullptr ? idle[1] : ""};
    }

    const ValueHint hint = held_value_hint(c, s);
    if (s.selection.active) {
        const SelectionBounds b = s.selection.bounds();
        title = "SELECTION: " + std::to_string(b.width()) + "x" + std::to_string(b.height());
        keys  = lines_of(GUIDE_SELECTION);
    } else if (s.lHeld && s.rHeld) {
        // L+R clears one thing at a time; a screen with nothing to clear says nothing new.
        const Lines both = chord_lines(cell, screen, "L+R");
        if (!both[0].empty()) keys = both;
    } else if (s.rHeld) {
        const std::string moves = screen_moves(s);
        // Where no screen is next door, R+D-PAD does something else (folder up, zoom): say that. Under
        // a popup it does nothing.
        // TABLETOP's and ARP's own R+arrows move between panels and phrases, so they count there too.
        const Lines chord = chord_lines(cell, screen, "R+", moves.empty() ? 2 : 1,
                                        moves.empty() && (top_overlay(s) == nullptr || s.tabletop.open || s.arp.isOpen));
        if (!moves.empty()) {
            title = GUIDE_R_TITLE;
            keys  = {moves, live ? GUIDE_LIVE_R : chord[0]};
        } else if (!chord[0].empty()) {
            keys = chord;
        } else if (top_overlay(s) == nullptr) {
            keys = lines_of(GUIDE_R_NOWHERE);
        }
    } else if (s.lHeld) {
        const GuideScreenLines* row = l_lines_for(screenTopic);
        if (row == nullptr) {
            const Lines chord = chord_lines(cell, screen, "L+");
            keys = chord[0].empty() ? lines_of(GUIDE_L_ELSEWHERE) : chord;
        } else {
            if (row->clipboard) title = "CLIPBOARD: " + clipboard_words(s.clipboard);
            keys = lines_of(live ? GUIDE_LIVE_L : row->line);
        }
    } else if (s.selectHeld) {
        if (!button_lines(keys, cell, screen, "SELECT+", "SELECT ")) keys = lines_of(GUIDE_SELECT);
    } else if (s.bHeld) {
        button_lines(keys, cell, screen, "B+", "B ");
    } else if (!hint.head.empty()) {
        keys = {hint.head, hint.detail};
    } else if (s.aHeld) {
        button_lines(keys, cell, screen, "A+", "A ");
    } else if (s.startHeld && !live) {   // LIVE's own lines are START's already
        // The screen's only: a cell's START line can be its keyboard's ("START apply").
        const Lines start = chord_lines(help_entry(HelpTopic::NONE), screen, "START ");
        if (!start[0].empty()) keys = start;
    }

    popup_lines(s, cell, title, keys);

    const Theme& t = s.theme;
    GuideLines   g;
    g.line[0] = s.statusMessage.empty()
                    ? GuideLines::Line{title, t.textTitle}
                    : GuideLines::Line{status_text(c, s.statusMessage, s.statusNameAt),
                                       s.statusSuccess ? t.vizWave : Argb{0xFFFF0000}};
    g.line[1] = {keys[0], t.textValue, t.vizWave};
    g.line[2] = {keys[1], t.textValue, t.vizWave};
    for (GuideLines::Line& line : g.line) line.text = Canvas::clip_text(line.text, HELP_MAX_CHARS);
    return g;
}

}  // namespace pt::ui
