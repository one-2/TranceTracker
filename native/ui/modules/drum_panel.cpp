#include "ui/modules/drum_panel.h"

#include <string>

#include "songcore/drum_steps.h"
#include "ui/helpers.h"

namespace pt::ui {

namespace {

constexpr int NAME_X = 0, LEVEL_X = 42, KNOB_X = 82, KNOB_W = 40, STEP_X = 164;
constexpr int STEP_W = 20, BEAT_GAP = 4;
constexpr int step_x(int step) { return STEP_X + step * STEP_W + step / 4 * BEAT_GAP; }
static_assert(INSET + step_x(15) + CHAR_W <= DrumPanelModule::WIDTH, "sixteen steps fit");
constexpr int FOOT_Y = ROWS_Y + DRUM_ROWS * ROW_HEIGHT + SECTION_GAP;
static_assert(FOOT_Y + 3 * ROW_HEIGHT <= DrumPanelModule::HEIGHT, "three lines under the rows fit");

// What the cell under the cursor is, in words.
std::string about(const Canvas& c, const DrumPanelState& s) {
    const int row = s.cursor.row, col = s.cursor.column;
    const int step = col - DRUM_COL_STEP;
    if (row == 0) {
        if (col == DRUM_COL_LEVEL) return c.cased("ACCENT LEVEL ") + hex2(s.patch.accent);
        if (step >= 0) return c.cased("ACCENT, STEP ") + hex1(step);
        return c.cased("ACCENT");
    }
    const int v = row - 1;
    const synth::drums::VoiceDef& d = synth::drums::DEFS[v];
    const std::string name = synth::drums::voice_name(s.patch, v);
    if (step >= 0) return name + c.cased(", STEP ") + hex1(step);
    if (col == DRUM_COL_NAME) return name + c.cased((s.patch.mute >> v & 1) ? " IS MUTED" : " PLAYS");
    int k = 0;
    switch (drum_knob_at(v, col, k)) {
        case DrumKnob::LEVEL:  return name + c.cased(" LEVEL ") + hex2(s.patch.level[v]);
        case DrumKnob::TONE:
            return name + " " + c.cased(d.knob[k]) + " " + std::to_string(s.patch.knob[v][k] + 1) +
                   c.cased(" OF 5");
        case DrumKnob::SWITCH:
            return c.cased("SWITCH: ") + name + c.cased(" (") + (name == d.name ? d.other : d.name) +
                   c.cased(" IS THE OTHER)");
        case DrumKnob::NONE:   break;
    }
    return name;
}

}  // namespace

void DrumPanelModule::draw(Canvas& c, int x, int y, const DrumPanelState& s) const {
    const Theme& t = s.theme;
    c.fill_rect(x, y, WIDTH, HEIGHT, t.background);
    c.text(c.cased("BOOM ") + hex2(s.instrument) + c.cased("  PHRASE ") + hex2(s.phrase.id), x + INSET,
           y + TEXT_PADDING, t.textTitle);

    const int gx = x + INSET;
    const int hy = y + HEADER_Y + TEXT_PADDING;
    const int col = s.cursor.column;
    c.label("LV", gx + LEVEL_X, hy, header_color(col, DRUM_COL_LEVEL, DRUM_COL_LEVEL, t));
    for (int beat = 0; beat < 16; beat += 4)
        c.label(hex1(beat), gx + step_x(beat), hy,
                header_color(col - DRUM_COL_STEP, beat, beat + 3, t));
    // Where each track playing this phrase is now.
    for (const TrackPlayhead& ph : s.playheads)
        if (ph.phraseId == s.phrase.id && ph.step >= 0 && ph.step < 16)
            c.fill_rect(gx + step_x(ph.step), y + ROWS_Y - 3, 15, 3, t.textPlayhead);

    for (int row = 0; row < DRUM_ROWS; ++row) {
        const int  v     = row - 1;
        const int  textY = draw_grid_row(c, x, y, WIDTH, row, row == 0 ? 0 : 1, t);
        const bool muted = row > 0 && (s.patch.mute >> v & 1);
        const auto cur   = [&](int column) { return s.cursor.row == row && col == column; };
        RowCells cells(c, textY, t);

        cells.cell(row == 0 ? "AC" : synth::drums::voice_name(s.patch, v), gx + NAME_X, cur(DRUM_COL_NAME),
                   false, muted, s.cursor.row == row ? cursor_mark_ink(t) : t.textValue);
        cells.cell(row == 0 ? hex2(s.patch.accent) : hex2(s.patch.level[v]), gx + LEVEL_X,
                   cur(DRUM_COL_LEVEL), false, muted, t.textParam);
        for (int column = DRUM_COL_KNOB; column < DRUM_COL_STEP; ++column) {
            int k = 0;
            const DrumKnob knob = row == 0 ? DrumKnob::NONE : drum_knob_at(v, column, k);
            std::string text = "  ";
            bool dim = muted;
            if (knob == DrumKnob::TONE) text = std::to_string(s.patch.knob[v][k] + 1);
            if (knob == DrumKnob::SWITCH) {
                text = "SW";
                dim = muted || !(s.patch.other >> v & 1);
            }
            cells.cell(text, gx + KNOB_X + (column - DRUM_COL_KNOB) * KNOB_W, cur(column), false, dim,
                       t.textParam);
        }
        for (int i = 0; i < 16; ++i) {
            const songcore::PhraseStep& step = s.phrase.steps[static_cast<size_t>(i)];
            const int  mask     = songcore::drum_step_mask(step, s.instrument);
            const bool accented = mask != 0 && step.volume >= songcore::BOOM_ACCENT_VOLUME;
            const bool on       = row == 0 ? accented : (mask >> v & 1) != 0;
            // A step with another instrument's note on it is shown as taken.
            const char* mark = on ? (row == 0 ? "A" : "X")
                                  : songcore::drum_step_taken(step, s.instrument) ? "/" : "-";
            cells.cell(mark, gx + step_x(i), cur(DRUM_COL_STEP + i), false, !on || muted,
                       accented ? t.textTitle : t.textValue);
        }
    }

    const int fy = y + FOOT_Y + TEXT_PADDING;
    c.text(about(c, s), gx, fy, t.textValue);
    c.label("A: HIT/MUTE  A+ARROWS: KNOB", gx, fy + ROW_HEIGHT, t.textParam);
    c.label("B+L/R: PHRASE  B: BACK", gx, fy + 2 * ROW_HEIGHT, t.textParam);
}

}  // namespace pt::ui
