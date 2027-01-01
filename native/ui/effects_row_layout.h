#pragma once

// The EFFECTS screen's rows: the one table the cursor walks and the module draws. A row's place on
// screen (EFFECTS_DISPLAY_LINES) and its number differ.
// ⚠️ A row's number is its identity in the recorded input cases: append, never insert.
// Lines hold up to three cells, each a row of its own: the screen has no cursor column.
// The fixed rows are below. The lines of the buses (their sends, and the optional buses' sections)
// follow the project: `effects_lines` builds the list the cursor walks and the module draws.

#include "songcore/model.h"

namespace pt::ui {

enum class EffectsRow {
    MASTER_TYPE = 0,   // OTT or DUST
    REV_DECAY   = 1,
    REV_DAMP    = 2,
    REV_EQ      = 3,
    DLY_TIME    = 4,
    DLY_FDBK    = 5,
    DLY_REV     = 6,   // delay → reverb
    DLY_EQ      = 7,
    DLY_TYPE    = 8,   // the preset's name
    DLY_TONE    = 9,
    DLY_WOBBLE  = 10,
    DLY_PONG    = 11,
    REV_TYPE    = 12,  // the preset's name
    REV_PRE     = 13,
    REV_WIDE    = 14,
    REV_MOD     = 15,
    REV_SIZE    = 16,
    REV_ALGO    = 17,
    REV_SAVE    = 18,
    REV_LOAD    = 19,
    DLY_SAVE    = 20,
    DLY_LOAD    = 21,
};

inline constexpr int EFFECTS_ROW_COUNT = 22;

// In drawn order; each gets a blank line and a header.
enum class EffectsSection { MASTER = 0, REVERB = 1, DELAY = 2 };
inline constexpr int EFFECTS_SECTION_COUNT = 3;

constexpr EffectsSection effects_row_section(EffectsRow row) {
    switch (row) {
        case EffectsRow::MASTER_TYPE: return EffectsSection::MASTER;
        case EffectsRow::REV_DECAY:
        case EffectsRow::REV_SIZE:
        case EffectsRow::REV_ALGO:
        case EffectsRow::REV_SAVE:
        case EffectsRow::REV_LOAD:
        case EffectsRow::REV_DAMP:
        case EffectsRow::REV_EQ:
        case EffectsRow::REV_TYPE:
        case EffectsRow::REV_PRE:
        case EffectsRow::REV_WIDE:
        case EffectsRow::REV_MOD:     return EffectsSection::REVERB;
        default:                      return EffectsSection::DELAY;
    }
}

// One drawn line: one cell, a pair, or a preset line's name, SAVE, LOAD. Unused slots repeat the last
// cell, so coming down the right column lands on what is drawn there.
struct EffectsDisplayLine {
    EffectsRow cell[3];
    int        count;

