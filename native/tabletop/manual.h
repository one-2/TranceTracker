#pragma once

// TABLETOP's manual: one page for each major screen. SELECT shows the help, SELECT again the page of
// the screen; ←/→ turns pages, B closes. A page's controls are pieces of help lines (ui/help_text.h),
// which keys_test presses: manual_test checks that each still stands there.

#include "tabletop/state.h"
#include "ui/canvas.h"
#include "ui/help_topic.h"

namespace pt::tabletop {

enum class Page { TABLE, SHELF, BOOM, CRATE, SYNTH, AUTOMATION, QUADKEY, MINIKEY, ORBIT, KNOB_ROW, DESK, LIVE, CABLES, BOXES, COUNT };
inline constexpr int PAGES = static_cast<int>(Page::COUNT);
inline constexpr int PAGE_CONTROLS = 8;

// `chord` and `words` stand together, a space between, in a control line of `topic`.
struct ManualControl {
    pt::ui::HelpTopic topic = pt::ui::HelpTopic::NONE;
    const char*       chord = nullptr;
    const char*       words = nullptr;
    const char*       on    = nullptr;   // what it works on, printed before the words
};

struct ManualPage {
    const char*   title;
    const char*   words;   // one line under the title
    ManualControl controls[PAGE_CONTROLS];
};

const ManualPage& manual_page(int page);
// The page of the screen that is up.
Page page_of(const State& s);
void draw_manual(pt::ui::Canvas& c, int page);

}  // namespace pt::tabletop
