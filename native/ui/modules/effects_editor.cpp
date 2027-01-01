#include "ui/modules/effects_editor.h"


#include <algorithm>

#include "ui/fx_preset_bank.h"
#include "ui/helpers.h"

namespace pt::ui {

namespace {

// Two columns, label and value 110 px apart. ⚠️ The second starts at 270 so TIME's widest synced
// name clears the visualizer strip.
constexpr int LABEL_X[2] = {10, 270};
constexpr int VALUE_GAP  = 110;

// A preset line: the name in the left label's place, SAVE and LOAD in the right column. The `*`
// pushes the name one right, as on SCALE.
constexpr int PRESET_SAVE_X = LABEL_X[1];
constexpr int PRESET_LOAD_X = LABEL_X[1] + VALUE_GAP;


// The plain 00..FF cells: the field each edits (one of the two sends'), its A+B value and what it is
// measured in.
struct ByteCell {
    int                          row;
    int songcore::ReverbCells::* reverb;
    int songcore::DelayCells::*  delay;
    ValueUnit                    unit = ValueUnit::NONE;
};
constexpr ByteCell BYTE_CELLS[] = {
    {EffectModule::ROW_REV_DECAY,  &songcore::ReverbCells::decay, nullptr, ValueUnit::REVERB_DECAY},
    {EffectModule::ROW_REV_SIZE,   &songcore::ReverbCells::size,  nullptr},
    {EffectModule::ROW_REV_DAMP,   &songcore::ReverbCells::damp,  nullptr, ValueUnit::REVERB_DAMP},
    {EffectModule::ROW_REV_PRE,    &songcore::ReverbCells::pre,   nullptr, ValueUnit::REVERB_PRE},
    {EffectModule::ROW_REV_WIDE,   &songcore::ReverbCells::width, nullptr},
    {EffectModule::ROW_REV_MOD,    &songcore::ReverbCells::mod,   nullptr},
    {EffectModule::ROW_DLY_TONE,   nullptr, &songcore::DelayCells::tone, ValueUnit::DELAY_TONE},
    {EffectModule::ROW_DLY_WOBBLE, nullptr, &songcore::DelayCells::wobble},
    {EffectModule::ROW_DLY_FDBK,   nullptr, &songcore::DelayCells::feedback},
    {EffectModule::ROW_DLY_REV,    nullptr, &songcore::DelayCells::reverbSend},
};

const ByteCell* byte_cell(int row) {
    for (const ByteCell& b : BYTE_CELLS)
        if (b.row == row) return &b;
    return nullptr;
}

// The cells a row edits: REV's and DEL's, or an optional bus's.
template <typename P>
auto& reverb_of(P& p, int bus) {
    return bus < 0 ? p.reverb : p.fxSlots[static_cast<size_t>(bus)].reverb;
}
template <typename P>
auto& delay_of(P& p, int bus) {
    return bus < 0 ? p.delay : p.fxSlots[static_cast<size_t>(bus)].delay;
}

// A row as (bus, field): a fixed row has bus −1 and its own number.
struct RowRef {
    int bus, field;
};
RowRef row_ref(int row) {
    if (!effects_is_bus_row(row)) return {-1, row};
    return {effects_row_bus(row), effects_row_field(row)};
}

int send_level(const songcore::Project& p, int from, int to) {
    if (from == songcore::BUS_DEL && to == songcore::BUS_REV) return p.delay.reverbSend;
    return p.fxSlots[static_cast<size_t>(from)].send[static_cast<size_t>(to)];
}
// The table entry and value of a row that is a cell of a type after DELAY, or a null entry.
struct FxCell {
    const songcore::BusFxParam* param = nullptr;
    int                         index = 0;
    int                         mverbUnit = -1;   // set on MVERB's PROG, whose list follows UNIT
};
FxCell fx_cell(const songcore::Project& p, int bus, int field) {
    if (bus < 0 || field < EFFECTS_FIELD_FX) return {};
    const int index = field - EFFECTS_FIELD_FX;
    const songcore::BusFxType* t = songcore::bus_fx_type(p.fxSlots[static_cast<size_t>(bus)].type);
    if (!t || index >= t->params) return {};
    if (t->type == songcore::BUS_MVERB && index == songcore::BUS_MVERB_DEFEAT &&
        !songcore::bus_mverb_has_defeat(p.fxSlots[static_cast<size_t>(bus)].fx[0]))
        return {};
    FxCell out{&t->param[index], index, -1};
    if (t->type == songcore::BUS_MVERB && index == songcore::BUS_MVERB_PROG)
        out.mverbUnit = songcore::bus_fx_clamp(t->param[0], p.fxSlots[static_cast<size_t>(bus)].fx[0]);
    return out;
}

// The program a stored PROG plays on `unit`.
int mverb_program(int unit, int stored) {
    return std::min(std::max(stored, 0), songcore::bus_mverb_programs(unit) - 1);
}

// A+B: the cells' own default, which older projects play with.
int byte_default(const ByteCell& b) {
    return b.reverb ? songcore::ReverbCells{}.*b.reverb : songcore::DelayCells{}.*b.delay;
}


}  // namespace

const std::vector<std::string>& EffectModule::delay_sync_names() {
    static const std::vector<std::string> names = {
        "1/1",  "1/2",  "1/4",   "1/8",
        "1/16", "1/32",
        "1/4T", "1/8T", "1/16T",
        "1/4.", "1/8.", "1/16.",
    };
    return names;
}

// ─── Draw ────────────────────────────────────────────────────────────────────────────────────────

namespace {

constexpr const char* SECTION_NAMES[EFFECTS_SECTION_COUNT] = {"MASTER FX", "REVERB", "DELAY"};

std::string section_name(const songcore::Project& p, int section) {
    if (section < EFFECTS_SECTION_COUNT) return SECTION_NAMES[section];
    const int  bus    = section - 1;
    if (const songcore::BusFxType* fx = songcore::bus_fx_type(p.fxSlots[static_cast<size_t>(bus)].type))
        return "BUS " + std::to_string(bus + 1) + " " + fx->name;
    const bool reverb = p.fxSlots[static_cast<size_t>(bus)].type == songcore::BUS_REVERB;
    return "BUS " + std::to_string(bus + 1) + (reverb ? " REVERB" : " DELAY");
}

std::string bus_short_name(int bus) {
    if (bus == songcore::BUS_REV) return "REV";
    if (bus == songcore::BUS_DEL) return "DEL";
    return "B" + std::to_string(bus + 1);
}

// The cells of every section `lay` gives a line to (`only` = that section alone, headerless; −1 =
// all). Positions come from the table the cursor walks, so drawn and reachable cannot differ.
void draw_cells(Canvas& c, int x, int line1_y, const EffectsLines& lines,
                const EffectsLayout& lay, int only, const EffectState& s) {
    const Theme&             t = s.theme;
    const songcore::Project& p = s.project;

    const auto rowY  = [&](int line) { return line1_y + (line - 1) * ROW_HEIGHT; };
    const auto drawn = [&](EffectsSection section) {
        return only < 0 || static_cast<int>(section) == only;
    };

    const auto header = [&](EffectsSection section) {
        if (only >= 0) return;   // alone, its name is the title
        c.label(SECTION_NAMES[static_cast<int>(section)], x + LABEL_X[0],
                rowY(lay.sectionHeaderLine[static_cast<int>(section)]), t.textTitle);
    };

    // Where a row that is drawn sits.
    const auto yOf = [&](int row) { return rowY(lay.lineAt[effects_cell_pos(lines, row).line]); };
    const auto xOf = [&](int row) { return x + LABEL_X[effects_cell_pos(lines, row).column]; };

    // `unread` greys a cell the chosen algorithm ignores; it still edits.
    const auto param = [&](const char* name, int row, const std::string& text, bool unread = false) {
        const int  ry    = yOf(row);
        const int  lx    = xOf(row);
        const bool sel   = (s.cursorRow == row);
        c.label(name, lx, ry, sel ? cursor_mark_ink(t) : unread ? t.textEmpty : t.textParam);
        draw_cursor_cell(c, text, lx + VALUE_GAP, ry, sel, unread ? t.textEmpty : t.textValue, t);
    };

    // The same, with an EQ slot for a value.
    const auto eq_param = [&](int row, int eq_slot) {
        const int  ry  = yOf(row);
        const int  lx  = xOf(row);
        const bool sel = (s.cursorRow == row);
        draw_cell_label(c, "INP EQ", lx, ry, sel, t);
        draw_eq_cell(c, lx + VALUE_GAP, ry, eq_slot, sel, t);
    };

    // Name, SAVE, LOAD. `shown` empty = no preset matches (`----`); `drifted` = the cells have
    // moved off the file the row is named after (`*`).
    const auto preset_line = [&](int name_row, int save_row, int load_row, std::string shown,
                                 bool drifted) {
        const int  ry    = yOf(name_row);
        const bool named = !shown.empty();
        if (!named) shown = "----";
        if (drifted) c.text("*", x + LABEL_X[0], ry, t.textPlayhead);
        draw_cell(c, shown, x + LABEL_X[0] + (drifted ? CHAR_W : 0), ry,
                  /*is_cursor=*/s.cursorRow == name_row, /*is_selected=*/false, /*is_empty=*/!named,
                  t.textValue, t);
        draw_cursor_cell(c, c.cased("SAVE"), x + PRESET_SAVE_X, ry, s.cursorRow == save_row, t.textParam, t);
        draw_cursor_cell(c, c.cased("LOAD"), x + PRESET_LOAD_X, ry, s.cursorRow == load_row, t.textParam, t);
    };

    // ── Master bus ───────────────────────────────────────────────────────────────────────────────
    if (drawn(EffectsSection::MASTER)) {
        header(EffectsSection::MASTER);
        param("TYPE", EffectModule::ROW_MASTER_TYPE, c.cased(p.masterBusFx == 0 ? "OTT" : "DUST"));
    }

    // ── Reverb ───────────────────────────────────────────────────────────────────────────────────
    if (drawn(EffectsSection::REVERB)) {
        header(EffectsSection::REVERB);
        preset_line(EffectModule::ROW_REV_TYPE, EffectModule::ROW_REV_SAVE, EffectModule::ROW_REV_LOAD,
                    reverb_preset_display_name(p), s.reverb.marked);

        // Which reverb reads the cells below. ⚠️ Turning it writes none of them.
        const bool unread = !reverb_algo_reads_size_and_mod(p.reverb.algo);
        param("ALGO", EffectModule::ROW_REV_ALGO, c.cased(reverb_algo_name(p.reverb.algo)));
        param("SIZE", EffectModule::ROW_REV_SIZE, hex2(p.reverb.size), unread);

        param("PRE",  EffectModule::ROW_REV_PRE,   hex2(p.reverb.pre));
        param("DCAY", EffectModule::ROW_REV_DECAY, hex2(p.reverb.decay));

        param("WIDE", EffectModule::ROW_REV_WIDE, hex2(p.reverb.width));
        param("DAMP", EffectModule::ROW_REV_DAMP, hex2(p.reverb.damp));

        eq_param(EffectModule::ROW_REV_EQ, p.reverbInputEq);
        param("MOD",  EffectModule::ROW_REV_MOD, hex2(p.reverb.mod), unread);
    }

    // ── Delay ────────────────────────────────────────────────────────────────────────────────────
    if (drawn(EffectsSection::DELAY)) {
        header(EffectsSection::DELAY);
        preset_line(EffectModule::ROW_DLY_TYPE, EffectModule::ROW_DLY_SAVE, EffectModule::ROW_DLY_LOAD,
                    delay_preset_display_name(p), s.delay.marked);

        param("PONG", EffectModule::ROW_DLY_PONG, c.cased(p.delay.pong ? "ON" : "OFF"));
        // Synced, TIME is a note division, and its range changes with it (0..B instead of 00..FF).
        const auto& divisions = EffectModule::delay_sync_names();
        param("TIME", EffectModule::ROW_DLY_TIME,
              p.delay.sync ? divisions[static_cast<size_t>(clamp(p.delay.time, 0, 11))]
                          : hex2(p.delay.time));

        param("TONE", EffectModule::ROW_DLY_TONE, hex2(p.delay.tone));
        param("FDBK", EffectModule::ROW_DLY_FDBK, hex2(p.delay.feedback));

        param("WOBL", EffectModule::ROW_DLY_WOBBLE, hex2(p.delay.wobble));
        param("REV",  EffectModule::ROW_DLY_REV,    hex2(p.delay.reverbSend));

        eq_param(EffectModule::ROW_DLY_EQ, p.delayInputEq);
    }

    // ── The optional buses' headers and cells, and every bus's sends ─────────────────────────────
    int headed = -1;
    for (int i = 0; i < lines.count; ++i) {
        const EffectsLine& l = lines.line[i];
        if (lay.lineAt[i] < 0) continue;
        if (only < 0 && l.section >= EFFECTS_SECTION_COUNT && l.section != headed) {
            headed = l.section;
            c.label(c.cased(section_name(p, l.section)), x + LABEL_X[0],
                    rowY(lay.sectionHeaderLine[l.section]), t.textTitle);
        }
        for (int k = 0; k < l.count; ++k) {
            const int row = l.cell[k];
            if (!effects_is_bus_row(row)) continue;
            const int bus = effects_row_bus(row), field = effects_row_field(row);
            const songcore::BusSlot& slot = p.fxSlots[static_cast<size_t>(bus)];

            if (const FxCell f = fx_cell(p, bus, field); f.param) {
                const int v = slot.fx[static_cast<size_t>(f.index)];
                if (f.mverbUnit >= 0) {   // number and name, no label: together they fill the line
                    const int program = mverb_program(f.mverbUnit, v);
                    const int number  = program + songcore::bus_mverb_first(f.mverbUnit);
                    const std::string text = std::string(number < 10 ? "0" : "") + std::to_string(number) +
                                             " " + songcore::bus_mverb_name(f.mverbUnit, program);
                    draw_cursor_cell(c, c.cased(text), xOf(row), yOf(row), s.cursorRow == row,
                                     t.textValue, t);
                    continue;
                }
                if (slot.type == songcore::BUS_BBD && f.index == 0) {   // TIME in time
                    param(f.param->label, row, c.cased(songcore::bus_bbd_time_text(v)));
                    continue;
                }
                param(f.param->label, row,
                      f.param->names ? c.cased(f.param->names[songcore::bus_fx_clamp(*f.param, v)])
                                     : hex2(v));
                continue;
            }
            if (field >= EFFECTS_FIELD_SEND && field < EFFECTS_FIELD_SEND + songcore::BUS_COUNT) {
                const int to = field - EFFECTS_FIELD_SEND;
                // Grey: it would close a loop, so it takes no value.
                const bool refused = send_level(p, bus, to) == 0 &&
                                     songcore::bus_send_makes_loop(songcore::bus_matrix(p), bus, to);
                const std::string name = "TO " + bus_short_name(to);
                param(name.c_str(), row, hex2(send_level(p, bus, to)), refused);
                continue;
            }
            switch (field) {
                case EFFECTS_FIELD_REMOVE:
                    draw_cursor_cell(c, c.cased("REMOVE"), xOf(row), yOf(row), s.cursorRow == row,
                                     t.textParam, t);
                    break;
                case EFFECTS_FIELD_INST_SEND: {
                    const std::string name = "INS " + hex2(s.instrument);
                    const int level = p.instruments[static_cast<size_t>(s.instrument)]
                                          .fxSends[static_cast<size_t>(bus - songcore::BUS_EXTRA_FIRST)];
                    param(name.c_str(), row, hex2(level));
                    break;
                }
                case EffectModule::ROW_REV_ALGO:
                    param("ALGO", row, c.cased(reverb_algo_name(slot.reverb.algo)));
                    break;
                case EffectModule::ROW_REV_SIZE:
                    param("SIZE", row, hex2(slot.reverb.size), !reverb_algo_reads_size_and_mod(slot.reverb.algo));
                    break;
                case EffectModule::ROW_REV_MOD:
                    param("MOD", row, hex2(slot.reverb.mod), !reverb_algo_reads_size_and_mod(slot.reverb.algo));
                    break;
                case EffectModule::ROW_REV_PRE:    param("PRE",  row, hex2(slot.reverb.pre));      break;
                case EffectModule::ROW_REV_DECAY:  param("DCAY", row, hex2(slot.reverb.decay));    break;
                case EffectModule::ROW_REV_WIDE:   param("WIDE", row, hex2(slot.reverb.width));    break;
                case EffectModule::ROW_REV_DAMP:   param("DAMP", row, hex2(slot.reverb.damp));     break;
                case EffectModule::ROW_DLY_PONG:
                    param("PONG", row, c.cased(slot.delay.pong ? "ON" : "OFF"));
                    break;
                case EffectModule::ROW_DLY_TIME:
                    param("TIME", row,
                          slot.delay.sync ? EffectModule::delay_sync_names()[static_cast<size_t>(
                                                clamp(slot.delay.time, 0, 11))]
                                          : hex2(slot.delay.time));
                    break;
                case EffectModule::ROW_DLY_TONE:   param("TONE", row, hex2(slot.delay.tone));      break;
                case EffectModule::ROW_DLY_FDBK:   param("FDBK", row, hex2(slot.delay.feedback));  break;
                case EffectModule::ROW_DLY_WOBBLE: param("WOBL", row, hex2(slot.delay.wobble));    break;
                case EffectModule::ROW_REV_EQ:
                case EffectModule::ROW_DLY_EQ:     eq_param(row, slot.inputEq);                    break;
                default: break;
            }
        }
    }
}

// ── The send editor's box ────────────────────────────────────────────────────────────────────────
// The columns as EFFECTS spaces them.
constexpr int BOX_W       = 480;
constexpr int BOX_X       = (DESIGN_W - BOX_W) / 2;
constexpr int CONTENT_PAD = 8;
constexpr int TITLE_GAP   = 8;

// The title, air, the section's lines, 8 px above and below.
constexpr int box_h(int lines) { return ROW_HEIGHT + TITLE_GAP + lines * ROW_HEIGHT + 2 * CONTENT_PAD; }

// The longest section is a bus's: four lines of cells, four of sends, one of INST and REMOVE.
static_assert(box_h(EFFECTS_LINE_COUNT) + 2 * (MODAL_BORDER - 1) <= DESIGN_H,
              "the send editor is taller than the screen");

}  // namespace

void EffectModule::draw(Canvas& c, int x, int y, const EffectState& s) const {
    const Theme& t = s.theme;

    c.fill_rect(x, y, WIDTH, HEIGHT, t.background);

    // Where every row and header lands, in one walk.
    const EffectsLines  lines = effects_lines(&s.project);
    const EffectsLayout lay   = effects_layout(lines);

    // The lines scroll under the title, following the cursor row.
    c.label("EFFECTS", x + LABEL_X[0], y + TEXT_PADDING, t.textTitle);

    const int firstLineY = y + HEADER_Y + TEXT_PADDING;   // the gap SETTINGS leaves too
    const int viewportH  = HEIGHT - (firstLineY - y);
    // A line's cursor cell starts TEXT_PADDING above its text, so the last one ends that much short
    // of a whole row.
    const int contentH   = (lay.lineCount - 1) * ROW_HEIGHT - TEXT_PADDING;
    const int cursorLine = effects_cell_pos(lines, s.cursorRow).line;
    const int cursorTop  = (cursorLine < 0 ? 0 : lay.lineAt[cursorLine] - 1) * ROW_HEIGHT;

    // ⚠️ Scrolled in whole rows (a form cut through a header reads broken), rounded up so the last
    // row is reachable.
    const int maxRows = (std::max(0, contentH - viewportH) + ROW_HEIGHT - 1) / ROW_HEIGHT;
    const int rows    = clamp((cursorTop + ROW_HEIGHT / 2 - viewportH / 2 + ROW_HEIGHT / 2)
                                  / ROW_HEIGHT,
                              0, maxRows);

    // Clipped to the viewport.
    const Canvas::ClipScope rowsClip(c, x, firstLineY, WIDTH, viewportH);
    draw_cells(c, x, firstLineY - rows * ROW_HEIGHT, lines, lay, /*only=*/-1, s);
}

void draw_send_editor(Canvas& c, const SendEditorState& s, const EffectState& effects) {
    if (!s.isOpen) return;
    const Theme& t = effects.theme;

    // Modal: not clipped by the editor beneath.
    c.reset_clip();

    const EffectsLines lines   = effects_lines(&effects.project);
    const int          section = effects_section_of(lines, s.cursorRow);
    if (section < 0) return;
    const EffectsLayout lay   = effects_layout(lines, section);
    const int           BOX_H = box_h(lay.lineCount - 1);
    const int           BOX_Y = (DESIGN_H - BOX_H) / 2;

    draw_modal_backdrop(c);
    draw_modal_box(c, BOX_X, BOX_Y, BOX_W, BOX_H, t);

    // `text_width` drops the trailing gap; the run's advance centres it.
    const std::string title = c.cased(section_name(effects.project, section));
    const int         textY = BOX_Y + CONTENT_PAD + TEXT_PADDING;
    c.text(title, BOX_X + (BOX_W - static_cast<int>(title.size()) * CHAR_W) / 2, textY, t.textTitle);

    EffectState es = effects;
    es.cursorRow   = s.cursorRow;
    draw_cells(c, BOX_X, textY + ROW_HEIGHT + TITLE_GAP, lines, lay, section, es);
}

// ─── Cursor ──────────────────────────────────────────────────────────────────────────────────────

CursorContext EffectModule::cursor_context(const EffectState& s) const {
    const songcore::Project& p   = s.project;
    const RowRef             ref = row_ref(s.cursorRow);
    if (ref.bus >= 0) {
        if (!songcore::bus_exists(p, ref.bus)) return cc::none();
        if (ref.field >= EFFECTS_FIELD_SEND && ref.field < EFFECTS_FIELD_SEND + songcore::BUS_COUNT)
            return cc::plain_byte(send_level(p, ref.bus, ref.field - EFFECTS_FIELD_SEND), 0x00);
        if (ref.field == EFFECTS_FIELD_INST_SEND)
            return cc::plain_byte(p.instruments[static_cast<size_t>(s.instrument)]
                                      .fxSends[static_cast<size_t>(ref.bus - songcore::BUS_EXTRA_FIRST)],
                                  0x00);
        if (ref.field == EFFECTS_FIELD_REMOVE) return cc::read_only();
        if (ref.field >= EFFECTS_FIELD_FX) {
            const FxCell f = fx_cell(p, ref.bus, ref.field);
            if (!f.param) return cc::none();
            const int v = p.fxSlots[static_cast<size_t>(ref.bus)].fx[static_cast<size_t>(f.index)];
            if (f.mverbUnit >= 0) {   // up to 100 programs: UP/DOWN step ten
                CursorContext c = cc::index_cycle(mverb_program(f.mverbUnit, v),
                                                  songcore::bus_mverb_programs(f.mverbUnit));
                cc::allow_steps(c.capabilities, true);
                c.largeStep    = 10;
                c.defaultValue = mverb_program(f.mverbUnit, f.param->def);
                return c;
            }
            if (!f.param->names) return cc::plain_byte(v, f.param->def);
            CursorContext c = cc::index_cycle(songcore::bus_fx_clamp(*f.param, v), f.param->count);
            c.defaultValue  = f.param->def;   // A+B, as on every other bus cell
            return c;
        }
    }
    if (const ByteCell* b = byte_cell(ref.field))
        return cc::plain_byte(b->reverb ? reverb_of(p, ref.bus).*b->reverb
                                        : delay_of(p, ref.bus).*b->delay,
                              byte_default(*b))
            .as(b->unit);

    switch (ref.field) {
        case ROW_MASTER_TYPE: {
            // ⚠️ By hand: a two-state toggle gets increment and decrement only.
            CursorContext c;
            c.valueType                 = CursorValueType::HEX_BYTE;
            c.capabilities.canIncrement = true;
            c.capabilities.canDecrement = true;
            c.currentValue = p.masterBusFx;
            c.minValue     = 0;
            c.maxValue     = 1;
            c.smallStep    = 1;
            c.largeStep    = 1;
            return c;
        }

        // A+B: the file a new project's cells equal.
        case ROW_REV_TYPE:
            return cc::preset_cycle(s.reverb);
        case ROW_DLY_TYPE:
            return cc::preset_cycle(s.delay);

        // ⚠️ Read-only, not absent: they answer a bare A, and `none()` would hide the cursor box.
        case ROW_REV_SAVE:
        case ROW_REV_LOAD:
        case ROW_DLY_SAVE:
        case ROW_DLY_LOAD:
            return cc::read_only();

        case ROW_REV_ALGO:
            // A short named list that steps and wraps.
            return cc::index_cycle(clamp(reverb_of(p, ref.bus).algo, 0, kReverbAlgoCount - 1), kReverbAlgoCount);

        case ROW_REV_EQ:
            return cc::eq_slot(ref.bus < 0 ? p.reverbInputEq : p.fxSlots[static_cast<size_t>(ref.bus)].inputEq);

        case ROW_DLY_PONG:
            return cc::toggle_binary(delay_of(p, ref.bus).pong);

        case ROW_DLY_TIME:
            // 12 subdivisions synced, a full byte free.
            return delay_of(p, ref.bus).sync
                       ? cc::hex_byte(clamp(delay_of(p, ref.bus).time, 0, 11), 0, 11)
                       : cc::plain_byte(delay_of(p, ref.bus).time, 0x40).as(ValueUnit::DELAY_TIME);
        case ROW_DLY_EQ:
            return cc::eq_slot(ref.bus < 0 ? p.delayInputEq : p.fxSlots[static_cast<size_t>(ref.bus)].inputEq);

        default:
            return cc::none();
    }
}

// ─── What the cursor is standing on, by NAME ─────────────────────────────────────────────────────

songcore::MapTarget EffectModule::map_target(const EffectState& s) const {
    using songcore::MapDestId;
    if (effects_is_bus_row(s.cursorRow)) return {};   // no MIDI ids
    switch (static_cast<EffectsRow>(s.cursorRow)) {
        case EffectsRow::REV_DECAY:  return {MapDestId::REV_DCAY, 0};
        case EffectsRow::REV_DAMP:   return {MapDestId::REV_DAMP, 0};
        case EffectsRow::REV_PRE:    return {MapDestId::REV_PRE,  0};
        case EffectsRow::REV_WIDE:   return {MapDestId::REV_WIDE, 0};
        case EffectsRow::REV_MOD:    return {MapDestId::REV_MOD,  0};
        case EffectsRow::REV_SIZE:   return {MapDestId::REV_SIZE, 0};
        case EffectsRow::DLY_TIME:   return {MapDestId::DLY_TIME, 0};
        case EffectsRow::DLY_FDBK:   return {MapDestId::DLY_FDBK, 0};
        case EffectsRow::DLY_REV:    return {MapDestId::DLY_SEND, 0};
        case EffectsRow::DLY_TONE:   return {MapDestId::DLY_TONE, 0};
        case EffectsRow::DLY_WOBBLE: return {MapDestId::DLY_WOBL, 0};
        // The two WET cells are the MIXER's.
        case EffectsRow::MASTER_TYPE:
        case EffectsRow::REV_EQ:
        case EffectsRow::DLY_EQ:
        case EffectsRow::DLY_TYPE:
        case EffectsRow::DLY_PONG:
        case EffectsRow::REV_TYPE:
        case EffectsRow::REV_ALGO:
        case EffectsRow::REV_SAVE:
        case EffectsRow::REV_LOAD:
        case EffectsRow::DLY_SAVE:
        case EffectsRow::DLY_LOAD:
            break;
    }
    return {};
}

// ─── Input ───────────────────────────────────────────────────────────────────────────────────────

EffectInputResult EffectModule::handle_input(songcore::Project& p, int cursor_row,
                                             const InputAction& action, int instrument) const {
    const bool   isSet = (action.type == ActionType::SET_VALUE);
    const RowRef ref   = row_ref(cursor_row);
    if (ref.bus >= 0) {
        if (!songcore::bus_exists(p, ref.bus)) return {false};
        if (ref.field >= EFFECTS_FIELD_SEND && ref.field < EFFECTS_FIELD_SEND + songcore::BUS_COUNT) {
            // ⚠️ A send that would close a loop is refused: the value stays.
            return {isSet && songcore::set_bus_send(p, ref.bus, ref.field - EFFECTS_FIELD_SEND,
                                                    clamp(action.value, 0, 255))};
        }
        if (ref.field == EFFECTS_FIELD_INST_SEND) {
            if (!isSet) return {false};
            p.instruments[static_cast<size_t>(instrument)]
                .fxSends[static_cast<size_t>(ref.bus - songcore::BUS_EXTRA_FIRST)] =
                clamp(action.value, 0, 255);
            EffectInputResult r{true};
            r.instrument = instrument;
            return r;
        }
        if (ref.field >= EFFECTS_FIELD_FX) {
            const FxCell f = fx_cell(p, ref.bus, ref.field);
            if (!isSet || !f.param) return {false};
            p.fxSlots[static_cast<size_t>(ref.bus)].fx[static_cast<size_t>(f.index)] =
                songcore::bus_fx_clamp(*f.param, action.value);
            // MVERB's units have their own number of programs.
            songcore::BusSlot& slot = p.fxSlots[static_cast<size_t>(ref.bus)];
            if (slot.type == songcore::BUS_MVERB && f.index == 0)
                slot.fx[songcore::BUS_MVERB_PROG] = mverb_program(slot.fx[0], slot.fx[songcore::BUS_MVERB_PROG]);
            return {true};
        }
    }
    if (const ByteCell* b = byte_cell(ref.field)) {
        if (!isSet) return {false};
        const int v = clamp(action.value, 0, 255);
        // DEL → REV is a send like any other.
        if (cursor_row == ROW_DLY_REV)
            return {songcore::set_bus_send(p, songcore::BUS_DEL, songcore::BUS_REV, v)};
        if (b->reverb) reverb_of(p, ref.bus).*b->reverb = v;
        else           delay_of(p, ref.bus).*b->delay = v;
        return {true};
    }

    switch (ref.field) {
        case ROW_MASTER_TYPE:
            if (!isSet) break;
            p.masterBusFx = clamp(action.value, 0, 1);
            return {true};

        case ROW_REV_ALGO:
            // ⚠️ Writes only itself, so switching back and forth loses nothing.
            if (!isSet) break;
            reverb_of(p, ref.bus).algo = clamp(action.value, 0, kReverbAlgoCount - 1);
            return {true};

        case ROW_REV_TYPE:
            if (!isSet) break;
            return {false, PresetRow::REVERB, action.value};

        case ROW_REV_EQ:
            return {apply_optional_byte(
                ref.bus < 0 ? p.reverbInputEq : p.fxSlots[static_cast<size_t>(ref.bus)].inputEq, 127, action)};

        case ROW_DLY_TYPE:
            if (!isSet) break;
            return {false, PresetRow::DELAY, action.value};

        case ROW_DLY_PONG:
            if (!isSet) break;
            delay_of(p, ref.bus).pong = action.value != 0;
            return {true};

        case ROW_DLY_TIME: {
            if (!isSet) break;
            // Clamped into the live vocabulary.
            songcore::DelayCells& d = delay_of(p, ref.bus);
            d.time = d.sync ? clamp(action.value, 0, 11) : clamp(action.value, 0, 255);
            return {true};
        }

        case ROW_DLY_EQ:
            return {apply_optional_byte(
                ref.bus < 0 ? p.delayInputEq : p.fxSlots[static_cast<size_t>(ref.bus)].inputEq, 127, action)};

        default:
            break;
    }
    return {false};
}

}  // namespace pt::ui
