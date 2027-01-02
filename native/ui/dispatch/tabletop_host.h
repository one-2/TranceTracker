#pragma once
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
    virtual void tabletop_open_desk() = 0;
    virtual bool tabletop_common(Gesture g) = 0;
    virtual void tabletop_save_layout() = 0;

  protected:
    ~Host() = default;
};

}  // namespace pt::ui