    constexpr EffectsDisplayLine(EffectsRow only) : cell{only, only, only}, count(1) {}
    constexpr EffectsDisplayLine(EffectsRow left, EffectsRow right)
        : cell{left, right, right}, count(2) {}
    constexpr EffectsDisplayLine(EffectsRow name, EffectsRow save, EffectsRow load)
        : cell{name, save, load}, count(3) {}
};

inline constexpr int EFFECTS_LINE_COUNT = 11;

// The drawn order. Each send: its preset line, then character on the left, size and colour on the
// right — except the reverb's INP EQ, on the left to line up with the delay's.
// With their headers these fill the panel exactly; one line more and the screen scrolls.
inline constexpr EffectsDisplayLine EFFECTS_DISPLAY_LINES[EFFECTS_LINE_COUNT] = {
    {EffectsRow::MASTER_TYPE},

    {EffectsRow::REV_TYPE, EffectsRow::REV_SAVE, EffectsRow::REV_LOAD},
    {EffectsRow::REV_ALGO, EffectsRow::REV_SIZE},
    {EffectsRow::REV_PRE,  EffectsRow::REV_DECAY},
    {EffectsRow::REV_WIDE, EffectsRow::REV_DAMP},
    {EffectsRow::REV_EQ,   EffectsRow::REV_MOD},

    {EffectsRow::DLY_TYPE, EffectsRow::DLY_SAVE, EffectsRow::DLY_LOAD},
    {EffectsRow::DLY_PONG,   EffectsRow::DLY_TIME},
    {EffectsRow::DLY_TONE,   EffectsRow::DLY_FDBK},
    {EffectsRow::DLY_WOBBLE, EffectsRow::DLY_REV},
    {EffectsRow::DLY_EQ},
};

namespace detail {

// Every row drawn once, and a line's cells in one section.
constexpr bool effects_lines_are_well_formed() {
    int seen[EFFECTS_ROW_COUNT] = {};
    for (int i = 0; i < EFFECTS_LINE_COUNT; ++i) {
        const EffectsDisplayLine& l = EFFECTS_DISPLAY_LINES[i];
        for (int c = 0; c < l.count; ++c) {
            seen[static_cast<int>(l.cell[c])]++;
            if (effects_row_section(l.cell[c]) != effects_row_section(l.cell[0])) return false;
        }
    }
    for (int i = 0; i < EFFECTS_ROW_COUNT; ++i)
        if (seen[i] != 1) return false;
    return true;
}

}  // namespace detail

static_assert(detail::effects_lines_are_well_formed(),
              "EFFECTS_DISPLAY_LINES must draw every row exactly once, and group only within a section");

// ─── The buses ───────────────────────────────────────────────────────────────────────────────────
// A bus's own rows: `effects_bus_row(bus, field)`. An optional bus's field is the fixed row of the
// same cell (REV_DECAY, DLY_TIME, …) or one below; REV and DEL only have the send fields. Buses are
// 0..7 (0 REV, 1 DEL).
inline constexpr int EFFECTS_BUS_ROW_BASE    = 64;
inline constexpr int EFFECTS_BUS_ROW_STRIDE  = 32;
inline constexpr int EFFECTS_FIELD_SEND      = EFFECTS_ROW_COUNT;   // + the target bus: 22..29
inline constexpr int EFFECTS_FIELD_REMOVE    = 30;
inline constexpr int EFFECTS_FIELD_INST_SEND = 31;   // the current instrument's send into this bus

constexpr int effects_bus_row(int bus, int field) {
    return EFFECTS_BUS_ROW_BASE + bus * EFFECTS_BUS_ROW_STRIDE + field;
}
constexpr int effects_bus_row(int bus, EffectsRow cell) {
    return effects_bus_row(bus, static_cast<int>(cell));
}

// The cells of the types after DELAY (songcore/bus_fx.h) have row numbers of their own, past the block
// above; as a field they read EFFECTS_FIELD_FX + the cell's place.
inline constexpr int EFFECTS_FX_ROW_BASE =
    EFFECTS_BUS_ROW_BASE + songcore::BUS_COUNT * EFFECTS_BUS_ROW_STRIDE;
inline constexpr int EFFECTS_FX_ROW_STRIDE = 8;
inline constexpr int EFFECTS_FIELD_FX      = EFFECTS_BUS_ROW_STRIDE;
static_assert(songcore::BUS_FX_PARAMS <= EFFECTS_FX_ROW_STRIDE, "a bus's cells overlap the next bus's");

constexpr int effects_fx_row(int bus, int param) {
    return EFFECTS_FX_ROW_BASE + bus * EFFECTS_FX_ROW_STRIDE + param;
}
constexpr bool effects_is_bus_row(int row) {
    return row >= EFFECTS_BUS_ROW_BASE &&
           row < EFFECTS_FX_ROW_BASE + songcore::BUS_COUNT * EFFECTS_FX_ROW_STRIDE;
}
constexpr int effects_row_bus(int row) {
    return row >= EFFECTS_FX_ROW_BASE ? (row - EFFECTS_FX_ROW_BASE) / EFFECTS_FX_ROW_STRIDE
                                      : (row - EFFECTS_BUS_ROW_BASE) / EFFECTS_BUS_ROW_STRIDE;
}
constexpr int effects_row_field(int row) {
    return row >= EFFECTS_FX_ROW_BASE ? EFFECTS_FIELD_FX + (row - EFFECTS_FX_ROW_BASE) % EFFECTS_FX_ROW_STRIDE
                                      : (row - EFFECTS_BUS_ROW_BASE) % EFFECTS_BUS_ROW_STRIDE;
}

// A section is a number: the three fixed ones, then one per optional bus (bus + 1).
constexpr int effects_bus_section(int bus) { return bus + 1; }
inline constexpr int EFFECTS_SECTION_LIMIT = songcore::BUS_COUNT + 1;

struct EffectsLine {
    int cell[3];
    int count;
    int section;
};

inline constexpr int EFFECTS_LINE_LIMIT = 80;

struct EffectsLines {
    EffectsLine line[EFFECTS_LINE_LIMIT];
    int         count = 0;

