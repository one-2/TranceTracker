#include "ui/modules/midi_feel_editor.h"

#include <algorithm>
#include <cstdio>

#include "songcore/feel_measure.h"   // FEEL_MEASURE_BARS
#include "ui/helpers.h"

namespace pt::ui {

using songcore::FeelDevice;
using songcore::MidiFeel;

namespace {

constexpr int INST_X = 84, NAME_X = 126, RESPONSE_X = 240, MEAN_X = 320, SPREAD_X = 402;
constexpr int NAME_CHARS = 6;
constexpr int JACK_X     = 12;   // the OUT socket's square
constexpr int PLUG       = 10;   // a plug's side

std::string ms1(double ms) {
    char b[16];
    std::snprintf(b, sizeof b, "%.1f", ms);
    return b;
}

bool is_external(const songcore::Project& p, int instrument) {
    return p.instruments[static_cast<size_t>(instrument)].instrumentType ==
           songcore::InstrumentType::EXTERNAL;
}

bool patched(const MidiFeel& f, int instrument, int except) {
    for (size_t i = 0; i < f.devices.size(); ++i)
        if (static_cast<int>(i) != except && f.devices[i].instrument == instrument) return true;
    return false;
}

}  // namespace

std::vector<FeelRow> feel_rows(const MidiFeel& f) {
    std::vector<FeelRow> rows{{FeelRow::Kind::SETTINGS}, {FeelRow::Kind::TIMES}};
    for (int out = 0; out < songcore::FEEL_OUTPUTS; ++out) {
        rows.push_back({FeelRow::Kind::OUTPUT, out, -1});
        for (size_t d = 0; d < f.devices.size(); ++d)
            if (f.devices[d].output == out) rows.push_back({FeelRow::Kind::DEVICE, out, static_cast<int>(d)});
    }
    if (static_cast<int>(f.devices.size()) < songcore::FEEL_DEVICES) rows.push_back({FeelRow::Kind::ADD});
    return rows;
}

int feel_max_column(const FeelRow& row) {
    switch (row.kind) {
        case FeelRow::Kind::SETTINGS: return 3;
        case FeelRow::Kind::TIMES:    return 2;
        case FeelRow::Kind::DEVICE:   return 3;
        case FeelRow::Kind::OUTPUT:
        case FeelRow::Kind::ADD:      break;
    }
    return 1;
}

int feel_row_of_device(const MidiFeel& f, int device) {
    const std::vector<FeelRow> rows = feel_rows(f);
    for (size_t i = 0; i < rows.size(); ++i)
        if (rows[i].kind == FeelRow::Kind::DEVICE && rows[i].device == device) return static_cast<int>(i);
    return 0;
}

// The devices stay sorted by socket, so a step is a swap with a neighbour or a change of socket.
int feel_step_device(MidiFeel& f, int device, int delta) {
    const int n = static_cast<int>(f.devices.size());
    if (device < 0 || device >= n || delta == 0) return device;
    FeelDevice& d     = f.devices[static_cast<size_t>(device)];
    const int   other = device + (delta > 0 ? 1 : -1);
    if (other >= 0 && other < n && f.devices[static_cast<size_t>(other)].output == d.output) {
        std::swap(d, f.devices[static_cast<size_t>(other)]);
        return other;
    }
    const int out = d.output + (delta > 0 ? 1 : -1);
    if (out >= 0 && out < songcore::FEEL_OUTPUTS) d.output = out;
    return device;
}

int feel_add_device(songcore::Project& p, int preferred) {
    MidiFeel& f = p.midiFeel;
    if (static_cast<int>(f.devices.size()) >= songcore::FEEL_DEVICES) return -1;
    int instrument = preferred;
    if (instrument < 0 || instrument >= songcore::POOL_INSTRUMENTS || patched(f, instrument, -1) ||
        is_external(p, instrument)) {
        instrument = 0;
        while (patched(f, instrument, -1) || is_external(p, instrument)) {
            if (++instrument >= songcore::POOL_INSTRUMENTS) return -1;
        }
    }
    FeelDevice d;
    d.instrument = instrument;
    d.output     = f.devices.empty() ? 0 : f.devices.back().output;
    f.devices.push_back(d);
    return static_cast<int>(f.devices.size()) - 1;
}

// ─── Draw ────────────────────────────────────────────────────────────────────────────────────────

void MidiFeelModule::draw(Canvas& c, int x, int y, const MidiFeelState& s) const {
    const Theme&             t = s.theme;
    const songcore::Project& p = s.project;
    const MidiFeel&          f = p.midiFeel;

    c.fill_rect(x, y, WIDTH, HEIGHT, t.background);
    c.label("MIDI FEEL", x + 10, y + TEXT_PADDING, t.textTitle);
    c.label("TIMES IN MS", x + 300, y + TEXT_PADDING, t.textEmpty);

    const auto on = [&](int row, int column) { return s.cursorRow == row && s.cursorColumn == column; };
    const auto setting = [&](int row, int column, int px, int py, const char* name, int valueX,
                             const std::string& value) {
        draw_cell_label(c, name, x + px, y + py + TEXT_PADDING, on(row, column), t);
        draw_cursor_cell(c, c.cased(value), x + valueX, y + py + TEXT_PADDING, on(row, column),
                         t.textValue, t);
    };
    setting(0, FEEL_COL_ON, 10, SETTINGS_Y, "FEEL", 100, f.on ? "ON" : "OFF");
    setting(0, FEEL_COL_RUNNING, 180, SETTINGS_Y, "RUN STAT", 326, f.runningStatus ? "ON" : "OFF");
    setting(0, FEEL_COL_SEED, 388, SETTINGS_Y, "SEED", 466, hex2(f.seed));
    char thru[16];
    std::snprintf(thru, sizeof thru, "%d.%03d", f.thru / 1000, f.thru % 1000);
    setting(1, FEEL_COL_JITTER, 10, TIMES_Y, "JITTER", 130, ms1(f.jitter / 10.0));
    setting(1, FEEL_COL_THRU, 240, TIMES_Y, "THRU", 326, thru);

    const int headingY = y + HEADING_Y + TEXT_PADDING;
    c.label("OUT", x + 10, headingY, t.textParam);
    c.label("INSTR", x + INST_X, headingY, t.textParam);
    c.label("RESP", x + RESPONSE_X, headingY, t.textParam);
    c.label("MEAN", x + MEAN_X, headingY, t.textParam);
    c.label("SPRD", x + SPREAD_X, headingY, t.textParam);

    const std::vector<FeelRow> rows = feel_rows(f);
    // Where the cable stands on the socket being drawn: the plug before, or the socket itself.
    int fromX = 0, fromY = 0, place = 0;
    for (size_t i = FEEL_LIST_FIRST; i < rows.size(); ++i) {
        const FeelRow& r     = rows[i];
        const int      rowY  = y + LIST_Y + static_cast<int>(i - FEEL_LIST_FIRST) * ROW_HEIGHT;
        const int      midY  = rowY + ROW_HEIGHT / 2;
        const int      textY = rowY + TEXT_PADDING;
        const int      row   = static_cast<int>(i);

        if (r.kind == FeelRow::Kind::OUTPUT) {
            const bool box = f.parallel[static_cast<size_t>(r.output)];
            c.fill_rect(x + JACK_X, midY - PLUG / 2, PLUG, PLUG, t.textTitle);
            const std::string letter(1, static_cast<char>('A' + r.output));
            draw_cell_label(c, letter, x + 30, textY, s.cursorRow == row, t);
            draw_cursor_cell(c, c.cased(box ? "PARALLEL" : "SERIES"), x + MODE_X, textY, on(row, 1),
                             t.textValue, t);
            fromX = x + JACK_X + PLUG / 2 - 1;
            fromY = midY + PLUG / 2;
            place = 0;
            continue;
        }
        if (r.kind == FeelRow::Kind::ADD) {
            draw_cursor_cell(c, c.cased("A: ADD INSTRUMENT"), x + INST_X, textY, on(row, 1),
                             t.textParam, t);
            continue;
        }

        const FeelDevice& d    = f.devices[static_cast<size_t>(r.device)];
        const bool        held = s.held == r.device;
        const bool        box  = f.parallel[static_cast<size_t>(r.output)];
        if (held) c.fill_rect(x + 2, rowY, SPREAD_X + 80, ROW_HEIGHT, t.rowEvery4th);

        // The cable: down from where it came, then across to this plug.
        const int  plugX = x + (box ? 62 : 30 + 5 * place);
        const Argb wire  = held ? t.rowCursor : t.textParam;
        c.fill_rect(fromX, fromY, 2, midY - fromY + 1, wire);
        c.fill_rect(fromX, midY, plugX - fromX, 2, wire);
        const int plug = held ? PLUG + 4 : PLUG;
        c.fill_rect(plugX, midY - plug / 2, plug, plug, held || on(row, FEEL_COL_PLUG) ? t.rowCursor : t.textValue);
        if (on(row, FEEL_COL_PLUG)) c.stroke_rect(plugX - 3, midY - plug / 2 - 3, plug + 6, plug + 6, t.textTitle);
        if (!box) {
            fromX = plugX + PLUG / 2 - 1;
            fromY = midY + PLUG / 2;
        }
        ++place;

        const songcore::Instrument& ins = p.instruments[static_cast<size_t>(d.instrument)];
        draw_cursor_cell(c, hex2(d.instrument), x + INST_X, textY, on(row, FEEL_COL_INST), t.textValue, t);
        c.text(c.fit_text(ins.name, NAME_CHARS, s.cursorRow == row), x + NAME_X, textY, t.textValue);
        draw_cursor_cell(c, ms1(d.response / 10.0), x + RESPONSE_X, textY, on(row, FEEL_COL_RESPONSE),
                         t.textValue, t);
        const songcore::FeelStat& st = s.stats[static_cast<size_t>(r.device)];
        c.text(st.n > 0 ? ms1(st.mean()) : "--", x + MEAN_X, textY, t.textTitle);
        c.text(st.n > 0 ? ms1(st.spread()) : "--", x + SPREAD_X, textY, t.textTitle);
    }

    // ── The footer ───────────────────────────────────────────────────────────────────────────────
    c.label(midi_feel_footer(s), x + 10, y + FOOTER_Y, t.textEmpty);
}

// ─── The footer ──────────────────────────────────────────────────────────────────────────────────
std::string midi_feel_footer(const MidiFeelState& s) {
    const songcore::Project& p = s.project;
    const songcore::MidiFeel& f = p.midiFeel;
    const std::vector<FeelRow> rows = feel_rows(f);
    const FeelRow at = s.cursorRow >= 0 && s.cursorRow < static_cast<int>(rows.size())
                           ? rows[static_cast<size_t>(s.cursorRow)]
                           : FeelRow{};
    std::string footer;
    if (s.held >= 0)                        footer = "A DROP, B PUT BACK";
    else if (at.kind == FeelRow::Kind::DEVICE && s.cursorColumn == FEEL_COL_PLUG)
                                            footer = "A TAKE THE CABLE";
    else if (!f.on)                         footer = p.humanise > 0 ? "FEEL OFF: HUMANISE STILL ON" : "FEEL OFF: NOTES ON TIME";
    else if (at.kind == FeelRow::Kind::DEVICE &&
             is_external(p, f.devices[static_cast<size_t>(at.device)].instrument))
                                            footer = p.humanise > 0 ? "EXTERNAL: ONLY HUMANISE" : "EXTERNAL: NOT DELAYED";
    else if (at.kind == FeelRow::Kind::DEVICE && s.stats[static_cast<size_t>(at.device)].n > 0) {
        const songcore::FeelStat& st = s.stats[static_cast<size_t>(at.device)];
        footer = std::to_string(st.n) + " NOTES, " + ms1(st.minMs) + " TO " + ms1(st.maxMs) + " MS";
    } else {
        footer = std::to_string(songcore::FEEL_MEASURE_BARS) + " BARS FROM SONG ROW " + hex2(s.startRow);
    }
    return footer;
}

// ─── Cursor ──────────────────────────────────────────────────────────────────────────────────────

CursorContext MidiFeelModule::cursor_context(const MidiFeelState& s) const {
    const MidiFeel&            f    = s.project.midiFeel;
    const std::vector<FeelRow> rows = feel_rows(f);
    if (s.held >= 0 || s.cursorRow < 0 || s.cursorRow >= static_cast<int>(rows.size())) return cc::read_only();
    const FeelRow& r = rows[static_cast<size_t>(s.cursorRow)];

    const auto number = [](int value, int max, int large) {
        CursorContext c = cc::hex_byte(value, 0, max);
        c.largeStep = large;
        return c;
    };
    switch (r.kind) {
        case FeelRow::Kind::SETTINGS:
            if (s.cursorColumn == FEEL_COL_ON)      return cc::toggle_binary(f.on);
            if (s.cursorColumn == FEEL_COL_RUNNING) return cc::toggle_binary(f.runningStatus);
            return number(f.seed, 255, 16);
        case FeelRow::Kind::TIMES:
            if (s.cursorColumn == FEEL_COL_JITTER) return number(f.jitter, songcore::FEEL_JITTER_MAX, 10);
            return number(f.thru, songcore::FEEL_THRU_MAX, 100);
        case FeelRow::Kind::OUTPUT:
            return cc::toggle_binary(f.parallel[static_cast<size_t>(r.output)]);
        case FeelRow::Kind::DEVICE: {
            const FeelDevice& d = f.devices[static_cast<size_t>(r.device)];
            if (s.cursorColumn == FEEL_COL_RESPONSE) return number(d.response, songcore::FEEL_RESPONSE_MAX, 10);
            if (s.cursorColumn == FEEL_COL_INST) {
                CursorContext c = number(d.instrument, songcore::POOL_INSTRUMENTS - 1, 16);
                c.capabilities.canDelete = true;   // A+B takes the box out
                return c;
            }
            return cc::read_only();   // the plug: A is the dispatcher's
        }
        case FeelRow::Kind::ADD:
            break;
    }
    return cc::read_only();
}

// ─── Input ───────────────────────────────────────────────────────────────────────────────────────

MidiFeelInputResult MidiFeelModule::handle_input(songcore::Project& project, int cursor_row,
                                                 int cursor_column, const InputAction& action) const {
    MidiFeelInputResult        res;
    MidiFeel&                  f    = project.midiFeel;
    const std::vector<FeelRow> rows = feel_rows(f);
    if (cursor_row < 0 || cursor_row >= static_cast<int>(rows.size())) return res;
    const FeelRow& r = rows[static_cast<size_t>(cursor_row)];

    if (action.type == ActionType::DELETE) {
        if (r.kind == FeelRow::Kind::DEVICE && cursor_column == FEEL_COL_INST) {
            f.devices.erase(f.devices.begin() + r.device);
            res.modified = res.rowsChanged = true;
        }
        return res;
    }
    if (action.type != ActionType::SET_VALUE) return res;

    const auto set = [&](int& value, int max) {
        const int v = clamp(action.value, 0, max);
        res.modified = v != value;
        value        = v;
    };
    const auto set_flag = [&](bool& value) {
        const bool v = action.value != 0;
        res.modified = v != value;
        value        = v;
    };
    switch (r.kind) {
        case FeelRow::Kind::SETTINGS:
            if (cursor_column == FEEL_COL_ON)           set_flag(f.on);
            else if (cursor_column == FEEL_COL_RUNNING) set_flag(f.runningStatus);
            else                                        set(f.seed, 255);
            break;
        case FeelRow::Kind::TIMES:
            if (cursor_column == FEEL_COL_JITTER) set(f.jitter, songcore::FEEL_JITTER_MAX);
            else                                  set(f.thru, songcore::FEEL_THRU_MAX);
            break;
        case FeelRow::Kind::OUTPUT:
            set_flag(f.parallel[static_cast<size_t>(r.output)]);
            break;
        case FeelRow::Kind::DEVICE: {
            FeelDevice& d = f.devices[static_cast<size_t>(r.device)];
            if (cursor_column == FEEL_COL_RESPONSE) {
                set(d.response, songcore::FEEL_RESPONSE_MAX);
            } else if (cursor_column == FEEL_COL_INST) {
                // One box for one instrument: step on past those already patched, the way it was going.
                const int dir = action.value >= d.instrument ? 1 : -1;
                int       v   = clamp(action.value, 0, songcore::POOL_INSTRUMENTS - 1);
                while (v >= 0 && v < songcore::POOL_INSTRUMENTS &&
                       (patched(f, v, r.device) || is_external(project, v)))
                    v += dir;
                if (v >= 0 && v < songcore::POOL_INSTRUMENTS && v != d.instrument) {
                    d.instrument = v;
                    res.modified = true;
                }
            }
            break;
        }
        case FeelRow::Kind::ADD:
            break;
    }
    return res;
}

}  // namespace pt::ui
