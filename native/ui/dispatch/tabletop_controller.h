#pragma once

// TABLETOP's buttons and what they do to the song. Its functions are in layers/tabletop*.cpp. It knows
// the app only through `Host` (tabletop_host.h).

#include "songcore/host.h"
#include "tabletop/state.h"
#include "ui/app_state.h"
#include "ui/dispatch/gesture.h"
#include "ui/dispatch/step.h"
#include "ui/dispatch/tabletop_host.h"
#include "ui/filesystem.h"

namespace pt::ui {

using songcore::Chain;
using songcore::Instrument;
using songcore::Note;
using songcore::Phrase;
using songcore::Project;

class TabletopController {
  public:
    explicit TabletopController(Host& app) : app_(app), s_(app.state()), host_(app.song()), files_(app.files()) {}

    void          tabletop_box_turn(int by, bool reset);
    void          tabletop_orbit_write(int lane, pt::tabletop::Ring ring, bool confirmed);

  private:
    friend class InputDispatcher;   // until every file has moved

    Host& app_;
    // The names the moved code has for them.
    AppState&               s_;
    songcore::SongcoreHost& host_;
    FileSystem&             files_;

    // The app's own.
    void mark_modified() { app_.mark_modified(); }

    // Not moved yet.
    void tabletop_to_project() { app_.tabletop_to_project(); }
    int tabletop_instrument(int device = -1) { return app_.tabletop_instrument(device); }
    void tabletop_hear() { app_.tabletop_hear(); }
    songcore::PhraseStep* tabletop_hit_step(int device, int slot, int voice, int pattern, int at, int length) { return app_.tabletop_hit_step(device, slot, voice, pattern, at, length); }
    void tabletop_to_table() { app_.tabletop_to_table(); }
    void tabletop_open_desk() { app_.tabletop_open_desk(); }
    bool tabletop_common(Gesture g) { return app_.tabletop_common(g); }
    void tabletop_save_layout() { app_.tabletop_save_layout(); }
    int tabletop_pad_instrument(int pad, int device = -1, const std::string& file = {}) { return app_.tabletop_pad_instrument(pad, device, file); }
    void tabletop_swing(int by, bool reset) { app_.tabletop_swing(by, reset); }
    void tabletop_set_length(int length) { app_.tabletop_set_length(length); }
    void tabletop_pattern(int pattern) { app_.tabletop_pattern(pattern); }
    void tabletop_record_switch() { app_.tabletop_record_switch(); }
    void tabletop_rec_gesture(Gesture g) { app_.tabletop_rec_gesture(g); }
    void tabletop_undo() { app_.tabletop_undo(); }

    void          tabletop_first_steps();

    // The effect boxes (layers/tabletop_boxes.cpp).
    void          tabletop_place_box(int type);
    void          tabletop_rack_gesture(Gesture g);
    void          tabletop_box_gesture(Gesture g);
    void          tabletop_box_eq(int by, bool reset, bool step);
    void          tabletop_open_insert();             // A on a strip's insert jack
    void          tabletop_fit_insert(int type);      // from the shelf into the jack
    void          tabletop_take_insert();             // the box out of the jack under the cursor
    void          tabletop_write_insert(int at, const songcore::Insert& box);
    void          tabletop_insert_turn(int by, bool reset);
    void          tabletop_insert_gesture(Gesture g);
    void          tabletop_orbit_gesture(Gesture g);
};

}  // namespace pt::ui
