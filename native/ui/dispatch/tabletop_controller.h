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

    // ── TABLETOP's knob lanes (layers/tabletop_lanes.cpp): the synth on screen and the pattern its panel shows.
    // tabletop/knob_lanes.h has what to draw.
    void tabletop_overdub_switch();
    void tabletop_lane_lock(bool lock);      // locked: the pattern's length
    void tabletop_lane_length(int steps);    // 1..64, of an unlocked lane

    // One step by hand, on that step only: the next one goes back to what it had. `to` >= 0: that value.
    bool tabletop_lane_turn(int step, int knob, int by, bool reset, int to = -1);
    void tabletop_lane_clear(int step, int knob = -1);        // -1: every knob
    int  tabletop_lane_step(int device);     // the step of the lane that plays, -1: none
    bool tabletop_lane_records(int device) const;   // a knob turn goes on the step
    void          tabletop_box_turn(int by, bool reset);
    void          tabletop_record_tick();            // each frame: the loop's end, the take to SONG
    void          tabletop_wipe();       // SELECT+B, after its question
    void          tabletop_play_keys(int& instrument, int& track, int& voices) const;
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
    bool tabletop_drum_accent(int device, int pattern, int at) const { return app_.tabletop_drum_accent(device, pattern, at); }
    songcore::PhraseStep* tabletop_hit_step(int device, int slot, int voice, int pattern, int at, int length) { return app_.tabletop_hit_step(device, slot, voice, pattern, at, length); }
    void tabletop_knob(int by, bool reset) { app_.tabletop_knob(by, reset); }
    void tabletop_to_table() { app_.tabletop_to_table(); }
    void tabletop_open_desk() { app_.tabletop_open_desk(); }
    bool tabletop_common(Gesture g) { return app_.tabletop_common(g); }
    void tabletop_save_layout() { app_.tabletop_save_layout(); }
    int tabletop_pad_instrument(int pad, int device = -1, const std::string& file = {}) { return app_.tabletop_pad_instrument(pad, device, file); }
    void tabletop_clamp_page(int device) { app_.tabletop_clamp_page(device); }
    void tabletop_swing(int by, bool reset) { app_.tabletop_swing(by, reset); }
    void tabletop_set_length(int length) { app_.tabletop_set_length(length); }
    void tabletop_pattern(int pattern) { app_.tabletop_pattern(pattern); }
    bool tabletop_rests() const { return app_.tabletop_rests(); }
    void tabletop_seq_sync() { app_.tabletop_seq_sync(); }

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

    // Recording (layers/tabletop_record.cpp). The device on screen is the one armed.
    int           tabletop_record_device() const;    // -1: none on screen
    void          tabletop_record_switch();          // REC on or off
    void          tabletop_rec_gesture(Gesture g);   // the REC button's own
    void          tabletop_record_song();
    void          tabletop_record_end();             // the take running ends
    void          tabletop_record_cells();           // the armed pattern gets its chains
    void          tabletop_record_launch();          // and plays, while the song does
    void          tabletop_record_add(const tabletop::Snapshot& was, bool note);
    bool          tabletop_record_position(int track, int64_t frame, int& pattern, int& step, bool* round);
    bool          tabletop_record_note(int key, int velocity, int track, int pattern, int at);
    void          tabletop_record_hit(int key, int velocity, int64_t frame, bool advance);
    void          tabletop_record_advance();
    tabletop::Take& tabletop_record_take();          // the take running, begun where there is none

    // Knob lanes, a take's part of it (layers/tabletop_lanes.cpp).
    void          tabletop_lane_play(int knob, int by, bool reset, int to = -1);   // and this is it
    void          tabletop_lane_mark();
    bool          tabletop_lane_edit_gesture(Gesture g);   // while a step is set; false: it ends that
    void          tabletop_lane_sync();               // each frame of a take
    void          tabletop_lane_put(int track, int pattern, int step, const std::map<std::string, int>& locks,
                                    bool take);
    void          tabletop_midi_key(const songcore::MidiInMessage& msg, int64_t frame);
    void          tabletop_undo();
    bool          tabletop_on_steps();   // the cursor is on steps; sets the device they belong to
    void          tabletop_duplicate();  // L+A: the shown pattern to the next empty one
    void          tabletop_orbit_gesture(Gesture g);
};

}  // namespace pt::ui
