#include "ui/modules/take_dialog.h"

#include <algorithm>
#include <cstdio>

#include "ui/helpers.h"

namespace pt::ui {

namespace {

constexpr int CONTENT_PAD = 8, PAD_X = 14, TITLE_GAP = 8;
constexpr int BOX_W = 560;
// The title, the file, the note, a gap, then the three rows and the result.
constexpr int BOX_H = 2 * CONTENT_PAD + 7 * ROW_HEIGHT + TITLE_GAP;
constexpr int BOX_X = (DESIGN_W - BOX_W) / 2;
constexpr int BOX_Y = (DESIGN_H - BOX_H) / 2;
constexpr int LABEL_X = BOX_X + PAD_X;
constexpr int VALUE_X = LABEL_X + 7 * CHAR_W;
constexpr int NAME_CHARS = (BOX_W - 2 * PAD_X) / CHAR_W;

static_assert(BOX_H + 2 * (MODAL_BORDER - 1) <= DESIGN_H, "the take popup is taller than the screen");

std::string megabytes(long long bytes) {
    char out[32];
    std::snprintf(out, sizeof(out), "%.1f MB", static_cast<double>(bytes) / 1000000.0);
    return out;
}

}  // namespace

void draw_take_dialog(Canvas& c, const TakeDialogState& s, const Theme& t) {
    if (!s.isOpen) return;

    c.reset_clip();
    draw_modal_backdrop(c);
    draw_modal_box(c, BOX_X, BOX_Y, BOX_W, BOX_H, t);

    int        y       = BOX_Y + CONTENT_PAD + TEXT_PADDING;
    const auto centred = [&](const std::string& text, Argb color) {
        c.text(text, BOX_X + (BOX_W - c.text_width(text)) / 2, y, color);
    };

    centred(c.cased(s.recorded ? "RECORDED" : "RENDERED"), t.textTitle);
    y += ROW_HEIGHT;
    if (!s.files.empty()) {
        const size_t      slash = s.files[0].find_last_of('/');
        const std::string name  = s.files[0].substr(slash == std::string::npos ? 0 : slash + 1);
        const std::string more  = s.files.size() > 1 ? " +" + std::to_string(s.files.size() - 1) : "";
        centred(c.fit_text(name, NAME_CHARS - static_cast<int>(more.size()), false) + more, t.textValue);
    }
    y += ROW_HEIGHT;
    centred(c.cased(s.note), 0xFFFF0000);
    y += ROW_HEIGHT + TITLE_GAP;

    const auto row = [&](TakeRow r, const char* name, const std::string& detail) {
        const bool works = take_row_works(s, r);
        draw_cursor_cell(c, c.cased(name), LABEL_X, y, s.cursorRow == static_cast<int>(r) && !s.converting,
                         works ? t.textValue : t.textEmpty, t);
        c.text(c.cased(detail), VALUE_X, y, works ? t.textParam : t.textEmpty);
        y += ROW_HEIGHT;
    };
    row(TakeRow::WAV, "WAV", megabytes(s.wavBytes));
    row(TakeRow::MP3, "MP3", s.kbps > 0 ? std::to_string(s.kbps) + " KBPS" : s.noMp3);
    row(TakeRow::CLOSE, "CLOSE", "");

    if (s.converting)
        centred(c.cased("CONVERTING ") + std::to_string(std::clamp(static_cast<int>(s.progress * 100.0f), 0, 100)) + "%",
                t.textValue);
    else
        centred(c.cased(s.result), t.textValue);
}

}  // namespace pt::ui
