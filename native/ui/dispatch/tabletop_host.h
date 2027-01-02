#pragma once
#include "songcore/model.h"
#include "tabletop/state.h"
#include <string>
#include <vector>
#include <map>
#include "ui/dispatch/gesture.h"

// What TABLETOP's controller (tabletop_controller.h) asks of the app around it: the three things it
// works on, and what only the app can do. Today the app is `InputDispatcher` (docs/SPLIT-TABLETOP.md).

namespace songcore {
class SongcoreHost;
}

namespace pt::ui {

struct AppState;
class FileSystem;

class Host {
  public:
    virtual AppState&               state() = 0;
    virtual songcore::SongcoreHost& song()  = 0;
    virtual FileSystem&             files() = 0;

    virtual void mark_modified()                   = 0;   // an edit: dirty, autosave, the sequencer
    virtual void before_long_operation()           = 0;   // keeps a playing song going through it
    virtual void toggle_mute_solo(bool solo)       = 0;
    virtual void toggle_tape()                     = 0;
    virtual bool live_row_armed(int songRow) const = 0;
    virtual void restore_full_playback()           = 0;
    virtual void on_r_combo_commit()               = 0;
    virtual void give_factory_soundfont(int id)    = 0;
    virtual void sliders_drop_device(int device)   = 0;   // a device left the table
    virtual bool offer_starter() const             = 0;   // the first opening lays a ready table

    // Not moved yet: these go as their files do.
    virtual void tabletop_to_project() = 0;
    virtual int tabletop_instrument(int device) = 0;
    virtual void tabletop_hear() = 0;
    virtual songcore::PhraseStep* tabletop_hit_step(int device, int slot, int voice, int pattern, int at, int length) = 0;
    virtual void tabletop_knob(int by, bool reset) = 0;
    virtual void tabletop_to_table() = 0;
    virtual void tabletop_open_desk() = 0;
    virtual bool tabletop_common(Gesture g) = 0;
    virtual void tabletop_save_layout() = 0;
    virtual int tabletop_pad_instrument(int pad, int device, const std::string& file) = 0;
    virtual void tabletop_swing(int by, bool reset) = 0;
    virtual void tabletop_set_length(int length) = 0;
    virtual void tabletop_pattern(int pattern) = 0;
    virtual int tabletop_record_device() const = 0;
    virtual void tabletop_record_switch() = 0;
    virtual void tabletop_rec_gesture(Gesture g) = 0;
    virtual bool tabletop_record_position(int track, int64_t frame, int& pattern, int& step, bool* round) = 0;
    virtual tabletop::Take& tabletop_record_take() = 0;
    virtual void tabletop_undo() = 0;

  protected:
    ~Host() = default;
};

}  // namespace pt::ui
