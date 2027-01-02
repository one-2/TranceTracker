#pragma once

// TABLETOP's buttons and what they do to the song. Its functions are in layers/tabletop*.cpp. It knows
// the app only through `Host` (tabletop_host.h).

#include "songcore/host.h"
#include "songcore/midi_map.h"
#include "tabletop/state.h"
#include "ui/app_state.h"
#include "ui/dispatch/gesture.h"
#include "ui/dispatch/step.h"
#include "ui/dispatch/tabletop_host.h"
#include "ui/filesystem.h"

#include <map>
#include <string>
#include <vector>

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

    // What the app calls.
    void          open_tabletop();    // PROJECT's TABLETOP button
    void          tabletop_return();       // R+down on PROJECT: as it was left
    bool          tabletop_away() const;   // on PROJECT or SETTINGS, above TABLETOP
    GestureResult tabletop_layer(Gesture g);
    int           tabletop_track() const;    // the track under the cursor, or -1
    int           tabletop_instrument(int device = -1);   // the device's, made on first use; -1: on screen
    void          tabletop_remember();           // and go into the file
    void          tabletop_reset();              // RESET, after the yes
    int           tabletop_focus() const;   // the device of the panel or the cabled part, or -1

    // `to`: the value a fader stands on, for a turn that goes on a step.
    void          tabletop_turn_knob(int device, int knob, int by, bool reset, int to = -1);

    // A device's macro knob: turned, or put at 00; and its screen's buttons.
    void          tabletop_macro_turn(int device, int macro, int by, bool reset);
    void          tabletop_save_layout();            // the table into the song, when it differs
    void          tabletop_desk_turn(int by, bool reset);   // the knob or fader under the cursor
    void          tabletop_turn_crate(int device, int pad, tabletop::CrateKnob knob, int small, int big, bool reset);
    void          tabletop_live_turn(int by, bool reset);   // LIVE 4's knob or fader under the cursor
    void          tabletop_box_turn(int by, bool reset);
    void          tabletop_record_tick();            // each frame: the loop's end, the take to SONG
    void          tabletop_wipe();       // SELECT+B, after its question
    void          tabletop_play_keys(int& instrument, int& track, int& voices) const;
    void          tabletop_arp_write(bool confirmed);
    void          tabletop_orbit_write(int lane, pt::tabletop::Ring ring, bool confirmed);

  private:
    Host& app_;
    // The names the moved code has for them.
    AppState&               s_;
    songcore::SongcoreHost& host_;
    FileSystem&             files_;

    // The app's own.
    void mark_modified() { app_.mark_modified(); }
    void before_long_operation() { app_.before_long_operation(); }
    void toggle_mute_solo(bool solo) { app_.toggle_mute_solo(solo); }
    void toggle_tape() { app_.toggle_tape(); }
    bool live_row_armed(int songRow) const { return app_.live_row_armed(songRow); }
    void restore_full_playback() { app_.restore_full_playback(); }
    void on_r_combo_commit() { app_.on_r_combo_commit(); }
    void give_factory_soundfont(int id) { app_.give_factory_soundfont(id); }
    void sliders_drop_device(int device) { app_.sliders_drop_device(device); }

    void          tabletop_factory_sample(int slot, pt::tabletop::DeviceKind kind);
    void          close_tabletop();
    void          tabletop_to_project();   // R+up: closed, and remembered
    void          tabletop_first_steps();
    void          tabletop_hear();           // the drum under the cursor

    // The devices' memory (tabletop/memory.h).
    std::string   tabletop_memory(tabletop::DeviceKind kind, int pad = -1);   // its file
    void          tabletop_recall(int device);   // the instrument of a device with a memory
    void          tabletop_recall_sound(int slot, tabletop::DeviceKind kind, const std::string& path);
    void          tabletop_recall_macros(tabletop::Device& d);
    void          tabletop_used(int device);     // its knobs changed
    void          tabletop_toggle(bool remove);

    // BOOM's knobs, its AC column and accent track. True: the gesture was one of theirs.
    bool tabletop_boom_gesture(Gesture g);
    void tabletop_boom_turn(int small, int big, bool reset);
    void tabletop_boom_accent(bool remove);
    bool tabletop_drum_accent(int device, int pattern, int at) const;
    songcore::PhraseStep* tabletop_step(int track, int length);   // the step under the cursor, to write
    bool          tabletop_step_fits(int track, int length);      // false says why on the status line
    void          tabletop_note();                 // A on ACID's or MONO's step
    void          tabletop_erase();                // A+B on it
    void          tabletop_pitch(int semitones);
    void          tabletop_accent();
    void          tabletop_slide();
    void          tabletop_chord(int by, bool reset);   // the CHD of the step under the cursor

    // A drum or pad machine's hit: the step it goes on, on a track the machine takes when its own are full.
    songcore::PhraseStep* tabletop_hit_step(int device, int slot, int voice, int pattern, int at, int length);
    void          tabletop_knob(int by, bool reset);
    void          tabletop_macro_gesture(Gesture g);
    songcore::PhraseStep* tabletop_own_note();     // the cursor's step when it has the device's note
    void          tabletop_device(int by);
    void          tabletop_place(tabletop::DeviceKind kind);   // from the shelf onto the table
    void          tabletop_remove();                 // the device under the table's cursor
    void          tabletop_to_table();
    void          tabletop_open_desk();
    void          tabletop_all_show(int pattern);
    bool          tabletop_common(Gesture g);        // START, SELECT, the mutes
    void          tabletop_table_gesture(Gesture g);
    void          tabletop_shelf_gesture(Gesture g);
    void          tabletop_cable_gesture(Gesture g);
    void          tabletop_panel_gesture(Gesture g);

    // A mixer's knob on `sounds`, into the song and the engine; `together`: tabletop/strip.h.
    void          tabletop_strip_knob(const std::vector<int>& sounds, tabletop::StripKnob knob, int by, bool reset,
                                      bool together, bool step = false);

    // The knob, fader or switch under the cursor on a return's strip or MIX; `step`: A on it.
    void          tabletop_return_turn(int by, bool reset, bool step);
    void          tabletop_desk_gesture(Gesture g);
    void          tabletop_set_send(unsigned tracks, bool post);   // PRE / POST of these tracks

    // CRATE's, made on first use with `file`, else the first kit's sample.
    int           tabletop_pad_instrument(int pad, int device = -1, const std::string& file = {});
    void          tabletop_crate_toggle(bool remove);
    void          tabletop_crate_accent();
    void          tabletop_crate_knob(int small, int big, bool reset);
    void          tabletop_crate_sample(int small, int big, bool reset);
    void          tabletop_crate_kit(int by, bool reset);
    void          tabletop_patch(int by, bool again);
    void          tabletop_place_mixer(tabletop::MixerKind kind);
    void          tabletop_live_gesture(Gesture g);
    void          tabletop_live_cable_gesture(Gesture g);
    void          tabletop_start();
    void          tabletop_clamp_page(int device);
    bool          tabletop_length_fits(int track, int length);   // false says why on the status line
    void tabletop_swing(int by, bool reset);
    bool tabletop_click_gesture(Gesture g);
    void          tabletop_set_length(int length);
    void          tabletop_pattern(int pattern);   // show it, and queue it while the song plays
    void          tabletop_queue_row();            // L+START
    void          tabletop_midi_gesture(Gesture g);      // the cable screen's MIDI page
    void          tabletop_place_seq(tabletop::SeqKind kind);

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
    bool          tabletop_rests() const;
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

    // The MIDI keyboard, while TABLETOP is open.
    struct TabletopKeys : songcore::IMidiInObserver {
        TabletopController* owner = nullptr;
        void on_midi_in(const songcore::MidiInMessage& msg, const songcore::Event* events, int count) override {
            owner->tabletop_midi_key(msg, count > 0 ? events[0].frame : -1);
        }
    } tabletopKeys_;

    void          tabletop_seq_sync();                   // the panel's device is the part's
    void          tabletop_seq_gesture(Gesture g);
    void          tabletop_seq_note();                   // A on a sequencer's step
    void          tabletop_step_knob(tabletop::StepKnob knob, int by, bool reset);
    void          tabletop_mini_knob(int by, bool reset);
    void          tabletop_mini_key();                   // A on MINIKEY's keys
    int           tabletop_knob_at();                    // KNOB ROW's knob under the cursor, and its gate
    void          tabletop_knob_gate();
    void          tabletop_knob_note(int by, bool reset);
    void          tabletop_orbit_gesture(Gesture g);
};

}  // namespace pt::ui
