#include "ui/modules/rack.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>

#include "ui/helpers.h"

namespace pt::ui {

namespace {

using K = RackKind;
using F = RackField;
using H = HelpTopic;

constexpr RackControl knob(const char* label, const char* param, H help, const char* const* ends = nullptr) {
    return {label, param, K::KNOB, help, F::BITS, 0, 0xFF, 1, 0, ends};
}
constexpr RackControl slider(const char* label, const char* param, H help) {
    return {label, param, K::SLIDER, help, F::BITS, 0, 0xFF, 1, 0, nullptr};
}
// A hex digit of the parameter (`shift` 4 the first, 0 the second), or a part of that digit.
constexpr RackControl digit(const char* label, const char* param, K kind, H help, int shift, int unit,
                            int count, const char* const* names = nullptr) {
    return {label, param, kind, help, F::BITS, shift, 0xF, unit, count, names};
}
constexpr RackControl split(const char* label, const char* param, K kind, H help, F field, int count,
                            const char* const* names = nullptr) {
    return {label, param, kind, help, field, 0, 0xFF, 1, count, names};
}

const char* const OFF_ON[]    = {"OFF", "ON"};
const char* const PULSES[]    = {"OFF", "MAN", "LFO", "ENV"};
const char* const VCA_MODES[] = {"ENV", "GATE"};
const char* const PW_FROM[]   = {"MAN", "LFO", "ENV"};
const char* const WAVES[]     = {"TRI", "SQR", "RND", "NSE"};
const char* const SUBS[]      = {"-1", "-2", "-2P"};
const char* const TRIGS[]     = {"G+T", "GATE", "LFO"};
const char* const POLARITY[]  = {"NORM", "INV"};
const char* const ACID_ENDS[] = {"SAW", "SQR"};
const char* const MOD_ENDS[]  = {"P", "F"};   // pitch, filter

// ─── ACID: the bass line, its knobs in one row ───────────────────────────────────────────────────

const RackControl ACID[] = {
    knob("WAVE", "WAVE", H::RACK_ACID_WAVE, ACID_ENDS),

    knob("TUNE", "TUNE", H::RACK_TUNE),
    knob("CUTOFF", "CUTOFF", H::RACK_CUTOFF),
    knob("RESO", "RESO", H::RACK_RESO),
    knob("ENVMOD", "ENVMOD", H::RACK_ACID_ENVMOD),
    knob("DECAY", "DECAY", H::RACK_ACID_DECAY),
    knob("ACCENT", "ACCENT", H::RACK_ACID_ACCENT),

    knob("SLIDE", "SLIDE", H::RACK_ACID_SLIDE),
    knob("DIST", "DIST", H::RACK_ACID_DIST),
};
const RackSection ACID_SECTIONS[] = {
    {"OSC", 0, 1}, {"FILTER AND ENVELOPE", 0, 6}, {"SLIDE", 1, 1}, {"DIST", 1, 1}};

// ─── POLY: LFO, DCO, HPF, VCF, VCA, ENV, left to right as on the Juno ────────────────────────────

const RackControl POLY[] = {
    slider("RATE", "RATE", H::RACK_LFO_RATE),
    slider("DELAY", "DELAY", H::RACK_LFO_DELAY),

    slider("LFO", "LFODCO", H::RACK_LFO_PITCH),
    slider("PWM", "PWM", H::RACK_POLY_PWM),
    split("PULSE", "SWITCH", K::SWITCH, H::RACK_POLY_PULSE, F::PULSE, 4, PULSES),
    split("SAW", "SWITCH", K::SWITCH, H::RACK_POLY_SAW, F::SAW, 2, OFF_ON),
    slider("SUB", "SUB", H::RACK_POLY_SUB),
    slider("NOISE", "NOISE", H::RACK_NOISE),

    digit("HPF", "SWITCH", K::SLIDER, H::RACK_POLY_HPF, 4, 1, 4),

    slider("CUTOFF", "CUTOFF", H::RACK_CUTOFF),
    slider("RESO", "RESO", H::RACK_RESO),
    slider("ENV", "ENV", H::RACK_POLY_ENV),
    slider("LFO", "LFOVCF", H::RACK_POLY_LFOVCF),
    slider("KYBD", "KYBD", H::RACK_KYBD),

    digit("VCA", "SWITCH", K::SWITCH, H::RACK_VCA, 0, 8, 2, VCA_MODES),

    slider("ATK", "ATK", H::RACK_ATTACK),
    slider("DEC", "DEC", H::RACK_DECAY),
    slider("SUS", "SUS", H::RACK_SUSTAIN),
    slider("REL", "REL", H::RACK_RELEASE),
};
const RackSection POLY_SECTIONS[] = {{"LFO", 0, 2}, {"DCO", 0, 6}, {"HPF", 1, 1},
                                     {"VCF", 1, 5}, {"VCA", 1, 1}, {"ENV", 2, 4}};

// ─── MONO: modulator, VCO and mixer above; glide at the left, then VCF, VCA and envelope ─────────

const RackControl MONO[] = {
    slider("LFO", "LFO", H::RACK_LFO_RATE),
    digit("WAVE", "SW", K::SWITCH, H::RACK_MONO_WAVE, 4, 1, 4, WAVES),
    knob("MOD", "MOD", H::RACK_MONO_MOD, MOD_ENDS),

    split("PWM", "PW", K::SWITCH, H::RACK_MONO_PWM, F::PW_SOURCE, 3, PW_FROM),
    split("PW", "PW", K::SLIDER, H::RACK_MONO_PW, F::PW_AMOUNT, 0),

    digit("PULSE", "OSC", K::SLIDER, H::RACK_MONO_PULSE, 0, 1, 16),
    digit("SAW", "OSC", K::SLIDER, H::RACK_MONO_SAW, 4, 1, 16),
    split("SUB", "SUB", K::SLIDER, H::RACK_MONO_SUB, F::SUB_LEVEL, 0),
    split("TYPE", "SUB", K::SWITCH, H::RACK_MONO_SUBTYPE, F::SUB_TYPE, 3, SUBS),
    slider("NOISE", "NOISE", H::RACK_NOISE),

    knob("PORTA", "PORTA", H::RACK_MONO_PORTA),

    slider("CUTOFF", "CUTOFF", H::RACK_CUTOFF),
    slider("RESO", "RESO", H::RACK_RESO),
    slider("ENV", "ENV", H::RACK_MONO_ENV),
    slider("KYBD", "KYBD", H::RACK_KYBD),

    digit("VCA", "SW", K::SWITCH, H::RACK_VCA, 0, 3, 2, VCA_MODES),

    digit("TRIG", "SW", K::SWITCH, H::RACK_MONO_TRIG, 0, 1, 3, TRIGS),
    slider("ATK", "ATTACK", H::RACK_ATTACK),
    slider("DEC", "DECAY", H::RACK_DECAY),
    slider("SUS", "SUSTN", H::RACK_SUSTAIN),
    slider("REL", "RELSE", H::RACK_RELEASE),
};
const RackSection MONO_SECTIONS[] = {{"MODULATOR", 0, 3}, {"VCO", 0, 2}, {"MIXER", 0, 5}, {"GLIDE", 1, 1},
                                     {"VCF", 1, 4},       {"VCA", 1, 1}, {"ENV", 2, 5}};

// ─── The fourth engine: DCO, then VCF, VCA, LFO and the display, then the envelope ───────────────

const RackControl DCO_SYNTH[] = {
    digit("LFO", "LFO", K::SLIDER, H::RACK_LFO_PITCH, 0, 1, 16),
    digit("ENV", "DEPTH", K::SLIDER, H::RACK_HV_DCOENV, 0, 1, 16),
    digit("INV", "WAVE", K::SWITCH, H::RACK_HV_INV, 4, 4, 2, POLARITY),
    slider("PW", "PW", H::RACK_HV_PW),
    slider("PWM", "PWM", H::RACK_HV_PWM),
    digit("PULSE", "WAVE", K::SLIDER, H::RACK_HV_PULSE, 4, 1, 4),
    digit("SAW", "WAVE", K::SLIDER, H::RACK_HV_SAW, 0, 1, 6),
    digit("SUB", "SUB", K::SLIDER, H::RACK_HV_SUB, 4, 1, 6),
    digit("LVL", "SUB", K::SLIDER, H::RACK_HV_SUBLEVEL, 0, 1, 4),
    digit("NOISE", "HPF.NS", K::SLIDER, H::RACK_HV_NOISE, 4, 1, 4),

    digit("HPF", "HPF.NS", K::SLIDER, H::RACK_HV_HPF, 0, 1, 4),
    slider("CUTOFF", "CUTOFF", H::RACK_CUTOFF),
    slider("RESO", "RESO", H::RACK_RESO),
    digit("ENV", "DEPTH", K::SLIDER, H::RACK_HV_VCFENV, 4, 1, 16),

    digit("VCA", "SUB", K::SWITCH, H::RACK_VCA, 4, 6, 2, VCA_MODES),

    digit("RATE", "LFO", K::SLIDER, H::RACK_LFO_RATE, 4, 1, 16),

    slider("T1", "T1", H::RACK_HV_T1),
    slider("L1", "L1", H::RACK_HV_L1),
    slider("T2", "T2", H::RACK_HV_T2),
    slider("L2", "L2", H::RACK_HV_L2),
    slider("T3", "T3", H::RACK_HV_T3),
    slider("L3", "L3", H::RACK_HV_L3),
    slider("T4", "T4", H::RACK_HV_T4),
};
const RackSection DCO_SECTIONS[] = {{"DCO", 0, 10}, {"VCF", 1, 4}, {"VCA", 1, 1},
                                    {"LFO", 1, 1},  {"", 1, 0},    {"ENV", 2, 7}};

template <size_t C, size_t S>
constexpr RackPanel panel(const char* kind, const RackControl (&c)[C], const RackSection (&s)[S]) {
    return {kind, c, static_cast<int>(C), s, static_cast<int>(S), s[S - 1].row + 1};
}

// ─── The geometry ────────────────────────────────────────────────────────────────────────────────

constexpr int PLATE_X      = 22;    // between the rack's ears
constexpr int PLATE_W      = DESIGN_W - 2 * PLATE_X;
constexpr int ROWS_TOP     = 56;    // under the name plate
constexpr int ROWS_BOTTOM  = 448;   // over the key line
constexpr int SECTION_HEAD = 18;    // a section's title strip
constexpr int SECTION_PAD  = 8;     // between two sections
constexpr int DISPLAY_W    = 150;
constexpr int CELL_MAX_W   = 110;
constexpr int PX           = 3;     // the art's pixel

struct Row {
    int first;   // index of the row's first control
    int count;
};

Row row_of_controls(const RackPanel& p, int row) {
    Row r{0, 0};
    for (int i = 0; i < p.sectionCount; ++i) {
        if (p.sections[i].row < row) r.first += p.sections[i].count;
        if (p.sections[i].row == row) r.count += p.sections[i].count;
    }
    return r;
}

// Calls f(section, rect) for every section of the panel; the rect includes the title strip.
template <class Fn>
void for_sections(const RackPanel& p, Fn f) {
    const int rowH = (ROWS_BOTTOM - ROWS_TOP) / p.rows;
    for (int row = 0; row < p.rows; ++row) {
        int sections = 0, displays = 0;
        for (int i = 0; i < p.sectionCount; ++i) {
            if (p.sections[i].row != row) continue;
            ++sections;
            if (p.sections[i].count == 0) ++displays;
        }
        const Row r     = row_of_controls(p, row);
        const int free  = PLATE_W - (sections - 1) * SECTION_PAD - displays * DISPLAY_W;
        const int cellW = std::min(CELL_MAX_W, free / std::max(1, r.count));
        // A short row stands in the middle.
        int x = PLATE_X + (free - cellW * r.count) / 2;
        for (int i = 0; i < p.sectionCount; ++i) {
            const RackSection& s = p.sections[i];
            if (s.row != row) continue;
            const int w = s.count > 0 ? s.count * cellW : DISPLAY_W;
            f(s, RackRect{x, ROWS_TOP + row * rowH, w, rowH - 4});
            x += w + SECTION_PAD;
        }
    }
}

// ─── The parameter a control reads ───────────────────────────────────────────────────────────────

int param_index(const synth::va::Engine& e, const char* name) {
    for (int i = 0; i < e.paramCount; ++i)
        if (std::strcmp(e.params[i].name, name) == 0) return i;
    return -1;
}

struct Bound {
    const synth::va::Engine* engine = nullptr;
    const RackControl*       control = nullptr;
    int                      param = -1;
    uint8_t                  byte = 0, top = 0, def = 0;

