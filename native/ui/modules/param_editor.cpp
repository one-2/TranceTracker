#include "ui/modules/param_editor.h"

#include <string>

#include "songcore/param_lock.h"
#include "ui/helpers.h"
#include "ui/modules/rack.h"

namespace pt::ui {

using songcore::PhraseStep;

namespace {

// The row number (and the playhead beside it), the step's note and instrument, the slot, then what the
// slot holds.
constexpr GridCol COLS[] = {{1, 6 + CHAR_W}, {3, 14}, {2, 14}, {2, 14}, {0, 0}};
constexpr auto    LEFT   = column_lefts(COLS);

constexpr HeaderLabel HEADERS[] = {{"N", 1, 1}, {"I", 2, 2}, {"PA", 3, 3}};

constexpr int LIST_GLYPHS = 17;   // what is left of the module's width

// "CUTOFF 40 RESO A0": each change's control and value.
std::string changes_text(const PhraseStep& step) {
    std::string out;
    for (const auto& [key, value] : step.locks) {
        const RackControl* control = rack_key_control(key);
        if (!out.empty()) out += ' ';
        out += control ? control->label : key.substr(key.find(':') + 1);
        out += ' ';
        out += control && control->names && control->kind == RackKind::SWITCH && value >= 0 && value < control->count
                   ? std::string(control->names[value])
                   : songcore::hex2(value);
    }
    return out;
}

}  // namespace

void ParamEditorModule::draw(Canvas& c, int x, int y, const ParamEditorState& s) const {
    const Theme& t = s.theme;

    c.fill_rect(x, y, WIDTH, HEIGHT, t.background);

    const int titleY = y + TEXT_PADDING;
    c.text(c.cased("PARAM ") + hex2(s.phrase.id), x + INSET, titleY, t.textTitle);

    // The instrument whose panel the cursor's step opens.
    int ins = songcore::step_instrument(s.phrase, s.cursorRow);
    if (ins < 0) ins = s.currentInstrument;
    if (s.project && ins >= 0 && ins < static_cast<int>(s.project->instruments.size()))
        c.text(c.cased("INST ") + hex2(ins) + " " +
                   songcore::instrument_type_label(s.project->instruments[static_cast<size_t>(ins)].instrumentType),
               x + 190, titleY, t.textParam);

    draw_header(c, x + INSET, y, LEFT, HEADERS, 3, t);

    for (int i = 0; i < static_cast<int>(s.phrase.steps.size()); ++i) {
        const PhraseStep& step  = s.phrase.steps[static_cast<size_t>(i)];
        const int         textY = draw_grid_row(c, x, y, WIDTH, i, i, t);
        const auto        at    = [&](int col) { return x + INSET + LEFT[static_cast<size_t>(col)]; };

        const bool cur = i == s.cursorRow;
        const bool sel = s.selectionMode && s.isCellSelected(i, 1);

        RowCells cells(c, textY, t);
        cells.cell(hex1(i), at(0), false, false, false, row_number_ink(i, s.cursorRow, true, t));
        for (const TrackPlayhead& ph : s.playheads)
            if (ph.phraseId == s.phrase.id && ph.step == i) draw_playhead(c, at(0) + CHAR_W, textY, t);

        // The note and instrument are PHRASE's; here they only say where you are.
        const bool noNote = !songcore::step_has_note(step);
        c.text(songcore::note_name(step.note), at(1), textY,
               step.note == songcore::Note::EMPTY() ? t.textEmpty : t.textParam);
        c.text(hex2(step.instrument), at(2), textY, noNote ? t.textEmpty : t.textParam);

        const bool empty = step.locks.empty();
        cells.cell(empty ? "--" : hex2(static_cast<int>(step.locks.size())), at(3), cur, sel, empty, t.textValue);
        if (!empty) c.text(Canvas::clip_text(changes_text(step), LIST_GLYPHS), at(4), textY, t.textValue);
    }
}

}  // namespace pt::ui
