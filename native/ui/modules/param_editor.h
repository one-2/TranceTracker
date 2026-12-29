#pragma once

// PARAM: a phrase's 16 steps, each with one slot for its parameter changes (songcore/param_lock.h), how
// many it holds and what they are. It stands where PHRASE does, right of its last column.

#include <functional>

#include "songcore/model.h"
#include "ui/canvas.h"
#include "ui/playhead.h"
#include "ui/theme.h"

namespace pt::ui {

struct ParamEditorState {
    const songcore::Phrase&  phrase;
    const songcore::Project* project = nullptr;
    int                      cursorRow = 0;
    int                      currentInstrument = 0;   // for a phrase with no note
    TrackPlayhead            playheads[8] = {};
    bool                     selectionMode = false;
    std::function<bool(int, int)> isCellSelected = [](int, int) { return false; };
    Theme                    theme = theme_classic();
};

class ParamEditorModule {
public:
    static constexpr int WIDTH  = 510;
    static constexpr int HEIGHT = 392;

    void draw(Canvas& c, int x, int y, const ParamEditorState& s) const;
};

}  // namespace pt::ui