    explicit operator bool() const { return param >= 0; }
    int value() const { return rack_get(*control, byte, top); }
    int count() const { return rack_count(*control, byte, top); }
};

Bound bind(const songcore::Instrument& ins, int index) {
    Bound b;
    const int va = songcore::va_engine_index(ins.instrumentType);
    if (va < 0) return b;
    const synth::va::Engine& e = synth::va::engine(va);
    const RackPanel&         p = rack_panel(va);
    if (index < 0 || index >= p.controlCount) return b;
    b.engine  = &e;
    b.control = &p.controls[index];
    b.param   = param_index(e, b.control->param);
    if (b.param < 0) return b;
    b.byte = static_cast<uint8_t>(songcore::va_value(ins, e, b.param));
    b.top  = e.params[b.param].top;
    b.def  = e.params[b.param].def;
    return b;
}

// What a knob's or a slider's value reads: two digits for a byte, one for a hex digit.
std::string value_text(const RackControl& c, int value, int count) {
    if (c.names != nullptr && c.kind == RackKind::SWITCH) return c.names[value];
    return count > 16 ? hex2(value) : hex1(value);
}

// ─── Drawing ─────────────────────────────────────────────────────────────────────────────────────

void centred(Canvas& c, const std::string& text, int cx, int y, Argb color, TextSize size) {
    c.label(text, cx - c.text_width(c.cased(text), size) / 2, y, color, size);
}

// A disc of PX squares.
void disc(Canvas& c, int cx, int cy, int r, Argb color) {
    for (int dy = -r; dy < r; dy += PX) {
        const double mid  = dy + PX / 2.0;
        const int    half = static_cast<int>(std::sqrt(std::max(0.0, r * static_cast<double>(r) - mid * mid)) / PX + 0.5) * PX;
        c.fill_rect(cx - half, cy + dy, 2 * half, PX, color);
    }
}

// `turn` 0..1, over 270 degrees from the lower left.
void draw_knob(Canvas& c, int cx, int cy, int r, double turn, bool centre_mark, const Theme& t) {
    constexpr double PI = 3.14159265358979323846;
    disc(c, cx, cy, r, t.textParam);
    disc(c, cx, cy, r - PX, t.textValue);
    const auto dot = [&](double at, int radius, Argb color) {
        const double a = (-135.0 + 270.0 * at) * PI / 180.0;
        c.fill_rect(cx + static_cast<int>(std::lround(std::sin(a) * radius)) - 1,
                    cy - static_cast<int>(std::lround(std::cos(a) * radius)) - 1, PX, PX, color);
    };
    for (int d = r / 4; d < r - 1; d += 2) dot(turn, d, t.background);
    dot(0.0, r + 2 * PX, t.textEmpty);
    dot(1.0, r + 2 * PX, t.textEmpty);
    if (centre_mark) dot(0.5, r + 2 * PX, t.textEmpty);
}

// A slot `h` high with its cap; `pos` 0..1 from the bottom.
void draw_slider(Canvas& c, int cx, int y, int h, double pos, const Theme& t) {
    constexpr int CAP_H = 9;
    c.fill_rect(cx - PX, y, 2 * PX, h, t.textEmpty);
    for (int i = 0; i <= 4; ++i) c.fill_rect(cx - 15, y + CAP_H / 2 + i * (h - CAP_H) / 4, 6, 1, t.textEmpty);
    const int capY = y + static_cast<int>(std::lround((1.0 - pos) * (h - CAP_H)));
    c.fill_rect(cx - 12, capY, 24, CAP_H, t.textValue);
    c.fill_rect(cx - 12, capY + CAP_H / 2 - 1, 24, PX, t.textParam);
}

// The positions stacked, the first at the bottom, so A+UP moves the lamp up.
void draw_switch(Canvas& c, const RackRect& cell, int top, int height, const RackControl& control,
                 int value, bool cursor, const Theme& t) {
    constexpr int PITCH = 16, LAMP = 6, GAP = 3;
    int widest = 0;
    for (int i = 0; i < control.count; ++i)
        widest = std::max(widest, c.text_width(c.cased(control.names[i]), TextSize::SMALL));
    const int x = cell.x + (cell.w - LAMP - GAP - widest) / 2;
    int       y = top + (height - control.count * PITCH) / 2;
    for (int i = control.count - 1; i >= 0; --i, y += PITCH) {
        const bool on = i == value;
        if (on && cursor)
            c.fill_rect(x - 2, y, LAMP + GAP + widest + 4, PITCH - 1, t.rowCursor);
        const Argb ink = on && cursor ? cursor_cell_ink(t) : on ? t.textValue : t.textEmpty;
        c.fill_rect(x, y + 4, LAMP, LAMP, on ? (cursor ? ink : t.rowCursor) : t.textEmpty);
        c.label(control.names[i], x + LAMP + GAP, y + 2, on ? ink : t.textParam, TextSize::SMALL);
    }
}

void draw_control(Canvas& c, const RackRect& cell, const Bound& b, bool cursor, const Theme& t) {
    const RackControl& control = *b.control;
    const int          cx      = cell.x + cell.w / 2;
    const int          value   = b.value();
    const int          count   = b.count();
    const double       at      = count > 1 ? static_cast<double>(value) / (count - 1) : 0.0;

    if (cursor) c.stroke_rect(cell.x + 1, cell.y, cell.w - 2, cell.h, t.rowCursor, 2);
    centred(c, control.label, cx, cell.y + 4, cursor ? cursor_mark_ink(t) : t.textParam, TextSize::SMALL);

    const int top    = cell.y + 17;
    const int valueY = cell.y + cell.h - ROW_HEIGHT - 2;
    const int height = valueY - top - 2;

    if (control.kind == RackKind::SWITCH) {
        draw_switch(c, cell, top, height + ROW_HEIGHT, control, value, cursor, t);
        return;
    }
    if (control.kind == RackKind::KNOB) {
        const int r  = std::min({cell.w / 2 - 9, height / 2 - 9, 33});
        const int cy = top + height / 2;
        draw_knob(c, cx, cy, r, at, control.param == std::string("MOD") || control.param == std::string("TUNE"), t);
        if (control.names != nullptr) {
            const int y = cy + r + 2;
            c.label(control.names[0], cell.x + 5, y, t.textEmpty, TextSize::SMALL);
            c.label(control.names[1],
                    cell.x + cell.w - 5 - c.text_width(c.cased(control.names[1]), TextSize::SMALL), y,
                    t.textEmpty, TextSize::SMALL);
        }
    } else {
        draw_slider(c, cx, top, height, at, t);
    }
    const std::string text = value_text(control, value, count);
    draw_cursor_cell(c, text, cx - c.text_width(text) / 2, valueY + TEXT_PADDING, cursor, t.textValue, t);
}

// The Alpha Juno's window and its big dial: the control under the cursor.
void draw_display(Canvas& c, const RackRect& r, const Bound& b, const Theme& t) {
    c.fill_rect(r.x, r.y + SECTION_HEAD, r.w, r.h - SECTION_HEAD, t.rowEvery4th);
    c.stroke_rect(r.x, r.y + SECTION_HEAD, r.w, r.h - SECTION_HEAD, t.textParam, 2);
    if (!b) return;
    const int value = b.value(), count = b.count();
    const int top   = r.y + SECTION_HEAD;
    c.fill_rect(r.x + 6, top + 8, 76, 48, t.background);
    c.label(b.control->label, r.x + 10, top + 14, t.textTitle, TextSize::SMALL);
    c.text(value_text(*b.control, value, count), r.x + 10, top + 34, t.vizWave);
    draw_knob(c, r.x + r.w - 34, top + 36, 24, count > 1 ? static_cast<double>(value) / (count - 1) : 0.0,
              false, t);
}

void draw_ears(Canvas& c, const Theme& t) {
    for (const int x : {0, DESIGN_W - 18}) {
        c.fill_rect(x, 0, 18, DESIGN_H, t.rowEvery4th);
        c.fill_rect(x == 0 ? 17 : x, 0, 1, DESIGN_H, t.textParam);
        for (const int y : {18, 150, DESIGN_H - 165, DESIGN_H - 33}) {   // the screws
            disc(c, x + 9, y + 6, 6, t.textParam);
            c.fill_rect(x + 5, y + 5, 9, 2, t.background);
        }
    }
}

}  // namespace

const RackPanel& rack_panel(int engine) {
    static const RackPanel PANELS[] = {panel("BASS LINE", ACID, ACID_SECTIONS),
                                       panel("POLY SYNTH", POLY, POLY_SECTIONS),
                                       panel("MONO SYNTH", MONO, MONO_SECTIONS),
                                       panel("DCO SYNTH", DCO_SYNTH, DCO_SECTIONS)};
    static_assert(std::size(PANELS) == synth::va::ENGINES, "a panel per engine");
    return PANELS[std::max(0, std::min(engine, synth::va::ENGINES - 1))];
}

RackRect rack_cell(int engine, int index) {
    const RackPanel& p = rack_panel(engine);
    RackRect         out{0, 0, 0, 0};
    int              first = 0;
    // The sections' controls are numbered in the order of the sections, which is the rows' order.
    for_sections(p, [&](const RackSection& s, const RackRect& r) {
        if (index >= first && index < first + s.count) {
            const int w = r.w / s.count;
            out         = {r.x + (index - first) * w, r.y + SECTION_HEAD, w, r.h - SECTION_HEAD};
        }
        first += s.count;
    });
    return out;
}

int rack_move(int engine, int index, int dr, int dc) {
    const RackPanel& p = rack_panel(engine);
    index              = std::max(0, std::min(index, p.controlCount - 1));
    int row = 0;
    while (index >= row_of_controls(p, row).first + row_of_controls(p, row).count) ++row;
    const Row here = row_of_controls(p, row);

    if (dc != 0) return std::max(here.first, std::min(index + dc, here.first + here.count - 1));
    if (dr == 0) return index;

    const Row  to     = row_of_controls(p, (row + dr + p.rows) % p.rows);
    const auto centre = [engine](int i) {
        const RackRect r = rack_cell(engine, i);
        return r.x + r.w / 2;
    };
    int best = to.first;
    for (int i = to.first; i < to.first + to.count; ++i)
        if (std::abs(centre(i) - centre(index)) < std::abs(centre(best) - centre(index))) best = i;
    return best;
}

int rack_get(const RackControl& c, uint8_t byte, uint8_t top) {
    const int low  = byte & 15;
    const int code = byte & 7;   // POLY's waveform number
    switch (c.field) {
        case RackField::BITS: {
            if (c.mask == 0xFF) return std::min(byte, top);
            const int d = std::min((byte >> c.shift) & c.mask, (top >> c.shift) & c.mask);
            return (d / c.unit) % c.count;
        }
        case RackField::SAW:       return (low & 1) == 0 ? 1 : 0;   // 0 2 4 6
        case RackField::PULSE:     return code == 0 || code == 7 ? 0 : (code + 1) / 2;
        case RackField::PW_SOURCE: return byte < 0x80 ? 0 : byte < 0xC0 ? 1 : 2;
        case RackField::PW_AMOUNT: return byte < 0x80 ? byte : byte & 0x3F;
        case RackField::SUB_TYPE:  return std::min(byte / 85, 2);
        case RackField::SUB_LEVEL: return byte - 85 * std::min(byte / 85, 2);
    }
    return 0;
}

int rack_count(const RackControl& c, uint8_t byte, uint8_t top) {
    switch (c.field) {
        case RackField::PW_AMOUNT: return byte < 0x80 ? 0x80 : 0x40;
        case RackField::SUB_LEVEL: return byte < 170 ? 85 : 86;
        default:                   return c.count > 0 ? c.count : top + 1;
    }
}

uint8_t rack_set(const RackControl& c, uint8_t byte, uint8_t top, int value) {
    value = std::max(0, std::min(value, rack_count(c, byte, top) - 1));
    const auto waveform = [byte](int saw, int pulse) {
        const int code = pulse == 0 ? (saw ? 0 : 7) : 2 * pulse - 1 + saw;
        return static_cast<uint8_t>((byte & ~7) | code);
    };
    const RackControl sawOf   = split("", "", RackKind::SWITCH, HelpTopic::NONE, RackField::SAW, 2);
    const RackControl pulseOf = split("", "", RackKind::SWITCH, HelpTopic::NONE, RackField::PULSE, 4);
    switch (c.field) {
        case RackField::BITS: {
            if (c.mask == 0xFF) return static_cast<uint8_t>(value);
            int d = std::min((byte >> c.shift) & c.mask, (top >> c.shift) & c.mask);
            d += (value - (d / c.unit) % c.count) * c.unit;
            return static_cast<uint8_t>((byte & ~(c.mask << c.shift)) | (d << c.shift));
        }
        case RackField::SAW:   return waveform(value, rack_get(pulseOf, byte, top));
        case RackField::PULSE: return waveform(rack_get(sawOf, byte, top), value);
        case RackField::PW_SOURCE: {
            // The slider stays where it stands: by hand it has 80 steps, by the LFO or envelope 40.
            const bool byHand = byte < 0x80;
            if (value == 0) return static_cast<uint8_t>(byHand ? byte : (byte & 0x3F) << 1);
            return static_cast<uint8_t>((value == 1 ? 0x80 : 0xC0) | (byHand ? byte >> 1 : byte & 0x3F));
        }
        case RackField::PW_AMOUNT:
            return static_cast<uint8_t>(byte < 0x80 ? value : (byte & 0xC0) | value);
        case RackField::SUB_TYPE:
            return static_cast<uint8_t>(85 * value + std::min(byte - 85 * std::min(byte / 85, 2), value < 2 ? 84 : 85));
        case RackField::SUB_LEVEL:
            return static_cast<uint8_t>(85 * std::min(byte / 85, 2) + value);
    }
    return byte;
}

CursorContext rack_context(const songcore::Instrument& ins, int index) {
    const Bound b = bind(ins, index);
    if (!b) return cc::none();
    const int     count = b.count();
    CursorContext c     = cc::hex_byte(b.value(), 0, count - 1, -1, false, false, false,
                                       rack_get(*b.control, b.def, b.top));
    // A+UP / A+DOWN: 16 on a byte, 4 on a hex digit, 1 on a switch.
    c.largeStep = count > 16 ? 16 : count > 8 ? 4 : 1;
    return c;
}

bool rack_edit(songcore::Instrument& ins, int index, const InputAction& action) {
    const Bound b = bind(ins, index);
    if (!b || action.type != ActionType::SET_VALUE) return false;
    songcore::va_set(ins, *b.engine, b.param, rack_set(*b.control, b.byte, b.top, action.value));
    return true;
}

HelpTopic rack_topic(const songcore::Instrument& ins, int index) {
    const Bound b = bind(ins, index);
    return b ? b.control->help : HelpTopic::NONE;
}

void RackModule::draw(Canvas& c, const songcore::Instrument& ins, int cursor, const Theme& t) const {
    c.fill_rect(0, 0, WIDTH, HEIGHT, t.background);
    draw_ears(c, t);

    const int va = songcore::va_engine_index(ins.instrumentType);
    if (va < 0) return;
    const synth::va::Engine& e = synth::va::engine(va);
    const RackPanel&         p = rack_panel(va);

    // The name plate. ONE HAND's locks take the right end of its second line.
    const std::string name = e.name;
    c.text(name, PLATE_X + 4, 10, t.textTitle);
    c.label(p.kind, PLATE_X + 4 + c.text_width(name) + 2 * CHAR_W, 10, t.textParam);
    std::string who = c.cased("INSTRUMENT ") + hex2(ins.id);
    if (!songcore::instrument_has_default_name(ins)) who += "  " + Canvas::clip_text(ins.name, 12);
    c.text(who, PLATE_X + 4, 30, t.textValue);
    c.fill_rect(PLATE_X, ROWS_TOP - 4, PLATE_W, 2, t.textTitle);

    int first = 0;
    for_sections(p, [&](const RackSection& s, const RackRect& r) {
        if (s.count == 0) {
            draw_display(c, r, bind(ins, cursor), t);
            return;
        }
        // The title, on a line across its section.
        c.fill_rect(r.x + 2, r.y + 8, r.w - 4, 1, t.textEmpty);
        const int w = c.text_width(c.cased(s.title), TextSize::SMALL);
        c.fill_rect(r.x + (r.w - w) / 2 - 4, r.y + 3, w + 8, 11, t.background);
        centred(c, s.title, r.x + r.w / 2, r.y + 3, t.textTitle, TextSize::SMALL);
        for (int i = first; i < first + s.count; ++i) {
            const Bound b = bind(ins, i);
            if (b) draw_control(c, rack_cell(va, i), b, i == cursor, t);
        }
        first += s.count;
    });

    c.fill_rect(PLATE_X, ROWS_BOTTOM + 2, PLATE_W, 2, t.textTitle);
    centred(c, "A+D-PAD CHANGE  B BACK  START PLAY  SELECT HELP", WIDTH / 2, ROWS_BOTTOM + 12, t.textParam,
            TextSize::SMALL);
}

}  // namespace pt::ui