    void add(int section, int left, int right = -1) {
        if (count >= EFFECTS_LINE_LIMIT) return;
        line[count++] = right < 0 ? EffectsLine{{left, left, left}, 1, section}
                                  : EffectsLine{{left, right, right}, 2, section};
    }
};

// The drawn order for this project; a null one (the tools) gives the fixed lines alone.
inline EffectsLines effects_lines(const songcore::Project* p) {
    EffectsLines out{};

    // A send list, two to a line. DEL → REV is the delay's own REV cell.
    const auto sends = [&](int bus, int section) {
        int held = -1;
        for (int to = 0; to < songcore::BUS_COUNT; ++to) {
            if (to == bus || !songcore::bus_exists(*p, to)) continue;
            if (bus == songcore::BUS_DEL && to == songcore::BUS_REV) continue;
            const int row = effects_bus_row(bus, EFFECTS_FIELD_SEND + to);
            if (held < 0) { held = row; continue; }
            out.add(section, held, row);
            held = -1;
        }
        if (held >= 0) out.add(section, held);
    };

    for (int i = 0; i < EFFECTS_LINE_COUNT; ++i) {
        const EffectsDisplayLine& l       = EFFECTS_DISPLAY_LINES[i];
        const int                 section = static_cast<int>(effects_row_section(l.cell[0]));
        if (out.count < EFFECTS_LINE_LIMIT)
            out.line[out.count++] = {{static_cast<int>(l.cell[0]), static_cast<int>(l.cell[1]),
                                      static_cast<int>(l.cell[2])},
                                     l.count, section};
        const bool last = i + 1 == EFFECTS_LINE_COUNT ||
                          static_cast<int>(effects_row_section(EFFECTS_DISPLAY_LINES[i + 1].cell[0])) != section;
        if (!p || !last) continue;
        if (section == static_cast<int>(EffectsSection::REVERB)) sends(songcore::BUS_REV, section);
        if (section == static_cast<int>(EffectsSection::DELAY)) sends(songcore::BUS_DEL, section);
    }
    if (!p) return out;

    for (int bus = songcore::BUS_EXTRA_FIRST; bus < songcore::BUS_COUNT; ++bus) {
        if (!songcore::bus_exists(*p, bus)) continue;
        const int  section = effects_bus_section(bus);
        const auto pair    = [&](EffectsRow left, EffectsRow right) {
            out.add(section, effects_bus_row(bus, left), effects_bus_row(bus, right));
        };
        const int type = p->fxSlots[static_cast<size_t>(bus)].type;
        if (type == songcore::BUS_MVERB) {
            // A program's name is long: PROG has a line to itself.
            out.add(section, effects_fx_row(bus, 0), effects_fx_row(bus, 2));
            out.add(section, effects_fx_row(bus, songcore::BUS_MVERB_PROG));
            if (songcore::bus_mverb_has_defeat(p->fxSlots[static_cast<size_t>(bus)].fx[0]))
                out.add(section, effects_fx_row(bus, songcore::BUS_MVERB_DEFEAT));
        } else if (const songcore::BusFxType* fx = songcore::bus_fx_type(type)) {
            for (int i = 0; i < fx->params; i += 2)
                out.add(section, effects_fx_row(bus, i), i + 1 < fx->params ? effects_fx_row(bus, i + 1) : -1);
        } else if (type == songcore::BUS_REVERB) {
            pair(EffectsRow::REV_ALGO, EffectsRow::REV_SIZE);
            pair(EffectsRow::REV_PRE, EffectsRow::REV_DECAY);
            pair(EffectsRow::REV_WIDE, EffectsRow::REV_DAMP);
            pair(EffectsRow::REV_EQ, EffectsRow::REV_MOD);
        } else {
            pair(EffectsRow::DLY_PONG, EffectsRow::DLY_TIME);
            pair(EffectsRow::DLY_TONE, EffectsRow::DLY_FDBK);
            pair(EffectsRow::DLY_WOBBLE, EffectsRow::DLY_EQ);
        }
        sends(bus, section);
        out.add(section, effects_bus_row(bus, EFFECTS_FIELD_INST_SEND),
                effects_bus_row(bus, EFFECTS_FIELD_REMOVE));
    }
    return out;
}

// Where a row sits: its drawn line, and which cell of it; line −1 for a row that is not there.
struct EffectsCellPos {
    int line;
    int column;
};

inline EffectsCellPos effects_cell_pos(const EffectsLines& lines, int row) {
    for (int i = 0; i < lines.count; ++i)
        for (int c = 0; c < lines.line[i].count; ++c)
            if (lines.line[i].cell[c] == row) return {i, c};
    return {-1, 0};
}

// Every line's screen line, counted from the title, and every header's. `only` lays out one section
// alone (the send editor's box): the other sections' lines then have −1.
struct EffectsLayout {
    int lineAt[EFFECTS_LINE_LIMIT];
    int sectionHeaderLine[EFFECTS_SECTION_LIMIT];
    int lineCount;
};

inline EffectsLayout effects_layout(const EffectsLines& lines, int only = -1) {
    EffectsLayout out{};
    int line    = 0;    // line 0 is the title
    int section = -1;
    for (int i = 0; i < lines.count; ++i) {
        const int rowSection = lines.line[i].section;
        out.lineAt[i] = -1;
        if (only >= 0 && rowSection != only) continue;
        if (rowSection != section) {
            section = rowSection;
            if (only < 0) line += 2;                    // the blank line, then the header
            out.sectionHeaderLine[rowSection] = line;
        }
        out.lineAt[i] = ++line;
    }
    out.lineCount = line + 1;
    return out;
}

// The section a row is drawn in, or −1.
inline int effects_section_of(const EffectsLines& lines, int row) {
    const EffectsCellPos at = effects_cell_pos(lines, row);
    return at.line < 0 ? -1 : lines.line[at.line].section;
}

// The row one line up or down, keeping its side; SAVE and LOAD count as the right. Clamps. A row
// that is gone (a removed bus) lands on the first.
inline int effects_next_row(const EffectsLines& lines, int from, int delta) {
    const EffectsCellPos at = effects_cell_pos(lines, from);
    if (at.line < 0) return lines.line[0].cell[0];
    const int line = at.line + delta;
    if (line < 0 || line >= lines.count) return from;
    return lines.line[line].cell[at.column > 0 ? 1 : 0];
}

// The same, kept inside the row's section (the send editor).
inline int effects_next_row_in_section(const EffectsLines& lines, int from, int delta) {
    const int to = effects_next_row(lines, from, delta);
    return effects_section_of(lines, to) == effects_section_of(lines, from) ? to : from;
}

// A section's top-left cell.
inline int effects_section_first_row(const EffectsLines& lines, int section) {
    for (int i = 0; i < lines.count; ++i)
        if (lines.line[i].section == section) return lines.line[i].cell[0];
    return 0;
}

// One cell left or right on the line; stops at its ends.
inline int effects_step_column(const EffectsLines& lines, int from, int delta) {
    const EffectsCellPos at = effects_cell_pos(lines, from);
    if (at.line < 0) return from;
    const EffectsLine& l      = lines.line[at.line];
    const int          column = at.column + (delta < 0 ? -1 : +1);
    if (column < 0 || column >= l.count) return from;
    return l.cell[column];
}

}  // namespace pt::ui
