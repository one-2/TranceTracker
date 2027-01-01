// tabletop_test <sounds dir> <song.ptp>... — TABLETOP, on the real buttons. It plays what it shows, and
// it changes no other field of the song.
#include "common.h"

#include "tabletop/manual.h"
#include "tabletop/knob_lanes.h"
#include "ui/effects_row_layout.h"

#include <chrono>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <functional>
#include "tabletop/pattern_edit.h"
#include <random>
#include <set>

#include "songcore/drum_steps.h"
#include "songcore/project_io.h"
#include "tabletop/memory.h"
#include "tabletop/boxes.h"
#include "tabletop/crate.h"
#include "tabletop/front.h"
#include "tabletop/pattern_view.h"
#include "tabletop/rig.h"
#include "tabletop/step_edit.h"
#include "tabletop/swing.h"
#include "tabletop/synth.h"
#include "tabletop/state.h"
#include "ui/button_mapper.h"
#include "ui/engine_feed.h"
#include "ui/input_dispatcher.h"
#include "ui/layout.h"
#include "ui/std_filesystem.h"
#include "ui/tabletop_map.h"

using songcore::FxSlot;
using songcore::InstrumentType;
using songcore::Note;
using songcore::PhraseStep;
using songcore::Project;
using namespace pt::ui;
namespace tt    = pt::tabletop;
namespace drums = synth::drums;

namespace {

std::string g_sounds, g_dir;

struct App {
    Rig                              r;
    AppState                         s;
    StdFileSystem                    fs{g_dir};
    std::unique_ptr<InputDispatcher> d;
    MapperState                      ms;
    ButtonMods                       held;
    uint64_t                         now = 100000;

    // `keep`: the devices' memory of the apps before stays, as after a restart.
    explicit App(const Project* song = nullptr, bool keep = false) {
        for (const auto& f : std::filesystem::directory_iterator(g_dir))
            if (!keep && f.path().filename().string().rfind("device-", 0) == 0) std::filesystem::remove(f.path());
        r.host.set_app_root(g_sounds);
        r.host.new_project();
        if (song) r.load(*song);
        r.host.push_params();
        s.project = &r.host.edit_project();
        s.caps    = PlatformCaps::android(true);
        d         = std::make_unique<InputDispatcher>(s, r.host, fs);
    }

    Project&    p() { return r.host.edit_project(); }
    std::string blob() { return songcore::serialize_project(p()); }
    // The song without the table.
    std::string music() {
        Project copy  = p();
        copy.tabletop = {};
        return songcore::serialize_project(copy);
    }
    tt::DeviceView& view() { return s.tabletop.cursor(); }
    tt::Device&     drum() { return s.tabletop.rig.device[0]; }

    void event(Button b, bool down) {
        bool* f = b == Button::A ? &held.a : b == Button::B ? &held.b : b == Button::L_SHIFT ? &held.l
                : b == Button::R_SHIFT ? &held.r : b == Button::SELECT ? &held.select : nullptr;
        if (f) *f = down;
        now += 20;
        d->set_now(static_cast<long long>(now));
        r.host.poll();
        handle_button(ButtonEvent{b, down ? ButtonAction::PRESSED : ButtonAction::RELEASED, held}, *d, ms, now);
    }
    void tap(Button b) { event(b, true); event(b, false); }
    void chord(Button mod, Button b) { event(mod, true); tap(b); event(mod, false); }
    // R released first, so a mute stays.
    void latch(Button b) {
        event(Button::R_SHIFT, true);
        event(b, true);
        event(Button::R_SHIFT, false);
        event(b, false);
    }
    void a() { now += 1000; tap(Button::A); }

    // The table.
    void open_table() {
        s.currentScreen = ScreenType::PROJECT;
        s.projectCursor = {static_cast<int>(ProjectRow::TABLETOP), 1};
        a();
        CHECK(s.tabletop.open && s.tabletop.screen == tt::Screen::TABLE);
    }
    // The table's first device: the drum machine, where the song has room for one.
    void open() {
        open_table();
        s.tabletop.cell = s.tabletop.device = 0;
        a();
        CHECK(s.tabletop.panel());
    }
    // B to the table, B out.
    void close() {
        for (int i = 0; i < 3 && s.tabletop.open; ++i) tap(Button::B);
        CHECK(!s.tabletop.open);
    }
    // A on the table's ADD place, then on the shelf's device.
    bool place(tt::DeviceKind kind) {
        while (s.tabletop.screen != tt::Screen::TABLE) tap(Button::B);
        s.tabletop.cell = tt::table_count(s.tabletop.rig) - 1;
        a();
        CHECK(s.tabletop.screen == tt::Screen::SHELF);
        const int tab = tt::is_drum(kind) ? 0 : 1;
        while (s.tabletop.tab != tab) tap(Button::DPAD_RIGHT);
        tt::DeviceKind list[tt::KIND_COUNT];
        const int      n = tt::shelf_list(tab, this->s.caps.midi, list);
        int            want = -1;
        for (int i = 0; i < n; ++i)
            if (list[i] == kind) want = i;
        CHECK(want >= 0);
        while (s.tabletop.item != want) tap(Button::DPAD_DOWN);
        const int count = s.tabletop.rig.count;
        a();
        return s.tabletop.rig.count == count + 1;
    }
    // A mixer from the shelf in the place of the one on the table.
    void place_mixer(tt::MixerKind kind) {
        while (s.tabletop.screen != tt::Screen::TABLE) tap(Button::B);
        s.tabletop.cell = tt::table_count(s.tabletop.rig) - 1;
        a();
        while (s.tabletop.tab != tt::SHELF_MIXERS) tap(Button::DPAD_RIGHT);
        while (s.tabletop.item != static_cast<int>(kind)) tap(Button::DPAD_DOWN);
        a();
        while (s.tabletop.screen != tt::Screen::TABLE) tap(Button::B);
        CHECK(s.tabletop.rig.mixer == kind);
    }
    // LIVE 4's screen, its cursor on a channel's row.
    void open_live(int channel, tt::LiveRow row) {
        while (s.tabletop.screen != tt::Screen::TABLE) tap(Button::B);
        s.tabletop.cell = s.tabletop.rig.count + tt::seq_count(s.tabletop.rig);
        a();
        CHECK(s.tabletop.desk() && s.tabletop.live());
        s.tabletop.channel = channel;
        s.tabletop.liveRow = row;
    }
    // A sequencer from the shelf onto the table.
    bool place_seq(tt::SeqKind kind) {
        while (s.tabletop.screen != tt::Screen::TABLE) tap(Button::B);
        s.tabletop.cell = tt::table_count(s.tabletop.rig) - 1;
        a();
        while (s.tabletop.tab != tt::SHELF_SEQS) tap(Button::DPAD_RIGHT);
        while (s.tabletop.item != static_cast<int>(kind)) tap(Button::DPAD_DOWN);
        const int count = tt::seq_count(s.tabletop.rig);
        a();
        const bool placed = tt::seq_count(s.tabletop.rig) == count + 1;
        while (s.tabletop.screen != tt::Screen::TABLE) tap(Button::B);
        return placed;
    }
    // From the table onto the sequencer's screen.
    void open_seq(tt::SeqKind kind) {
        while (s.tabletop.screen != tt::Screen::TABLE) tap(Button::B);
        s.tabletop.cell = tt::seq_cell(s.tabletop.rig, kind);
        a();
        CHECK(s.tabletop.screen == tt::Screen::SEQ);
    }
    tt::SeqView& seq_view() { return s.tabletop.seqView[s.tabletop.seq]; }
    // A hit of the drum on pad `pad` on step `i`, by the buttons.
    void hit(int pad, int i) {
        view().row  = tt::Row::STEPS;
        view().pad  = pad;
        view().step = i;
        a();
    }

    float run(int blocks) {
        float out[512];
        float peak = 0;
        for (int i = 0; i < blocks; ++i) {
            if (i % 3 == 0) r.host.poll();
            r.engine->processLiveBlock(out, 256, 2, static_cast<float>(AudioEngine::SAMPLE_RATE));
            for (float v : out) peak = std::max(peak, std::fabs(v));
        }
        return peak;
    }
};

// ─── Recording ───────────────────────────────────────────────────────────────────────────────────

// Audio with the frames of the screen between it, as the app runs: the recorder watches each frame.
void frames(App& a, int blocks) {
    float out[512];
    for (int i = 0; i < blocks; ++i) {
        if (i % 3 == 0) {
            a.now += 16;
            a.d->set_now(static_cast<long long>(a.now));
            a.r.host.poll();
        }
        a.r.engine->processLiveBlock(out, 256, 2, static_cast<float>(AudioEngine::SAMPLE_RATE));
    }
}

// Runs until `track` is on step `step` of its phrase, from its start.
void run_to(App& a, int track, int step) {
    for (int i = 0; i < 4000 && a.r.host.playheads(track).phraseStep == step; ++i) frames(a, 1);
    for (int i = 0; i < 4000 && a.r.host.playheads(track).phraseStep != step; ++i) frames(a, 1);
    CHECK(a.r.host.playheads(track).phraseStep == step);
}

// A key of a MIDI keyboard down (velocity > 0) or up, through the host's input.
void midi(App& a, int note, int velocity) {
    a.now += 16;
    a.d->set_now(static_cast<long long>(a.now));
    a.r.host.poll();   // the route the drain plays through
    const uint8_t bytes[3] = {static_cast<uint8_t>(velocity ? 0x90 : 0x80), static_cast<uint8_t>(note),
                              static_cast<uint8_t>(velocity)};
    a.r.host.midi_in_sink().on_bytes(bytes, 3);
    frames(a, 4);
}

int hits(App& a, int voice, int i) {
    const tt::Device& d = a.drum();
    const PhraseStep* s = tt::find_step(a.p(), tt::drum_track(d, voice), 0, i);
    return s && d.instrument >= 0 ? songcore::drum_step_mask(*s, d.instrument) >> voice & 1 : 0;
}

void pad_tap(App& a, int pad) {
    a.view().row = tt::Row::PADS;
    a.view().pad = pad;
    a.tap(Button::A);
}

constexpr int PAD_BD = 0, PAD_SD = 1, PAD_CH = 4;

// A table as an older song saved it: the drum machine on three tracks, and CRATE, when asked, on two.
Project older_song(bool crate = false) {
    App a;
    a.open();
    a.close();
    Project p = a.p();
    tt::Rig rig = tt::song_rig(p);
    rig.device[0].trackCount = 3;
    for (int i = 0; i < 3; ++i) rig.device[0].tracks[i] = i;
    for (int k = 1; k < rig.count; ++k) rig.device[k].tracks[0] = 2 + k;   // ACID 3, MONO 4
    if (crate) {
        CHECK(tt::place_device(p, rig, tt::DeviceKind::CRATE) == tt::PlaceError::NONE);
        tt::Device& d = rig.device[rig.count - 1];
        d.trackCount = 2;
        d.tracks[0]  = 5;
        d.tracks[1]  = 6;
    }
    p.tabletop = tt::to_layout(rig);
    return p;
}

void test_record_step() {
    App a;
    a.open();
    a.hit(PAD_BD, 12);   // a hit that stands before REC
    a.view().step = 0;
    const std::string before = a.music();

    a.chord(Button::R_SHIFT, Button::START);
    CHECK(a.s.tabletop.rec.armed && !a.r.host.is_playing());
    pad_tap(a, PAD_BD);
    pad_tap(a, PAD_SD);
    CHECK(hits(a, synth::drums::BD, 0) && hits(a, synth::drums::SD, 1) && !hits(a, synth::drums::BD, 1));
    CHECK(a.view().step == 2);
    for (int i = 2; i < 16; ++i) pad_tap(a, PAD_BD);
    // One loop, and REC goes off; the cursor is back at the start.
    CHECK(!a.s.tabletop.rec.armed && a.view().step == 0 && a.view().page == 0);
    const std::string full = a.music();
    pad_tap(a, PAD_SD);
    CHECK(a.music() == full);   // off: a pad only plays

    a.chord(Button::L_SHIFT, Button::B);
    CHECK(a.music() == before);
    a.chord(Button::L_SHIFT, Button::B);
    CHECK(a.music() == before && a.s.statusMessage.find("NO TAKE") != std::string::npos);

    // Until stopped: it goes round, and undo takes one pass at a time.
    a.view().row  = tt::Row::PATTERN;
    a.view().slot = tt::SLOT_REC;
    a.chord(Button::A, Button::DPAD_UP);
    a.a();
    CHECK(a.s.tabletop.rec.armed && a.s.tabletop.rec.loop);
    for (int i = 0; i < 16; ++i) pad_tap(a, PAD_BD);
    const std::string first = a.music();
    pad_tap(a, PAD_SD);
    CHECK(a.s.tabletop.rec.armed && hits(a, synth::drums::SD, 0) && a.view().step == 1);
    a.chord(Button::L_SHIFT, Button::B);
    CHECK(a.music() == first && !a.s.tabletop.rec.armed);
    a.chord(Button::L_SHIFT, Button::B);
    CHECK(a.music() == before);

    // A longer length after the take: undo leaves no empty chain behind. With a note under the second
    // bar, the first stays in front of it.
    for (const bool note : {false, true}) {
        a.chord(Button::B, Button::DPAD_UP);   // an empty pattern
        const std::string empty   = a.music();
        const int         pattern = a.view().pattern;
        a.view().row  = tt::Row::STEPS;
        a.view().step = 0;
        a.chord(Button::R_SHIFT, Button::START);
        pad_tap(a, PAD_BD);
        a.chord(Button::R_SHIFT, Button::START);
        a.view().row  = tt::Row::PATTERN;
        a.view().slot = tt::SLOT_LENGTH;
        a.chord(Button::A, Button::DPAD_UP);
        a.chord(Button::A, Button::DPAD_UP);   // 32, two whole bars
        if (note) {
            a.chord(Button::B, Button::DPAD_RIGHT);
            a.hit(PAD_BD, 0);
        }
        a.chord(Button::L_SHIFT, Button::B);
        const tt::Device& d     = a.s.tabletop.rig.device[0];
        const int         track = tt::drum_track(d, synth::drums::BD);
        const int         chain = songcore::chain_at(a.p(), track, pattern);
        if (!note) {
            CHECK(chain < 0 && a.music() == empty);
        } else {
            CHECK(chain >= 0 && a.p().chains[static_cast<size_t>(chain)].phraseRefs[0] >= 0 &&
                  a.p().chains[static_cast<size_t>(chain)].phraseRefs[1] >= 0);
        }
    }
    std::printf("ok: step record writes the pads, stops after one loop, and undo restores the song\n");
}

void test_record_live() {
    App a;
    a.open();
    a.hit(PAD_BD, 0);
    const std::string before = a.music();
    const int track = tt::drum_track(a.drum(), synth::drums::SD);   // no steps yet: REC gives it a chain

    a.view().step = 0;
    a.chord(Button::R_SHIFT, Button::START);
    a.tap(Button::START);
    CHECK(a.r.host.playing_song() && a.s.tabletop.rec.armed);
    // Early in a step: that step. Late in it: the next one.
    run_to(a, track, 3);
    pad_tap(a, PAD_SD);
    CHECK(hits(a, synth::drums::SD, 3) && a.view().step == 0);
    run_to(a, track, 6);
    frames(a, 17);   // a step is 22 blocks at 128 BPM
    CHECK(a.r.host.playheads(track).phraseStep == 6);
    pad_tap(a, PAD_SD);
    CHECK(hits(a, synth::drums::SD, 7) && !hits(a, synth::drums::SD, 6));
    CHECK(a.s.tabletop.rec.armed);
    run_to(a, track, 15);
    CHECK(a.s.tabletop.rec.armed);
    run_to(a, track, 2);
    CHECK(!a.s.tabletop.rec.armed);   // the loop's end
    pad_tap(a, PAD_SD);
    CHECK(!hits(a, synth::drums::SD, 2));

    // Late in the last step is the first of the next loop, and that end does not stop the take.
    a.chord(Button::R_SHIFT, Button::START);
    run_to(a, track, 15);
    frames(a, 17);
    pad_tap(a, PAD_SD);
    CHECK(hits(a, synth::drums::SD, 0));
    run_to(a, track, 2);
    CHECK(a.s.tabletop.rec.armed);
    pad_tap(a, PAD_SD);
    CHECK(hits(a, synth::drums::SD, 2));
    run_to(a, track, 15);
    run_to(a, track, 1);
    CHECK(!a.s.tabletop.rec.armed);

    a.tap(Button::START);
    a.chord(Button::L_SHIFT, Button::B);
    a.chord(Button::L_SHIFT, Button::B);
    for (int i = 0; i < 16; ++i) CHECK(!hits(a, synth::drums::SD, i));
    CHECK(hits(a, synth::drums::BD, 0));

    // STOP ends recording.
    a.chord(Button::R_SHIFT, Button::START);
    a.tap(Button::START);
    frames(a, 4);
    a.tap(Button::START);
    frames(a, 4);
    CHECK(!a.s.tabletop.rec.armed);
    std::printf("ok: live record from the pads goes to the nearest step and stops at the loop's end\n");
}

void test_record_midi() {
    App a;
    a.open_table();
    CHECK(a.place(tt::DeviceKind::MONO) || a.s.tabletop.rig.count > 0);
    int synth = -1;
    for (int i = 0; i < a.s.tabletop.rig.count; ++i)
        if (a.s.tabletop.rig.device[i].kind == tt::DeviceKind::MONO) synth = i;
    CHECK(synth >= 0);
    a.s.tabletop.cell = synth;
    a.a();
    CHECK(a.s.tabletop.panel());
    const tt::Device& d     = a.s.tabletop.rig.device[synth];
    const int         track = d.tracks[0];
    const auto note = [&](int i) {
        const PhraseStep* s = tt::find_step(a.p(), track, 0, i);
        return !s ? std::string("--") : songcore::note_is_off(s->note) ? std::string("OFF")
               : songcore::step_has_note(*s) ? std::to_string(songcore::note_to_midi(s->note)) : std::string("--");
    };
    // Not armed: a key writes nothing.
    midi(a, 50, 100);
    midi(a, 50, 0);
    CHECK(note(0) == "--");

    // The first REC makes the synth its instrument, which undo leaves: it is no note.
    a.chord(Button::R_SHIFT, Button::START);
    a.chord(Button::R_SHIFT, Button::START);
    const std::string before = a.music();

    a.chord(Button::R_SHIFT, Button::START);
    CHECK(a.s.tabletop.rec.armed);
    midi(a, 50, 100);
    CHECK(note(0) == "50" && a.view().step == 0);   // the cursor moves when the key is up
    midi(a, 50, 0);
    CHECK(a.view().step == 1);
    // Keys held together share the step; the last one stays.
    midi(a, 52, 100);
    midi(a, 55, 100);
    midi(a, 52, 0);
    CHECK(a.view().step == 1);
    midi(a, 55, 0);
    CHECK(note(1) == "55" && a.view().step == 2);
    const PhraseStep* s = tt::find_step(a.p(), track, 0, 1);
    CHECK(s && s->volume == 100 && s->instrument == d.instrument);
    a.chord(Button::L_SHIFT, Button::B);
    CHECK(a.music() == before);

    // Live: on the step, and an OFF where the key is let go.
    a.chord(Button::R_SHIFT, Button::START);
    a.view().step = 9;
    a.tap(Button::START);
    CHECK(a.s.tabletop.rec.armed);
    run_to(a, track, 4);
    midi(a, 60, 90);
    CHECK(note(4) == "60");
    run_to(a, track, 7);
    midi(a, 60, 0);
    CHECK(note(7) == "OFF");
    run_to(a, track, 10);   // let go on the same step: the note is one step
    midi(a, 62, 90);
    midi(a, 62, 0);
    CHECK(note(10) == "62" && note(11) == "OFF");
    run_to(a, track, 14);
    run_to(a, track, 2);
    CHECK(!a.s.tabletop.rec.armed);
    a.tap(Button::START);
    a.chord(Button::L_SHIFT, Button::B);
    CHECK(a.music() == before);

    // REC follows the screen. On the drum machine a key's pitch is the drum, whatever the octave.
    a.chord(Button::R_SHIFT, Button::START);
    for (int i = 0; i < 4 && a.s.tabletop.device != 0; ++i) a.chord(Button::R_SHIFT, Button::DPAD_LEFT);
    CHECK(a.s.tabletop.rig.device[a.s.tabletop.device].kind == tt::DeviceKind::DRUM);
    a.view().page = a.view().step = 0;
    CHECK(a.s.tabletop.rec.armed);
    midi(a, 60 + synth::drums::SD, 100);
    midi(a, 36 + synth::drums::CH, 100);
    midi(a, 60 + synth::drums::SD, 0);
    midi(a, 36 + synth::drums::CH, 0);
    CHECK(hits(a, synth::drums::SD, 0) && hits(a, synth::drums::CH, 0) && a.view().step == 1);
    std::printf("ok: a MIDI keyboard records step by step and live, with its OFF\n");
}

void test_record_song() {
    const Project old = older_song();   // a track a drum group
    App a(&old);
    a.open();
    a.hit(PAD_BD, 0);
    a.hit(PAD_SD, 4);
    const tt::Device d    = a.drum();
    const int        kick = tt::drum_track(d, synth::drums::BD);
    const int        snr  = tt::drum_track(d, synth::drums::SD);
    const std::string before = a.music();
    const auto cell = [&](int track, int row) { return tt::cell_at(a.p(), track, row); };

    a.view().row  = tt::Row::PATTERN;
    a.view().slot = tt::SLOT_REC;
    a.chord(Button::A, Button::DPAD_RIGHT);
    a.a();
    CHECK(a.s.tabletop.rec.armed && a.s.tabletop.rec.song && a.music() == before);
    a.tap(Button::START);
    frames(a, 30);
    // The snare's track is muted through the pass.
    a.p().tracks[static_cast<size_t>(snr)].mute = true;
    frames(a, 330);   // a bar at 128 BPM is 352 blocks
    CHECK(!a.s.tabletop.rec.armed);
    a.p().tracks[static_cast<size_t>(snr)].mute = false;
    const int row = tt::PATTERNS + 1;
    CHECK(cell(kick, row) == cell(kick, 0) && cell(kick, row) >= 0);
    CHECK(cell(snr, row) >= 0 && cell(snr, row) != cell(snr, 0));
    CHECK(tt::chain_is_silent(a.p(), cell(snr, row), 16));
    for (int t = 0; t < 8; ++t) CHECK(cell(t, row - 1) < 0 && cell(t, row + 1) < 0);
    a.chord(Button::L_SHIFT, Button::B);
    CHECK(a.music() == before);

    // Until stopped: a row a pass, and the next take goes below after an empty row.
    a.tap(Button::START);
    a.view().row  = tt::Row::PATTERN;
    a.view().slot = tt::SLOT_REC;
    a.chord(Button::A, Button::DPAD_UP);
    a.a();
    a.tap(Button::START);
    frames(a, 352 * 3 + 40);
    a.tap(Button::START);
    frames(a, 4);
    CHECK(!a.s.tabletop.rec.armed);
    CHECK(cell(kick, row) >= 0 && cell(kick, row + 1) >= 0 && cell(kick, row + 2) >= 0 && cell(kick, row + 3) < 0);
    a.a();
    a.tap(Button::START);
    frames(a, 352 + 40);
    a.tap(Button::START);
    CHECK(cell(kick, row + 3) < 0 && cell(kick, row + 4) >= 0);
    a.chord(Button::L_SHIFT, Button::B);
    CHECK(cell(kick, row + 4) < 0 && cell(kick, row + 2) >= 0);
    std::printf("ok: a take writes SONG rows below the patterns, silence for a muted bar, and undoes\n");
}

// ─── The effect boxes ────────────────────────────────────────────────────────────────────────────

// The tracker's EFFECTS screen: DEFEAT has a row on unit I only, and a unit with fewer programs pulls PROG in.
void shot(App&, const std::string&);
void test_effects_defeat() {
    App a;
    songcore::BusSlot& slot = a.p().fxSlots[songcore::BUS_EXTRA_FIRST];
    slot.type = songcore::BUS_MVERB;
    slot.fx   = songcore::bus_fx_defaults(songcore::BUS_MVERB);
    slot.fx[songcore::BUS_MVERB_PROG] = 99;   // on II
    const int unit   = effects_fx_row(songcore::BUS_EXTRA_FIRST, 0);
    const int defeat = effects_fx_row(songcore::BUS_EXTRA_FIRST, songcore::BUS_MVERB_DEFEAT);
    const auto shown = [&] {
        const EffectsLines lines = effects_lines(&a.p());
        for (int i = 0; i < lines.count; ++i)
            for (int k = 0; k < lines.line[i].count; ++k)
                if (lines.line[i].cell[k] == defeat) return true;
        return false;
    };
    CHECK(!shown());
    a.s.currentScreen    = ScreenType::EFFECTS;
    a.s.effectsCursorRow = unit;
    a.chord(Button::A, Button::DPAD_LEFT);
    CHECK(slot.fx[0] == 0 && slot.fx[songcore::BUS_MVERB_PROG] == 62 && shown());
    a.s.effectsCursorRow = defeat;
    a.chord(Button::A, Button::DPAD_RIGHT);
    CHECK(slot.fx[songcore::BUS_MVERB_DEFEAT] == 1);
    shot(a, "midiverb-3-effects");
    a.chord(Button::A, Button::DPAD_LEFT);
    CHECK(slot.fx[songcore::BUS_MVERB_DEFEAT] == 0);
    std::printf("ok: DEFEAT on the EFFECTS screen, on MVERB I only\n");
}

void test_boxes() {
    App a;
    a.open();
    a.hit(PAD_BD, 0);
    a.tap(Button::B);
    a.chord(Button::R_SHIFT, Button::DPAD_LEFT);
    CHECK(a.s.tabletop.screen == tt::Screen::RACK && a.s.tabletop.rack == songcore::BUS_REV);
    const std::string before = a.music();
    a.chord(Button::A, Button::B);
    CHECK(a.music() == before && a.s.statusMessage.find("STAY") != std::string::npos);

    // An empty AUX: the shelf's box goes on it.
    a.s.tabletop.rack = 4;
    a.a();
    CHECK(a.s.tabletop.screen == tt::Screen::SHELF && a.s.tabletop.tab == tt::SHELF_BOXES);
    for (int i = 0; i < 4; ++i) a.tap(Button::DPAD_DOWN);   // MVERB
    a.a();
    CHECK(a.p().fxSlots[4].type == songcore::BUS_MVERB && a.s.tabletop.screen == tt::Screen::RACK);
    a.a();
    CHECK(a.s.tabletop.screen == tt::Screen::BOX);
    // The unit has its programs: a smaller one pulls the program in.
    a.s.tabletop.boxKnob = songcore::BUS_MVERB_PROG;
    for (int i = 0; i < 8; ++i) a.chord(Button::A, Button::DPAD_UP);
    CHECK(a.p().fxSlots[4].fx[songcore::BUS_MVERB_PROG] == 99);
    a.s.tabletop.boxKnob = 0;
    a.chord(Button::A, Button::DPAD_LEFT);
    CHECK(a.p().fxSlots[4].fx[0] == 0 && a.p().fxSlots[4].fx[songcore::BUS_MVERB_PROG] == 62);
    {
        tt::EqCommands none;
        CHECK(tt::box_text(a.p(), 4, songcore::BUS_MVERB_PROG, none) == "63");   // programs 1 to 63
        // I has DEFEAT, right of PROG: a button. The other knobs keep their numbers.
        a.s.tabletop.boxKnob = songcore::BUS_MVERB_PROG;
        a.tap(Button::DPAD_RIGHT);
        CHECK(tt::box_is_defeat(a.p(), 4, a.s.tabletop.boxKnob) && help_topic(a.s) == HelpTopic::TT_BOX_DEFEAT);
        CHECK(tt::box_return(a.p(), 4) == 3);
        a.a();
        CHECK(a.p().fxSlots[4].fx[songcore::BUS_MVERB_DEFEAT] == 1);
        a.a();
        CHECK(a.p().fxSlots[4].fx[songcore::BUS_MVERB_DEFEAT] == 0);
        a.a();
        a.chord(Button::A, Button::B);
        CHECK(a.p().fxSlots[4].fx[songcore::BUS_MVERB_DEFEAT] == 0);
        CHECK(a.p().fxSlots[4].fx[songcore::BUS_MVERB_PROG] == 62);
        // II has no button.
        a.s.tabletop.boxKnob = 0;
        a.chord(Button::A, Button::DPAD_RIGHT);
        CHECK(tt::box_defeat(a.p(), 4) == -1);
        a.chord(Button::A, Button::DPAD_LEFT);
    }

    // The send of the drum machine into it, and back off.
    a.tap(Button::DPAD_DOWN);
    a.chord(Button::A, Button::DPAD_UP);
    const int kit = a.drum().instrument;
    CHECK(a.p().instruments[static_cast<size_t>(kit)].fxSends[4 - songcore::BUS_EXTRA_FIRST] == 16);
    // A device that has made no sound has nothing to send.
    a.tap(Button::DPAD_RIGHT);
    const std::string sent = a.music();
    a.chord(Button::A, Button::DPAD_UP);
    CHECK(a.music() == sent && a.s.statusMessage.find("NO SOUND") != std::string::npos);

    // Off again, after asking.
    a.tap(Button::B);
    a.chord(Button::A, Button::B);
    CHECK(a.s.confirm.is_open() && a.p().fxSlots[4].type == songcore::BUS_MVERB);
    a.a();
    CHECK(a.p().fxSlots[4].type == songcore::BUS_EMPTY && a.music() == before);

    // Six AUX, then no more; and no box past the device's CPU.
    for (int i = 0; i < 6; ++i) {
        a.s.tabletop.rack = songcore::BUS_EXTRA_FIRST + i;
        a.a();
        a.a();   // FILTER
        CHECK(songcore::bus_exists(a.p(), songcore::BUS_EXTRA_FIRST + i));
    }
    while (a.s.tabletop.screen != tt::Screen::TABLE) a.tap(Button::B);
    a.s.tabletop.cell = tt::table_count(a.s.tabletop.rig) - 1;
    a.a();
    while (a.s.tabletop.tab != tt::SHELF_BOXES) a.tap(Button::DPAD_RIGHT);
    a.a();
    CHECK(a.s.statusMessage.find("NO FREE AUX") != std::string::npos);
    songcore::remove_bus(a.p(), 7);
    a.s.caps.busBudget = 5;
    a.a();
    CHECK(a.p().fxSlots[7].type == songcore::BUS_EMPTY && a.s.statusMessage.find("NO CPU") != std::string::npos);

    // MIDI OUT makes no sound here, so it sends none into a box, made or not.
    {
        App m;
        m.open_table();
        tt::Device& d = m.s.tabletop.rig.device[2];
        d.kind       = tt::DeviceKind::MIDI;
        d.instrument = 5;
        m.p().instruments[5].instrumentType = InstrumentType::EXTERNAL;
        m.chord(Button::R_SHIFT, Button::DPAD_LEFT);
        m.a();   // REV
        CHECK(m.s.tabletop.screen == tt::Screen::BOX);
        m.tap(Button::DPAD_DOWN);
        m.tap(Button::DPAD_RIGHT);
        m.tap(Button::DPAD_RIGHT);
        CHECK(m.s.tabletop.sendKnob == 2);
        const std::string was = m.music();
        m.chord(Button::A, Button::DPAD_UP);
        CHECK(m.music() == was && m.s.statusMessage == "NO SOUND HERE");
    }
    std::printf("ok: the rack adds, turns, sends into and takes off boxes, within AUX and CPU\n");
}

// ─── CHORD ───────────────────────────────────────────────────────────────────────────────────────

int lone_device(App& a, tt::DeviceKind kind);
void on(App& a, tt::Row row, int step);

int fx_of(const Project& p, int track, int at, int type) {
    const PhraseStep* s = tt::find_step(p, track, 0, at);
    const int         i = s ? tt::fx_at(*s, type) : -1;
    return i < 0 ? -1 : s->fx[static_cast<size_t>(i)].value;
}

void test_chords() {
    // The tabletop offers a chord exactly where the engine plays one.
    for (int k = 0; k < tt::KIND_COUNT; ++k) {
        const tt::DeviceKind kind = static_cast<tt::DeviceKind>(k);
        if (const synth::va::Engine* e = tt::engine_of(kind)) CHECK(tt::plays_chords(kind) == e->chords);
        CHECK(tt::kind_has_row(kind, tt::Row::CHORD) == tt::plays_chords(kind));
    }
    // One press up from the step, A with a direction: the chord is on the step, and it sounds.
    for (const tt::DeviceKind kind : {tt::DeviceKind::POLY, tt::DeviceKind::SUCKER, tt::DeviceKind::FM,
                                      tt::DeviceKind::MACRO, tt::DeviceKind::SAMPLER, tt::DeviceKind::SOUNDFONT}) {
        App       a;
        const int track = lone_device(a, kind);
        on(a, tt::Row::STEPS, 0);
        a.tap(Button::DPAD_UP);
        CHECK(a.view().row == tt::Row::CHORD && a.view().step == 0);
        const Project     one   = a.p();
        const std::string plain = a.r.render(one);
        a.r.load(one);
        a.chord(Button::A, Button::DPAD_RIGHT);
        CHECK(fx_of(a.p(), track, 0, songcore::FX_CHD) == 0x00);   // MAJOR
        a.chord(Button::A, Button::DPAD_RIGHT);
        CHECK(fx_of(a.p(), track, 0, songcore::FX_CHD) == 0x10);   // MINOR
        const Project     chorded = a.p();
        const std::string heard   = a.r.render(chorded);
        CHECK(audible(heard) && heard != plain);
        a.r.load(chorded);
        a.chord(Button::A, Button::B);
        CHECK(fx_of(a.p(), track, 0, songcore::FX_CHD) == -1 && a.blob() == songcore::serialize_project(one));
    }

    App       a;
    const int track = lone_device(a, tt::DeviceKind::POLY);
    on(a, tt::Row::CHORD, 0);
    // The ends stop, and an inversion made on PHRASE stays.
    for (int i = 0; i < 20; ++i) a.chord(Button::A, Button::DPAD_RIGHT);
    CHECK(fx_of(a.p(), track, 0, songcore::FX_CHD) == 0xF0);
    for (int i = 0; i < 20; ++i) a.chord(Button::A, Button::DPAD_LEFT);
    CHECK(fx_of(a.p(), track, 0, songcore::FX_CHD) == -1);
    a.chord(Button::A, Button::DPAD_RIGHT);
    PhraseStep* step = tt::make_step(a.p(), track, 0, 0);
    step->fx[static_cast<size_t>(tt::fx_at(*step, songcore::FX_CHD))].value = 0x06;
    a.chord(Button::A, Button::DPAD_RIGHT);
    CHECK(fx_of(a.p(), track, 0, songcore::FX_CHD) == 0x16);
    // The note goes, and its chord with it.
    on(a, tt::Row::STEPS, 0);
    a.a();
    CHECK(!songcore::step_has_note(*tt::find_step(a.p(), track, 0, 0)) &&
          fx_of(a.p(), track, 0, songcore::FX_CHD) == -1);
    // No note, no chord.
    on(a, tt::Row::CHORD, 3);
    const std::string empty = a.blob();
    a.chord(Button::A, Button::DPAD_RIGHT);
    CHECK(a.blob() == empty && a.s.statusMessage.find("NO NOTE") != std::string::npos);
    // Three commands on the step: it says so and writes nothing.
    on(a, tt::Row::STEPS, 4);
    a.a();
    step = tt::make_step(a.p(), track, 0, 4);
    for (songcore::FxSlot& f : step->fx) f = songcore::FxSlot{songcore::FX_KILL, 0x06, false};
    on(a, tt::Row::CHORD, 4);
    const std::string full = a.blob();
    a.chord(Button::A, Button::DPAD_RIGHT);
    CHECK(a.blob() == full && a.s.statusMessage.find("STEP FULL") != std::string::npos);
    // A CHA that gates the note stays first.
    on(a, tt::Row::STEPS, 8);
    a.a();
    step        = tt::make_step(a.p(), track, 0, 8);
    step->fx[0] = songcore::FxSlot{songcore::FX_CHA, 0x8F, false};
    on(a, tt::Row::CHORD, 8);
    a.chord(Button::A, Button::DPAD_RIGHT);
    step = tt::make_step(a.p(), track, 0, 8);
    CHECK(step->fx[0].type == songcore::FX_CHA && tt::fx_at(*step, songcore::FX_CHD) == 1);

    // ACID and MONO play one note: no CHORD, and the rows are as they were.
    for (const tt::DeviceKind kind : {tt::DeviceKind::ACID, tt::DeviceKind::MONO}) {
        App b;
        lone_device(b, kind);
        on(b, tt::Row::STEPS, 0);
        b.tap(Button::DPAD_UP);
        CHECK(b.view().row == tt::Row::LANE);   // the knob lane's length box, then the macros
        b.tap(Button::DPAD_UP);
        CHECK(b.view().row == tt::Row::MACRO);
    }

    // A sequencer cabled to POLY writes it too; on a part with one note the cursor leaves CHORD.
    for (const tt::SeqKind seq : {tt::SeqKind::QUADKEY, tt::SeqKind::MINIKEY, tt::SeqKind::KNOB_ROW}) {
        App b;
        b.open_table();
        CHECK(b.place(tt::DeviceKind::POLY));
        b.place_seq(seq);
        const int q = static_cast<int>(seq);
        b.s.tabletop.rig.seq[q].part[0] = 3;
        b.open_seq(seq);
        b.seq_view().row = tt::SeqRow::STEPS;
        b.s.tabletop.view[3].step = 2;
        b.a();
        b.tap(Button::DPAD_UP);
        if (seq == tt::SeqKind::MINIKEY) CHECK(b.seq_view().row == tt::SeqRow::CHORD);
        while (b.seq_view().row != tt::SeqRow::CHORD) b.tap(Button::DPAD_UP);
        b.chord(Button::A, Button::DPAD_RIGHT);
        const int t = b.s.tabletop.rig.device[3].tracks[0];
        CHECK(fx_of(b.p(), t, 2, songcore::FX_CHD) == 0x00);
        if (seq == tt::SeqKind::MINIKEY) {   // WRITE asks before it takes the chord off
            b.s.tabletop.arp  = true;
            b.seq_view().row  = tt::SeqRow::KEYS;
            b.seq_view().key  = 0;
            b.a();
            b.seq_view().key = tt::KEY_WRITE;
            const std::string before = b.blob();
            b.a();
            CHECK(b.s.confirm.is_open() && b.blob() == before);
            continue;
        }
        if (seq == tt::SeqKind::QUADKEY) {
            b.s.tabletop.rig.seq[q].part[0] = 1;   // ACID
            b.tap(Button::DPAD_RIGHT);
            CHECK(b.seq_view().row == tt::SeqRow::STEPS);
        }
    }
    std::filesystem::remove(StdFileSystem{g_dir}.soundfonts_directory() + "/Factory.sf2");
    std::printf("ok: CHORD writes CHD where a device plays chords, from its panel and from a sequencer\n");
}

// ─── PRE / POST ──────────────────────────────────────────────────────────────────────────────────

// The peak of a render of `p`: the sends alone, the fader of `track` all the way down.
float sends_of(const Project& p, int track) {
    App a(&p);
    CHECK(a.r.engine->loadDrumBank(g_sounds + "/Samples/Factory/BOOM"));
    a.p().tracks[static_cast<size_t>(track)].volume = 0;
    a.r.host.push_globals();
    a.r.engine->resetEffectState();
    a.run(20);
    a.r.host.play_song_live(0, 0xFF);
    return a.run(300);
}

void test_send_switch() {
    const Project old = older_song();   // a track a drum group
    App a(&old);
    a.open();
    a.view().pad = 0;
    a.hit(0, 0);
    const int track = tt::drum_track(a.drum(), tt::PAD_VOICE[0]);
    // The drum machine sends to REV: its mixer knob.
    a.tap(Button::B);
    a.chord(Button::R_SHIFT, Button::DPAD_DOWN);
    // R with left or right leaves the mixer for a device.
    a.chord(Button::R_SHIFT, Button::DPAD_RIGHT);
    CHECK(a.s.tabletop.screen == tt::Screen::DEVICE);
    a.chord(Button::R_SHIFT, Button::DPAD_DOWN);
    CHECK(a.s.tabletop.screen == tt::Screen::DESK);
    a.s.tabletop.strip   = tt::input_of(a.s.tabletop.rig, track);
    a.s.tabletop.deskRow = tt::DeskRow::REV;
    for (int i = 0; i < 8; ++i) a.chord(Button::A, Button::DPAD_UP);
    CHECK(a.p().instruments[static_cast<size_t>(a.drum().instrument)].reverbSend > 0x60);
    CHECK(songcore::track_send_post(a.p(), track));    // POST as a new song has it
    const float post = sends_of(a.p(), track);

    a.s.tabletop.deskRow = tt::DeskRow::FADER;
    a.tap(Button::DPAD_DOWN);
    CHECK(a.s.tabletop.deskRow == tt::DeskRow::SEND);
    const std::string before = a.blob();
    a.chord(Button::A, Button::DPAD_UP);   // a switch: nothing to turn
    a.chord(Button::A, Button::DPAD_LEFT);
    CHECK(a.blob() == before);
    a.a();
    CHECK(!songcore::track_send_post(a.p(), track) && a.p().tracks[static_cast<size_t>(track)].volume == 0xFF);
    for (int t = 0; t < 8; ++t) CHECK(t == track || songcore::track_send_post(a.p(), t));
    const float pre = sends_of(a.p(), track);
    CHECK(pre > 0.001f);                               // PRE: the fader is down and the reverb stays
    CHECK(post < pre / 100);                           // POST: the fader takes the reverb with it
    a.chord(Button::A, Button::B);
    CHECK(songcore::track_send_post(a.p(), track) && a.blob() == before);
    a.tap(Button::DPAD_DOWN);
    CHECK(a.s.tabletop.deskRow == tt::DeskRow::MUTE);
    a.tap(Button::DPAD_UP);
    CHECK(a.s.tabletop.deskRow == tt::DeskRow::SEND);

    // LIVE 4 turns every track of the group: the drum machine's three.
    a.tap(Button::B);
    a.place_mixer(tt::MixerKind::LIVE);
    a.open_live(0, tt::LiveRow::SEND);
    const unsigned drums = tt::channel_tracks(a.p(), a.s.tabletop.rig, 0);
    CHECK(tt::group_send(a.p(), drums) == tt::GroupSend::POST && drums != 0);
    a.a();
    CHECK(tt::group_send(a.p(), drums) == tt::GroupSend::PRE);
    for (int t = 0; t < 8; ++t) CHECK(songcore::track_send_post(a.p(), t) != static_cast<bool>(drums >> t & 1));
    songcore::set_track_send_post(a.p(), track, true);
    CHECK(tt::group_send(a.p(), drums) == tt::GroupSend::BOTH);
    a.a();
    CHECK(tt::group_send(a.p(), drums) == tt::GroupSend::POST);
    a.a();
    a.chord(Button::A, Button::B);
    CHECK(tt::group_send(a.p(), drums) == tt::GroupSend::POST);
    // A group with no track says so.
    a.s.tabletop.channel = 3;
    const std::string empty = a.blob();
    CHECK(tt::group_send(a.p(), tt::channel_tracks(a.p(), a.s.tabletop.rig, 3)) == tt::GroupSend::POST);
    a.s.statusMessage.clear();
    a.a();
    CHECK(a.blob() == empty && a.s.statusMessage == "NO SOUND HERE");
    std::printf("ok: PRE / POST switches the sends of a strip and of a group, POST at first\n");
}

// ─── Only what it shows ──────────────────────────────────────────────────────────────────────────

bool fx_equal(const FxSlot& a, const FxSlot& b) { return a.type == b.type && a.value == b.value && a.off == b.off; }

// Every instrument a note of the patterns names.
std::set<int> named_instruments(const Project& p) {
    std::set<int> out;
    for (int t = 0; t < 8; ++t)
        for (int pattern = 0; pattern < tt::PATTERNS; ++pattern)
            for (int step = 0; step < tt::ALL_STEPS; ++step) {
                const PhraseStep* s = tt::find_step(p, t, pattern, step);
                if (s && songcore::step_has_note(*s)) out.insert(s->instrument);
            }
    return out;
}

// Copies into `expected` (the song as it was) every change TABLETOP may make, and says whether what is
// left equals the song as it is. `live`: LIVE 4 was on the table.
bool only_shown_changed(const Project& before, const Project& after, const tt::Rig& rig,
                        const std::vector<tt::Device>& devices, bool sequencers = false, bool live = false,
                        bool boxes = false) {
    Project expected = before;
    bool ok = true;
    const auto fail = [&](const char* why, int a, int b) {
        std::printf("  not allowed: %s (%d, %d)\n", why, a, b);
        ok = false;
    };

    // The AUTO row and its length box: the knob lanes of the synths that have them, and of no other track.
    const auto lane_of_synth = [&](const songcore::KnobLane& l) {
        return l.pattern >= 0 && l.pattern < tt::PATTERNS &&
               std::any_of(devices.begin(), devices.end(), [&](const tt::Device& d) {
                   return tt::has_lane(d) && d.tracks[0] == l.track;
               });
    };
    for (const auto& [from, to] : {std::pair{&before, &after}, std::pair{&after, &before}})
        for (const songcore::KnobLane& l : from->knobLanes) {
            const songcore::KnobLane* other = songcore::find_lane(*to, l.track, l.pattern);
            if (!lane_of_synth(l) && (!other || other->steps != l.steps || other->lock != l.lock || other->length != l.length))
                fail("a knob lane", l.track, l.pattern);
        }
    expected.knobLanes = after.knobLanes;

    // Mutes are on the panel, and R+A moves all of them.
    for (size_t t = 0; t < after.tracks.size(); ++t) expected.tracks[t].mute = after.tracks[t].mute;
    expected.tabletop = after.tabletop;   // the table and its cables
    expected.dryMute = after.dryMute;
    expected.reverbMute = after.reverbMute;
    expected.delayMute = after.delayMute;

    // The desk: every track's fader and MIX, and the knobs of each strip's instrument. MIDI OUT has no
    // send.
    for (size_t t = 0; t < after.tracks.size(); ++t) expected.tracks[t].volume = after.tracks[t].volume;
    for (size_t t = 0; t < after.tracks.size(); ++t) expected.tracks[t].sendPost = after.tracks[t].sendPost;   // PRE / POST
    expected.masterVolume = after.masterVolume;
    // DRIVE: a knob on every channel and MIX.
    for (size_t t = 0; t < after.tracks.size(); ++t) {
        expected.tracks[t].drive      = after.tracks[t].drive;
        expected.tracks[t].driveGroup = after.tracks[t].driveGroup;
    }
    expected.masterDrive = after.masterDrive;
    // The insert jacks of every strip; MIX's LIMIT and its GAIN.
    for (size_t t = 0; t < after.tracks.size(); ++t) expected.tracks[t].insert = after.tracks[t].insert;
    expected.masterInsert   = after.masterInsert;
    expected.limiterPreGain = after.limiterPreGain;
    // The strips of MIX and of the returns (tabletop/returns.h): level, FILT, PAN, EQ, PRE / POST and the
    // sends to REV and DEL.
    expected.masterFilter     = after.masterFilter;
    expected.masterPan        = after.masterPan;
    expected.reverbWet        = after.reverbWet;
    expected.delayWet         = after.delayWet;
    expected.delay.reverbSend = after.delay.reverbSend;
    const auto strip_eq = [&](int was, int is, int& out) {
        if (was == is) return;
        if (is >= 0 && !tt::eq_is_mixers(after.eqPresets[static_cast<size_t>(is)])) fail("an EQ of no shape", -1, is);
        out = is;
    };
    strip_eq(before.masterEqSlot, after.masterEqSlot, expected.masterEqSlot);
    for (size_t bus = 0; bus < after.fxSlots.size(); ++bus) {
        songcore::BusSlot& e = expected.fxSlots[bus];
        const songcore::BusSlot& is = after.fxSlots[bus];
        e.wet = is.wet, e.drive = is.drive, e.filter = is.filter, e.pan = is.pan, e.sendPost = is.sendPost;
        e.insert = is.insert;
        e.mute = is.mute, e.send[songcore::BUS_REV] = is.send[songcore::BUS_REV];
        e.send[songcore::BUS_DEL] = is.send[songcore::BUS_DEL];
        strip_eq(before.fxSlots[bus].eqSlot, is.eqSlot, e.eqSlot);
    }
    std::vector<int> strips;
    for (int t = 0; t < tt::STRIPS; ++t)
        for (const Project* song : {&before, &after})
            for (const tt::Rig& table : {rig, tt::Rig{}}) strips.push_back(tt::strip_instrument(*song, table, t));
    for (const tt::Device& d : devices) {
        strips.push_back(d.instrument);
        strips.insert(strips.end(), d.pads, d.pads + tt::CRATE_PADS);
    }
    // LIVE 4 turns the knobs of every sound of a group.
    if (live) {
        for (const Project* song : {&before, &after})
            for (const int id : named_instruments(*song)) strips.push_back(id);
    }
    // An EQ preset the mixer may write: nothing made on it yet, or one of its own shape.
    const auto mixers = [](const songcore::EqPreset& e) { return tt::eq_is_empty(e) || tt::eq_is_mixers(e); };
    const auto preset = [](const Project& p, int slot) -> const songcore::EqPreset& {
        return p.eqPresets[static_cast<size_t>(slot)];
    };
    for (const int id : strips) {
        if (id < 0 || id >= static_cast<int>(after.instruments.size())) continue;
        const size_t i = static_cast<size_t>(id);
        const songcore::Instrument &was = before.instruments[i], &is = after.instruments[i];
        expected.instruments[i].volume = is.volume;
        expected.instruments[i].pan    = is.pan;
        if (is.instrumentType != songcore::InstrumentType::EXTERNAL) {
            expected.instruments[i].reverbSend = is.reverbSend;
            expected.instruments[i].delaySend  = is.delaySend;
        }
        if (was.eqSlot != is.eqSlot) {
            if (was.eqSlot >= 0 && !mixers(preset(before, was.eqSlot))) fail("the user's EQ taken off", id, was.eqSlot);
            if (is.eqSlot >= 0 && !tt::eq_is_mixers(preset(after, is.eqSlot))) fail("an EQ of no shape", id, is.eqSlot);
            expected.instruments[i].eqSlot = is.eqSlot;
        }
    }
    for (int slot = 0; slot < static_cast<int>(after.eqPresets.size()); ++slot) {
        if (!mixers(preset(before, slot)) || !mixers(preset(after, slot))) continue;
        if (!boxes && (before.reverbInputEq == slot || before.delayInputEq == slot)) continue;
        expected.eqPresets[static_cast<size_t>(slot)] = preset(after, slot);
    }
    // A mixer's FILT: the instrument's filter, and the old one kept in the table. A device's own FILT and
    // CUT knobs can move a filter before the mixer's knob takes it.
    std::set<int> knobbed;
    for (const tt::Device& d : devices)
        if (tt::fields_of(d.kind).count > 0) knobbed.insert(d.instrument);
    for (const songcore::TableFilter& f : after.tabletop.kept) {
        const size_t i = static_cast<size_t>(f.instrument);
        const songcore::Instrument& was = before.instruments[i];
        if (!knobbed.count(f.instrument) && (f.type != was.filterType || f.cut != was.filterCut))
            fail("a filter kept wrong", f.instrument, f.cut);
        expected.instruments[i].filterType = after.instruments[i].filterType;
        expected.instruments[i].filterCut  = after.instruments[i].filterCut;
    }

    // The rack: the buses themselves, REV's and DEL's returns, and every device's sends. A box taken
    // off takes every instrument's send to it.
    if (boxes) {
        // The input EQ of REV and DEL, on their box screens.
        strip_eq(before.reverbInputEq, after.reverbInputEq, expected.reverbInputEq);
        strip_eq(before.delayInputEq, after.delayInputEq, expected.delayInputEq);
        expected.fxSlots   = after.fxSlots;
        expected.reverbWet = after.reverbWet;
        expected.delayWet  = after.delayWet;
        for (size_t i = 0; i < after.instruments.size(); ++i)
            for (int bus = songcore::BUS_EXTRA_FIRST; bus < songcore::BUS_COUNT; ++bus) {
                const size_t k = static_cast<size_t>(bus - songcore::BUS_EXTRA_FIRST);
                const bool device = std::any_of(devices.begin(), devices.end(), [&](const tt::Device& d) {
                    const std::vector<int> ids = tt::device_sounds(d);
                    return std::count(ids.begin(), ids.end(), static_cast<int>(i)) > 0;
                });
                if (device || after.instruments[i].fxSends[k] == 0)
                    expected.instruments[i].fxSends[k] = after.instruments[i].fxSends[k];
            }
    }

    // LIVE 4: MIX's effect, depth and echo.
    if (live) {
        expected.masterBusFx    = after.masterBusFx;
        expected.ottDepth       = after.ottDepth;
        expected.dustDepth      = after.dustDepth;
        expected.delay.feedback = after.delay.feedback;
    }

    // Which panels show each phrase. A phrase no chain had may be taken by any, written and, by a
    // shorter length, let go again.
    std::vector<std::set<size_t>> shown(after.phrases.size());
    std::vector<bool>             unused(after.phrases.size(), true);
    for (const songcore::Chain& c : before.chains)
        for (const int ref : c.phraseRefs)
            if (ref >= 0) unused[static_cast<size_t>(ref)] = false;
    for (size_t id = 0; id < shown.size(); ++id)
        if (unused[id] && tt::phrase_is_fresh(before.phrases[id]))
            for (size_t k = 0; k < devices.size(); ++k) shown[id].insert(k);

    for (size_t k = 0; k < devices.size(); ++k) {
        const tt::Device& d = devices[k];
        for (int i = 0; i < d.trackCount; ++i) {
            const size_t t = static_cast<size_t>(d.tracks[i]);
            const std::vector<int>&was = before.tracks[t].chainRefs, &is = after.tracks[t].chainRefs;
            // A new chain goes into an empty cell of a pattern.
            for (size_t row = 0; row < std::max(was.size(), is.size()); ++row) {
                const int w = row < was.size() ? was[row] : -1, n = row < is.size() ? is[row] : -1;
                if (w != n && (w != -1 || row >= tt::PATTERNS))
                    fail("song cell", static_cast<int>(t), static_cast<int>(row));
            }
            expected.tracks[t].chainRefs = is;
            for (int pattern = 0; pattern < tt::PATTERNS; ++pattern) {
                const int c = songcore::chain_at(after, static_cast<int>(t), pattern);
                if (c < 0) continue;
                const songcore::Chain &cw = before.chains[static_cast<size_t>(c)],
                                      &cn = after.chains[static_cast<size_t>(c)];
                for (size_t row = 0; row < cn.phraseRefs.size(); ++row) {
                    // Length adds rows and takes rows off; it does not swap the phrase of one.
                    if (cw.phraseRefs[row] != cn.phraseRefs[row] && cw.phraseRefs[row] != -1 &&
                        cn.phraseRefs[row] != -1)
                        fail("chain row", c, static_cast<int>(row));
                    if (cn.phraseRefs[row] >= 0) shown[static_cast<size_t>(cn.phraseRefs[row])].insert(k);
                    if (cw.phraseRefs[row] >= 0) shown[static_cast<size_t>(cw.phraseRefs[row])].insert(k);
                }
                expected.chains[static_cast<size_t>(c)].phraseRefs = cn.phraseRefs;
            }
        }
    }

    for (size_t id = 0; id < after.phrases.size(); ++id) {
        if (shown[id].empty()) continue;
        // BOOM's panel shows HIT; a synth's shows LEG (the slide) and OFF. All show HOP 00.
        // CRATE's panel shows the notes of its pads, and no command but HOP.
        bool drum = false, synth = false, chords = false;
        std::vector<int> instruments;
        for (const size_t k : shown[id]) {
            chords = chords || tt::plays_chords(devices[k].kind);
            if (devices[k].kind == tt::DeviceKind::DRUM) drum = true;
            else if (devices[k].kind != tt::DeviceKind::CRATE) synth = true;
            instruments.push_back(devices[k].instrument);
            for (const int pad : devices[k].pads)
                if (pad >= 0) instruments.push_back(pad);
        }
        const auto mine = [&](int instrument) {
            return std::find(instruments.begin(), instruments.end(), instrument) != instruments.end();
        };
        for (size_t i = 0; i < after.phrases[id].steps.size(); ++i) {
            const PhraseStep &w = before.phrases[id].steps[i], &n = after.phrases[id].steps[i];
            const int at = static_cast<int>(i), pid = static_cast<int>(id);
            const auto shownFx = [&](const FxSlot& f, bool writes) {
                return f.type == songcore::FX_NONE || (drum && f.type == songcore::FX_HIT) ||
                       // SWING: GRV on step 1, of one of the knob's grooves. A chance may move it over.
                       (at == 0 && f.type == songcore::FX_GRV && !f.off &&
                        (!writes || tt::swing_rung(after.grooves[static_cast<size_t>(f.value)]) >= 0)) ||
                       (synth && f.type == songcore::FX_LEG && (!writes || (f.value == 0 && !f.off))) ||
                       // CHORD writes on a device that plays chords; taking a note off clears it on any.
                       (synth && f.type == songcore::FX_CHD && !f.off && (!writes || chords)) ||
                       // A sequencer also shows the gate, the shift, the chance and the arpeggio.
                       (sequencers && synth && !f.off &&
                        (f.type == songcore::FX_KILL || f.type == songcore::FX_LAT || f.type == songcore::FX_CHA ||
                         f.type == songcore::FX_ARC || f.type == songcore::FX_ARPEGGIO ||
                         f.type == songcore::FX_REPEAT)) ||
                       (f.type == songcore::FX_HOP && f.value == 0 && !f.off);
            };
            for (size_t k = 0; k < w.fx.size(); ++k)
                if (!fx_equal(w.fx[k], n.fx[k]) && (!shownFx(w.fx[k], false) || !shownFx(n.fx[k], true)))
                    fail("command", pid, at);
            // The note is one of the panel's own or nobody's.
            if (w.note != n.note || w.instrument != n.instrument || w.volume != n.volume) {
                const PhraseStep none;
                if (songcore::step_has_note(w) && !mine(w.instrument)) fail("another sound's note", pid, at);
                if (songcore::step_has_note(n) && !mine(n.instrument)) fail("note of no device", pid, at);
                if (!songcore::step_has_note(n)) {
                    const bool off = synth && songcore::note_is_off(n.note);
                    // Taking a note off leaves the columns as a new step has them; an OFF only sets the note.
                    const bool reset = n.instrument == none.instrument && n.volume == none.volume;
                    const bool kept  = n.instrument == w.instrument && n.volume == w.volume;
                    if ((n.note != none.note && !off) || (!reset && !(kept && !songcore::step_has_note(w))))
                        fail("values without a note", pid, at);
                }
            }
            expected.phrases[id].steps[i] = n;
        }
    }

    // CRATE's pads: a free slot becomes a sampler with the pad's name and a sample. A knob sets TUNE (the
    // root), START, END, REV, DEL or the file.
    for (const tt::Device& d : devices)
        for (int pad = 0; pad < tt::CRATE_PADS; ++pad) {
            if (d.pads[pad] < 0) continue;
            const size_t i = static_cast<size_t>(d.pads[pad]);
            const songcore::Instrument& was = before.instruments[i];
            const songcore::Instrument& is  = after.instruments[i];
            songcore::Instrument&       e   = expected.instruments[i];
            if (tt::instrument_in_use(is) && !tt::instrument_in_use(was)) {
                if (is.instrumentType != InstrumentType::SAMPLER || is.name != tt::crate_pad_name(pad))
                    fail("a pad of the wrong make", d.pads[pad], pad);
                e.instrumentType   = is.instrumentType;
                e.name             = is.name;
                e.transposeEnabled = is.transposeEnabled;
            } else if (was.instrumentType != is.instrumentType || was.name != is.name) {
                fail("a slot in use", d.pads[pad], pad);
            }
            e.root           = is.root;
            e.sampleStart    = is.sampleStart;
            e.sampleEnd      = is.sampleEnd;
            e.sampleFilePath = is.sampleFilePath;
            e.sliceMarkers   = is.sliceMarkers;
        }

    // A new device: a free slot becomes its type. A knob sets a value of its own kind.
    for (const tt::Device& d : devices) {
        if (d.instrument < 0) continue;
        const size_t i = static_cast<size_t>(d.instrument);
        const songcore::Instrument& was = before.instruments[i];
        const songcore::Instrument& is  = after.instruments[i];
        const InstrumentType type = tt::kind_def(d.kind).type;
        const bool made = tt::instrument_in_use(is) && !tt::instrument_in_use(was);
        if (made) {
            if (is.instrumentType != type) fail("a slot of the wrong type", d.instrument, 0);
            expected.instruments[i].instrumentType   = is.instrumentType;
            expected.instruments[i].name             = is.name;
            expected.instruments[i].transposeEnabled = is.transposeEnabled;
            // A SOUNDFONT device starts on the factory's.
            if (type == InstrumentType::SOUNDFONT) expected.instruments[i].soundfontPath = is.soundfontPath;
            // A SAMPLER device starts on a factory sample.
            if (d.kind == tt::DeviceKind::SAMPLER) expected.instruments[i].sampleFilePath = is.sampleFilePath;
        } else if (was.instrumentType != is.instrumentType) {
            fail("a slot in use", d.instrument, 0);
        }
        // BOOM's knobs, switches and ACCENT LEVEL. The panel has no mute of one drum.
        if (d.kind == tt::DeviceKind::DRUM) {
            if (is.drum.mute != was.drum.mute) fail("a drum muted", d.instrument, is.drum.mute);
            expected.instruments[i].drum = is.drum;
            continue;
        }
        if (const synth::va::Engine* e = tt::engine_of(d.kind)) {
            const std::string key = e->key();
            const auto patch = is.va.find(key);
            if (patch == is.va.end()) expected.instruments[i].va.erase(key);
            else {
                const auto had = was.va.find(key);
                // Only a panel with PATCH shows a preset, so only it may change one.
                if (!tt::has_patches(d.kind) && patch->second.preset != (had == was.va.end() ? 0 : had->second.preset))
                    fail("preset", d.instrument, 0);
                expected.instruments[i].va[key] = patch->second;
            }
            continue;
        }
        for (int k = 0; k < tt::knob_count(d.kind); ++k)
            tt::set_knob(expected.instruments[i], d.kind, k, tt::knob_at(is, d.kind, k).value);
    }

    // SWING fills a groove slot that nothing was made on.
    for (size_t i = 1; i < after.grooves.size(); ++i) {
        const songcore::Groove &was = before.grooves[i], &is = after.grooves[i];
        if (was.name.empty() && was.steps == songcore::Groove(static_cast<int>(i)).steps && tt::swing_rung(is) >= 0)
            expected.grooves[i] = is;
    }

    if (songcore::serialize_project(expected) != songcore::serialize_project(after)) {
        std::printf("  not allowed: another field changed\n");
        ok = false;
    }
    return ok;
}

// The checker itself notices a change outside the panel.
void test_checker() {
    App a;
    a.open();
    a.hit(0, 0);
    const Project before = a.p();
    Project bad = before;
    bad.tempo = 99;
    std::printf("(four refusals expected)\n");
    const std::vector<tt::Device> on(a.s.tabletop.rig.device, a.s.tabletop.rig.device + a.s.tabletop.rig.count);
    CHECK(!only_shown_changed(before, bad, a.s.tabletop.rig, on));
    bad = before;
    bad.phrases[200].steps[3].volume = 1;
    CHECK(!only_shown_changed(before, bad, a.s.tabletop.rig, on));
    bad = before;
    bad.phrases[0].steps[3].fx[0] = FxSlot{songcore::FX_HOP, 4, false};
    CHECK(!only_shown_changed(before, bad, a.s.tabletop.rig, on));
    bad = before;
    bad.instruments[50].pan = 1;   // no strip has it
    CHECK(!only_shown_changed(before, bad, a.s.tabletop.rig, on));
    std::printf("ok: the checker sees a change the tabletop may not make\n");
}

// Every device that has been on the table, with the tracks and the instrument it had.
void remember(const tt::Rig& rig, std::vector<tt::Device>& seen) {
    for (int k = 0; k < rig.count; ++k) {
        const tt::Device& d = rig.device[k];
        const bool had = std::any_of(seen.begin(), seen.end(), [&](const tt::Device& o) {
            return o.kind == d.kind && o.instrument == d.instrument && o.trackCount == d.trackCount &&
                   std::equal(o.tracks, o.tracks + tt::MAX_DEVICE_TRACKS, d.tracks) &&
                   std::equal(o.pads, o.pads + tt::CRATE_PADS, d.pads);
        });
        if (!had) seen.push_back(d);
    }
}

// Every button the popup takes, pressed at random.
bool mash(App& a, unsigned seed, int presses, std::vector<tt::Device>& seen, bool& live, bool& boxes) {
    bool sequencers = false;   // one stood on the table
    std::mt19937 rng(seed);
    const Button way[] = {Button::DPAD_UP, Button::DPAD_DOWN, Button::DPAD_LEFT, Button::DPAD_RIGHT};
    for (int i = 0; i < presses; ++i) {
        a.now += rng() % 400;
        remember(a.s.tabletop.rig, seen);
        sequencers = sequencers || tt::seq_count(a.s.tabletop.rig) > 0;
        live       = live || a.s.tabletop.live();
        boxes      = boxes || a.s.tabletop.screen == tt::Screen::RACK || a.s.tabletop.screen == tt::Screen::BOX ||
                (a.s.tabletop.screen == tt::Screen::SHELF && a.s.tabletop.tab == tt::SHELF_BOXES);
        // The table's places are few: now and then, jump to a screen.
        if (rng() % 60 == 0) {
            while (a.s.tabletop.screen != tt::Screen::TABLE) a.tap(Button::B);
            a.s.tabletop.cell = static_cast<int>(rng() % static_cast<unsigned>(tt::table_count(a.s.tabletop.rig)));
            // Half the jumps go to a sequencer, where there is one.
            const int seqs = tt::seq_count(a.s.tabletop.rig);
            if (seqs > 0 && rng() % 2)
                a.s.tabletop.cell = a.s.tabletop.rig.count + static_cast<int>(rng() % static_cast<unsigned>(seqs));
            a.a();
        }
        if (rng() % 25 == 0 && a.s.tabletop.screen != tt::Screen::TABLE) a.tap(Button::B);
        switch (rng() % 12) {
            case 0: case 1: case 2: a.tap(way[rng() % 4]); break;
            case 3: case 4: case 5: a.tap(Button::A); break;
            case 6: a.chord(Button::A, rng() % 2 ? Button::B : Button::START); break;
            case 7: a.chord(Button::A, way[rng() % 4]); break;
            case 8: a.chord(Button::B, way[rng() % 4]); break;
            case 9: a.chord(Button::L_SHIFT, rng() % 2 ? Button::START : Button::R_SHIFT); break;
            case 10:
                if (rng() % 2) a.latch(rng() % 2 ? Button::A : Button::B);
                else a.chord(Button::R_SHIFT, way[rng() % 4]);
                break;
            default: if (rng() % 4 == 0) a.tap(Button::START); a.run(2); break;
        }
        // R+up goes to PROJECT; R+down comes back.
        if (a.s.tabletop.away) a.chord(Button::R_SHIFT, Button::DPAD_DOWN);
        CHECK(a.s.tabletop.open);
        remember(a.s.tabletop.rig, seen);
        live = live || a.s.tabletop.live();
    }
    return sequencers || tt::seq_count(a.s.tabletop.rig) > 0;
}

// ─── Two sounds on one step ──────────────────────────────────────────────────────────────────────

int knob_named(tt::DeviceKind kind, const std::string& name) {
    const songcore::Instrument fresh;
    for (int i = 0; i < tt::knob_count(kind); ++i)
        if (name == tt::knob_at(fresh, kind, i).name) return i;
    CHECK(false);
    return 0;
}

// ─── Macro knobs ─────────────────────────────────────────────────────────────────────────────────

// The macro knob `which` of the panel on screen, and its screen.
void open_macro(App& a, int which) {
    on(a, tt::Row::MACRO, 0);
    a.view().macro = which;
    a.a();
    CHECK(a.s.tabletop.screen == tt::Screen::MACRO && a.s.tabletop.macroRow == 0);
}

// ADD on the macro's screen, with the panel's cursor on the knob to join.
void add_to_macro(App& a, int knob) {
    a.view().knob = knob;
    const tt::Macro& m = a.s.tabletop.rig.device[a.s.tabletop.device].macro[a.view().macro];
    const int was = m.count;
    for (int i = 0; i <= tt::MACRO_KNOBS_MOST && a.s.tabletop.macroRow != was + 1; ++i) a.tap(Button::DPAD_DOWN);
    a.a();
    CHECK(m.count == was + 1 && a.s.tabletop.macroRow == was + 1);
}

// FROM or TO of the target under the cursor turned to `to`, by buttons.
void set_end(App& a, int column, int to) {
    for (int i = 0; i < 3 && a.s.tabletop.macroCol != column; ++i) a.tap(Button::DPAD_RIGHT);
    const tt::Macro& m = a.s.tabletop.rig.device[a.s.tabletop.device].macro[a.view().macro];
    const tt::MacroTarget& t = m.target[a.s.tabletop.macroRow - 1];
    const int& value = column == 1 ? t.from : t.to;
    for (int i = 0; i < 40 && value != to; ++i)
        a.chord(Button::A, to - value >= 16 ? Button::DPAD_UP : value - to >= 16 ? Button::DPAD_DOWN
                                  : to > value ? Button::DPAD_RIGHT : Button::DPAD_LEFT);
    CHECK(value == to);
}

void test_macros() {
    App a;
    a.open_table();
    CHECK(a.place(tt::DeviceKind::POLY));
    a.a();
    CHECK(a.s.tabletop.panel() && a.s.tabletop.device == 3);
    on(a, tt::Row::STEPS, 0);
    a.a();
    const tt::Device& d = a.s.tabletop.rig.device[3];
    const int cut = knob_named(tt::DeviceKind::POLY, "CUTOFF"), res = knob_named(tt::DeviceKind::POLY, "RESO");
    const auto value = [&](int knob) {
        return tt::knob_at(a.p().instruments[static_cast<size_t>(d.instrument)], tt::DeviceKind::POLY, knob).value;
    };
    const int cut0 = value(cut), res0 = value(res);

    // An empty macro says so and writes nothing.
    on(a, tt::Row::MACRO, 0);
    const std::string empty = a.blob();
    a.chord(Button::A, Button::DPAD_UP);
    CHECK(a.blob() == empty && a.s.statusMessage == "NO KNOB IN M1");

    // Picking its knobs turns none of them. A knob joins from where it stands, to the top.
    const std::string music = a.music();
    open_macro(a, 0);
    add_to_macro(a, cut);
    CHECK(d.macro[0].target[0].knob == cut && d.macro[0].target[0].from == cut0 && d.macro[0].target[0].to == 0xFF);
    add_to_macro(a, res);
    set_end(a, 1, 0xE0);   // TO below FROM turns it the other way
    set_end(a, 2, 0x20);
    CHECK(a.music() == music && d.macro[0].count == 2);
    a.tap(Button::B);
    CHECK(a.s.tabletop.panel() && a.view().row == tt::Row::MACRO);

    // Turned to FF and back, each knob goes to its TO and its FROM. The sound follows.
    const std::string low = a.r.render(a.p());
    for (int i = 0; i < 16; ++i) a.chord(Button::A, Button::DPAD_UP);
    CHECK(d.macro[0].value == 0xFF && value(cut) == 0xFF && value(res) == 0x20);
    CHECK(a.r.render(a.p()) != low);
    for (int i = 0; i < 16; ++i) a.chord(Button::A, Button::DPAD_DOWN);
    CHECK(d.macro[0].value == 0 && value(cut) == cut0 && value(res) == 0xE0 && res0 != 0xE0);
    // Half way is half way.
    for (int i = 0; i < 8; ++i) a.chord(Button::A, Button::DPAD_UP);
    CHECK(d.macro[0].value == 0x80 && value(cut) == tt::macro_value(d.macro[0].target[0], 0x80));
    CHECK(value(cut) > cut0 && value(cut) < 0xFF && value(res) < 0xE0 && value(res) > 0x20);
    a.chord(Button::A, Button::B);
    CHECK(d.macro[0].value == 0 && value(cut) == cut0);

    // Half way again, for what is saved.
    a.chord(Button::A, Button::DPAD_UP);
    CHECK(d.macro[0].value == 16 && value(cut) > cut0);

    // Saved with the table, and back.
    const Project saved = songcore::parse_project(nlohmann::json::parse(a.blob()));
    CHECK(saved.tabletop == a.p().tabletop);
    const tt::Macro back = tt::song_rig(saved).device[3].macro[0];
    CHECK(back.count == 2 && back.value == 16 && back.target[1].knob == res && back.target[1].from == 0xE0 &&
          back.target[1].to == 0x20);

    // A file with nonsense: the knobs that are none are dropped, a value out of range is held in it.
    Project odd = a.p();
    odd.tabletop.devices[3].macros[0].knobs = {999, 0, 9, -1, 0, 9, cut, -500, 9000, res};
    tt::Rig read = tt::song_rig(odd);
    tt::check_macros(read);
    CHECK(read.device[3].macro[0].count == 1 && read.device[3].macro[0].target[0].knob == cut);
    songcore::Instrument ins = odd.instruments[static_cast<size_t>(d.instrument)];
    for (const int at : {0, 0xFF}) {
        read.device[3].macro[0].value = at;
        tt::apply_macro(ins, tt::DeviceKind::POLY, read.device[3].macro[0]);
        const int v = tt::knob_at(ins, tt::DeviceKind::POLY, cut).value;
        CHECK(v >= 0 && v <= 0xFF);
    }

    // Every synth: eight knobs in a macro, turned up and down, each in its range. The drum machines
    // have no macro knobs.
    for (int k = 0; k < tt::KIND_COUNT; ++k) {
        const tt::DeviceKind kind = static_cast<tt::DeviceKind>(k);
        App b;
        lone_device(b, kind);
        if (tt::is_drum(kind)) {
            CHECK(!tt::kind_has_row(kind, tt::Row::MACRO));
            continue;
        }
        const tt::Device& dev = b.s.tabletop.rig.device[b.s.tabletop.device];
        open_macro(b, 1);
        const int count = std::min(tt::knob_count(kind), tt::MACRO_KNOBS_MOST);
        for (int i = 0; i < count; ++i) add_to_macro(b, i);
        CHECK(dev.macro[1].count == count);
        a.s.statusMessage.clear();
        for (int i = 0; i < 40 && b.s.tabletop.macroRow != 0; ++i) b.tap(Button::DPAD_UP);
        for (const Button way : {Button::DPAD_UP, Button::DPAD_DOWN})
            for (int i = 0; i < 16; ++i) {
                b.chord(Button::A, way);
                const songcore::Instrument now = dev.instrument < 0
                                                     ? songcore::Instrument{}
                                                     : b.p().instruments[static_cast<size_t>(dev.instrument)];
                for (int n = 0; n < count; ++n) {
                    const tt::Knob knob = tt::knob_at(now, kind, n);
                    CHECK(knob.value >= tt::knob_low(knob) && knob.value <= knob.top);
                }
            }
        CHECK(dev.macro[1].value == 0);
    }
    std::printf("ok: 2 macro knobs on each synth move their knobs from FROM to TO, and are saved with the table\n");
}

void test_second_sounds() {
    // A new CRATE: one track, and a step takes all eight pads.
    App a;
    a.open_table();
    CHECK(a.place(tt::DeviceKind::CRATE));
    a.a();
    const tt::Device& d = a.s.tabletop.rig.device[3];
    CHECK(d.trackCount == 1);
    const auto step = [&](App& app, int track, int i) { return tt::find_step(app.p(), track, 0, i); };
    const auto hit  = [](App& app, int pad, int i) {
        app.view().row  = tt::Row::STEPS;
        app.view().pad  = pad;
        app.view().step = i;
        app.a();
    };
    hit(a, 0, 0);
    const std::string kick = a.r.render(Project(a.p()));
    a.r.load(Project(a.p()));
    for (int pad = 1; pad < tt::CRATE_PADS; ++pad) hit(a, pad, 0);
    CHECK(d.trackCount == 1 && step(a, d.tracks[0], 0)->more.size() == 7);
    for (int pad = 0; pad < tt::CRATE_PADS; ++pad) CHECK(tt::step_plays(*step(a, d.tracks[0], 0), d.pads[pad]));
    const std::string all = a.r.render(Project(a.p()));
    CHECK(audible(all) && all != kick);
    a.r.load(Project(a.p()));
    {   // The panel draws all eight: a mark in each pad's lane, at step 1.
        TrackerLayout layout;
        Canvas        canvas;
        layout.draw(canvas, a.s);
        for (int pad = 0; pad < tt::CRATE_PADS; ++pad)
            CHECK(canvas.pixels()[(208 + pad * 10 + 3) * 640 + 30] != a.s.theme.background);
    }
    // The file keeps them.
    CHECK(songcore::serialize_project(a.p()).find("\"more\"") != std::string::npos);
    // ACCENT is the pad's own.
    a.view().row  = tt::Row::ACCENT;
    a.view().pad  = 3;
    a.view().step = 0;
    a.a();
    {
        PhraseStep s = *step(a, d.tracks[0], 0);
        CHECK(*tt::pad_volume(s, d.pads[3]) == tt::CRATE_ACCENT && *tt::pad_volume(s, d.pads[0]) == tt::CRATE_PLAIN);
    }
    // Off one by one, the first too: the next takes its place; then the step is empty.
    for (int pad = 0; pad < tt::CRATE_PADS; ++pad) {
        hit(a, pad, 0);
        CHECK(!tt::step_plays(*step(a, d.tracks[0], 0), d.pads[pad]));
    }
    CHECK(tt::step_is_blank(*step(a, d.tracks[0], 0)) && step(a, d.tracks[0], 0)->more.empty());

    // An older CRATE keeps its two tracks, and takes no further one.
    const Project old = older_song(true);
    App b(&old);
    b.open_table();
    b.s.tabletop.cell = b.s.tabletop.device = 3;
    b.a();
    const tt::Device& crate = b.s.tabletop.rig.device[3];
    CHECK(crate.trackCount == 2);
    hit(b, 0, 0);
    hit(b, 1, 0);
    CHECK(crate.trackCount == 2 && step(b, 5, 0)->instrument == crate.pads[0] && !step(b, 5, 0)->ownLane);
    CHECK(step(b, 5, 0)->more.size() == 1 && step(b, 5, 0)->more[0].instrument == crate.pads[1]);

    // An older table with a drum machine on empty tracks gives one up when a new device needs it.
    Project full = older_song();
    App c(&full);
    c.open_table();
    for (const tt::DeviceKind kind : {tt::DeviceKind::POLY, tt::DeviceKind::SUCKER, tt::DeviceKind::FM,
                                      tt::DeviceKind::MACRO, tt::DeviceKind::SAMPLER})
        CHECK(c.place(kind));
    CHECK(c.s.tabletop.rig.count == 8 && c.drum().trackCount == 1);

    // BOOM: the closed hat stops the open one, on one step as on the machine.
    App e;
    e.open();
    e.hit(PAD_CH, 0);
    const std::string chh = e.r.render(Project(e.p()));
    e.r.load(Project(e.p()));
    e.hit(PAD_CH + 1, 0);
    CHECK(e.drum().trackCount == 1 &&
          songcore::drum_step_mask(*step(e, 0, 0), e.drum().instrument) == (1 << drums::CH | 1 << drums::OH));
    const std::string two = e.r.render(Project(e.p()));
    CHECK(two.size() >= chh.size());
    std::printf("ok: a step takes every pad and drum, and no further track\n");
}

// ORBIT: rings onto the drum machines' steps, and read back from them.
void test_orbit() {
    App a;
    a.open_table();
    CHECK(a.place_seq(tt::SeqKind::ORBIT));
    tt::Rig&  rig  = a.s.tabletop.rig;
    tt::Seq&  seq  = rig.seq[static_cast<int>(tt::SeqKind::ORBIT)];
    CHECK(seq.part[0] == 0 && rig.device[0].kind == tt::DeviceKind::DRUM);   // the drum machine, no synth
    a.open_seq(tt::SeqKind::ORBIT);
    CHECK(a.seq_view().row == tt::SeqRow::KNOBS && a.seq_view().key == 0);
    CHECK(help_topic(a.s) == HelpTopic::TT_ORBIT_VOICE);

    const auto hits = [&](int pad, int length = tt::BLOCK) {
        const tt::Device& d = rig.device[seq.part[0]];
        std::string out;
        for (int i = 0; i < length; ++i) {
            const bool crate = d.kind == tt::DeviceKind::CRATE;
            out += tt::orbit_hit(a.p(), d, crate ? pad : tt::PAD_VOICE[pad], 0, i) ? 'x' : '.';
        }
        return out;
    };
    const auto turn = [&](int lane, tt::OrbitColumn column, Button way, int times = 1) {
        a.seq_view().row  = tt::SeqRow::KNOBS;
        a.seq_view().key  = lane;
        a.seq_view().knob = static_cast<int>(column);
        for (int i = 0; i < times; ++i) a.chord(Button::A, way);
    };

    const Project before = a.p();
    turn(0, tt::OrbitColumn::PULSES, Button::DPAD_UP);
    CHECK(hits(0) == "x...x...x...x..." && !a.s.confirm.is_open());
    turn(1, tt::OrbitColumn::PULSES, Button::DPAD_UP);
    turn(1, tt::OrbitColumn::ROTATE, Button::DPAD_RIGHT, 2);
    CHECK(hits(4) == "..x...x...x...x.");
    turn(2, tt::OrbitColumn::STEPS, Button::DPAD_DOWN, 2);
    turn(2, tt::OrbitColumn::PULSES, Button::DPAD_RIGHT);
    turn(2, tt::OrbitColumn::ROTATE, Button::DPAD_UP);
    CHECK(hits(2) == "....x.......x...");
    CHECK(hits(0) == "x...x...x...x..." && hits(4) == "..x...x...x...x.");
    CHECK(only_shown_changed(before, a.p(), rig, {rig.device[0]}));

    // It plays.
    a.tap(Button::START);
    CHECK(a.run(400) > 0.01f);
    a.tap(Button::START);

    // The rings come back from the song: the same table opened again knows nothing of the turns.
    {
        App b(&a.p());
        b.open_table();
        b.open_seq(tt::SeqKind::ORBIT);
        const tt::Device& d = b.s.tabletop.rig.device[0];
        tt::Ring ring;
        CHECK(tt::ring_of(tt::lane_steps(b.p(), d, tt::PAD_VOICE[0], 0, tt::BLOCK), tt::Ring{}, ring) &&
              ring == (tt::Ring{16, 4, 0}));
        CHECK(tt::ring_of(tt::lane_steps(b.p(), d, tt::PAD_VOICE[4], 0, tt::BLOCK), tt::Ring{}, ring) &&
              ring == (tt::Ring{16, 4, 2}));
    }

    // A hit put by hand is in no ring: the turn asks first.
    const int kick_track = tt::drum_track(rig.device[0], tt::PAD_VOICE[0]);
    CHECK(tt::make_step(a.p(), kick_track, 0, 1) != nullptr);
    songcore::drum_step_set(*tt::make_step(a.p(), kick_track, 0, 1), rig.device[0].instrument, 1 << tt::PAD_VOICE[0]);
    const std::string hand = a.music();
    turn(0, tt::OrbitColumn::PULSES, Button::DPAD_RIGHT);
    CHECK(a.s.confirm.is_open() && a.music() == hand);
    a.tap(Button::B);
    CHECK(!a.s.confirm.is_open() && a.music() == hand);
    turn(0, tt::OrbitColumn::PULSES, Button::DPAD_RIGHT);
    a.tap(Button::A);
    CHECK(!a.s.confirm.is_open() && hits(0).substr(0, 4) == "x..x");

    // Another sound's step is left as it is (PHRASE can write one): the ring's hit is not there.
    turn(0, tt::OrbitColumn::VOICE, Button::DPAD_LEFT, 0);
    const int hat_track = tt::drum_track(rig.device[0], tt::PAD_VOICE[4]);
    songcore::PhraseStep* other = tt::make_step(a.p(), hat_track, 0, 3);
    other->note       = songcore::Note{0, 4};
    other->instrument = 40;
    a.s.statusMessage.clear();
    turn(1, tt::OrbitColumn::PULSES, Button::DPAD_UP, 3);   // every step
    CHECK(hits(4) == "xxx.xxxxxxxxxxxx" && rig.device[0].trackCount == 1);
    CHECK(a.s.statusMessage == "SOME STEPS ARE TAKEN");
    other = tt::make_step(a.p(), hat_track, 0, 3);
    CHECK(other->instrument == 40);
    other->note       = songcore::Note::EMPTY();
    other->instrument = 0;

    // A+B takes a lane's hits off; the drum of another lane is skipped.
    a.seq_view().key  = 1;
    a.seq_view().knob = 0;
    a.tap(Button::DPAD_LEFT);
    a.tap(Button::DPAD_RIGHT);
    turn(1, tt::OrbitColumn::PULSES, Button::DPAD_DOWN, 4);
    CHECK(hits(4) == std::string(tt::BLOCK, '.') && rig.device[0].trackCount == 1);
    turn(2, tt::OrbitColumn::VOICE, Button::DPAD_LEFT);
    CHECK(seq.voice[2] == 1);
    turn(2, tt::OrbitColumn::VOICE, Button::DPAD_LEFT);
    CHECK(seq.voice[2] == tt::PADS - 1);   // 0 is the first lane's
    CHECK(a.p().tabletop.seqs.size() == 1 && a.p().tabletop.seqs[0].voices == std::vector<int>({0, 4, tt::PADS - 1}));

    // A longer pattern: the ring goes round again.
    a.seq_view().row = tt::SeqRow::PATTERN;
    a.view().slot    = tt::SLOT_LENGTH;
    a.chord(Button::A, Button::DPAD_UP);
    a.chord(Button::A, Button::DPAD_UP);
    CHECK(tt::pattern_length(a.p(), rig.device[0], 0) == 32);
    turn(1, tt::OrbitColumn::PULSES, Button::DPAD_UP);
    CHECK(hits(4, 32) == "..x...x...x...x...x...x...x...x.");   // ROTATE as it was

    // The MIDI cables: ORBIT's goes to a drum machine only, and CRATE is one.
    while (a.s.tabletop.screen != tt::Screen::TABLE) a.tap(Button::B);
    CHECK(a.place(tt::DeviceKind::CRATE));
    while (a.s.tabletop.screen != tt::Screen::TABLE) a.tap(Button::B);
    a.chord(Button::R_SHIFT, Button::DPAD_RIGHT);
    a.tap(Button::DPAD_RIGHT);
    CHECK(a.s.tabletop.cablePage == 1 && help_topic(a.s) == HelpTopic::SCREEN_TT_MIDI);
    a.a();
    CHECK(a.s.tabletop.midiHeld == 0);
    int       targets[tt::MAX_DEVICES];
    const int m = tt::midi_targets(rig, targets);
    for (int i = 0; i < 2 * m; ++i) {
        a.tap(Button::DPAD_DOWN);
        CHECK(tt::is_drum(rig.device[targets[a.s.tabletop.target]].kind));
    }
    if (rig.device[targets[a.s.tabletop.target]].kind != tt::DeviceKind::CRATE) a.tap(Button::DPAD_DOWN);
    a.a();
    CHECK(rig.device[seq.part[0]].kind == tt::DeviceKind::CRATE);

    // CRATE's one track takes several pads on a step.
    a.open_seq(tt::SeqKind::ORBIT);
    seq.voice[0] = 0;
    seq.voice[1] = 4;
    seq.voice[2] = 2;   // CLAP
    turn(0, tt::OrbitColumn::PULSES, Button::DPAD_UP);
    CHECK(hits(0) == "x...x...x...x...");
    turn(2, tt::OrbitColumn::PULSES, Button::DPAD_UP, 4);
    CHECK(hits(2) == "xxxxxxxxxxxxxxxx" && hits(0) == "x...x...x...x...");
    CHECK(rig.device[seq.part[0]].trackCount == 1);
    CHECK(a.p().instruments[static_cast<size_t>(rig.device[seq.part[0]].pads[2])].instrumentType ==
          InstrumentType::SAMPLER);

    // A table with every place taken takes no more.
    App full;
    full.open_table();
    CHECK(full.place_seq(tt::SeqKind::MINIKEY) && full.place_seq(tt::SeqKind::QUADKEY) &&
          full.place_seq(tt::SeqKind::ORBIT));
    for (const tt::DeviceKind kind : {tt::DeviceKind::DRUM, tt::DeviceKind::DRUM, tt::DeviceKind::DRUM,
                                      tt::DeviceKind::DRUM, tt::DeviceKind::DRUM, tt::DeviceKind::DRUM}) {
        while (full.s.tabletop.screen != tt::Screen::TABLE) full.tap(Button::B);
        full.place(kind);
        CHECK(tt::table_count(full.s.tabletop.rig) <= tt::TABLE_PLACES);
    }
    std::printf("ok: ORBIT: rings on BOOM and CRATE, read back from the song, hand-made hits asked about\n");
}

// KNOB ROW: sixteen knobs on the notes of a synth.
void test_knob_row() {
    App a;
    a.open_table();
    CHECK(a.place_seq(tt::SeqKind::KNOB_ROW));
    tt::Rig& rig = a.s.tabletop.rig;
    const tt::Seq& seq = rig.seq[static_cast<int>(tt::SeqKind::KNOB_ROW)];
    CHECK(seq.part[0] == 1 && rig.device[1].kind == tt::DeviceKind::ACID);   // a synth, no drum machine
    a.open_seq(tt::SeqKind::KNOB_ROW);
    CHECK(a.seq_view().row == tt::SeqRow::STEPS && help_topic(a.s) == HelpTopic::TT_KNOBROW_STEP);

    const int def = tt::kind_def(tt::DeviceKind::ACID).note;
    const auto midi = [&](int i) {
        const PhraseStep* s = tt::find_step(a.p(), rig.device[seq.part[0]].tracks[0], a.view().pattern, i);
        return s && songcore::step_has_note(*s) ? songcore::note_to_midi(s->note) : -1;
    };
    const Project before = a.p();
    const std::string empty = a.music();
    a.chord(Button::A, Button::DPAD_UP);   // off: the knob alone turns
    CHECK(a.music() == empty);
    a.a();
    CHECK(midi(0) == def + 12);
    a.tap(Button::DPAD_DOWN);
    a.a();
    CHECK(a.view().step == 8 && midi(8) == def);   // each knob has its own note
    a.tap(Button::DPAD_RIGHT);
    a.chord(Button::A, Button::DPAD_RIGHT);
    a.a();
    CHECK(midi(9) == def + 1);
    a.chord(Button::A, Button::DPAD_RIGHT);
    CHECK(midi(9) == def + 2);
    a.a();
    CHECK(midi(9) == -1);
    a.a();
    CHECK(midi(9) == def + 2);
    a.chord(Button::A, Button::B);
    CHECK(midi(9) == def);
    CHECK(only_shown_changed(before, a.p(), rig, {rig.device[1]}, /*sequencers=*/true));
    a.tap(Button::START);
    CHECK(a.run(400) > 0.01f);
    a.tap(Button::START);

    // The table comes back with it, cabled as it was.
    App b(&a.p());
    b.open_table();
    CHECK(b.s.tabletop.rig.seq[static_cast<int>(tt::SeqKind::KNOB_ROW)].placed &&
          b.s.tabletop.rig.seq[static_cast<int>(tt::SeqKind::KNOB_ROW)].part[0] == 1);
    std::printf("ok: KNOB ROW turns and switches the synth's notes\n");
}

void shot(App&, const std::string&);

// A rest is silent on ACID, MONO and KNOB ROW (ticket #87): the OFF that starts it is written with the note.
void test_rests() {
    const auto note = [](App& a, int track, int i) {
        const PhraseStep* s = tt::find_step(a.p(), track, a.view().pattern, i);
        return !s || s->note == songcore::Note::EMPTY() ? std::string("--")
               : songcore::note_is_off(s->note)         ? std::string("OFF")
                                                        : std::string("note");
    };
    for (const tt::DeviceKind kind : {tt::DeviceKind::ACID, tt::DeviceKind::MONO, tt::DeviceKind::POLY}) {
        App a;
        a.open_table();
        a.place(kind);
        int at = 0;
        while (a.s.tabletop.rig.device[at].kind != kind) ++at;
        a.s.tabletop.cell = at;
        a.a();
        CHECK(a.s.tabletop.panel() && a.s.tabletop.device == at);
        const auto press = [&](int i) {
            a.view().row  = tt::Row::STEPS;
            a.view().step = i;
            a.a();
        };
        const bool rests = kind != tt::DeviceKind::POLY;   // POLY: no manual says, so it holds as before
        press(2);
        const int track = a.s.tabletop.rig.device[at].tracks[0];
        CHECK(note(a, track, 3) == (rests ? "OFF" : "--"));
        if (!rests) continue;
        press(2);   // taken away: its OFF goes too
        CHECK(note(a, track, 2) == "--" && note(a, track, 3) == "--");
        press(2);
        press(3);   // the next step: over the OFF, and no OFF between the two, so a slide can join them
        CHECK(note(a, track, 2) == "note" && note(a, track, 3) == "note" && note(a, track, 4) == "OFF");
        press(3);   // a rest again: the first note ends there
        CHECK(note(a, track, 3) == "OFF" && note(a, track, 4) == "--");
        a.chord(Button::A, Button::B);   // the OFF taken out: a tie
        CHECK(note(a, track, 3) == "--");
        press(5);
        press(5);   // taken away behind a tie: the tied note ends there
        CHECK(note(a, track, 5) == "OFF" && note(a, track, 6) == "--");
        press(15);   // the pattern loops
        CHECK(note(a, track, 0) == "OFF");
        if (kind == tt::DeviceKind::ACID) {
            shot(a, "84-acid-rest");
            a.s.helpFull = true;
            shot(a, "85-acid-step-help");
            a.s.helpFull = false;
        }
    }
    // KNOB ROW on a synth with no rest of its own: an off step still ends the note before it.
    App a;
    a.open_table();
    CHECK(a.place_seq(tt::SeqKind::KNOB_ROW));
    tt::Rig& rig = a.s.tabletop.rig;
    a.place(tt::DeviceKind::POLY);
    int poly = 0;
    while (rig.device[poly].kind != tt::DeviceKind::POLY) ++poly;
    tt::cable_part(rig, static_cast<tt::SeqKind>(static_cast<int>(tt::SeqKind::KNOB_ROW)), 0, poly);
    a.open_seq(tt::SeqKind::KNOB_ROW);
    a.a();
    const int track = rig.device[poly].tracks[0];
    CHECK(note(a, track, 0) == "note" && note(a, track, 1) == "OFF");
    a.tap(Button::DPAD_RIGHT);
    a.a();
    CHECK(note(a, track, 1) == "note" && note(a, track, 2) == "OFF");
    a.a();
    CHECK(note(a, track, 1) == "OFF" && note(a, track, 2) == "--");
    shot(a, "86-knobrow-rest");
    a.s.helpFull = true;
    shot(a, "87-knobrow-step-help");
    a.s.helpFull = false;
    std::printf("ok: a rest is silent on ACID, MONO and KNOB ROW\n");
}

// The sequencers' writes seen in random runs, so that the check of them is not empty.
struct Written {
    int lat = 0, cha = 0, kil = 0, off = 0, arps = 0;
};

// Random presses on the sequencers' screens only: the cursor is put anywhere, then a button.
void mash_seq(App& a, unsigned seed, int presses, std::vector<tt::Device>& seen, Written& written) {
    std::mt19937 rng(seed);
    const auto   any = [&](int n) { return static_cast<int>(rng() % static_cast<unsigned>(n)); };
    const Button way[] = {Button::DPAD_UP, Button::DPAD_DOWN, Button::DPAD_LEFT, Button::DPAD_RIGHT};
    for (int i = 0; i < presses; ++i) {
        a.now += rng() % 400;
        if (a.s.confirm.is_open()) {   // WRITE asking before it writes over
            a.s.statusMessage.clear();
            a.tap(any(3) ? Button::A : Button::B);
            written.arps += a.s.statusMessage.rfind("WRITTEN", 0) == 0;
            continue;
        }
        if (a.s.tabletop.screen != tt::Screen::SEQ || any(200) == 0)
            a.open_seq(static_cast<tt::SeqKind>(any(tt::SEQ_KINDS)));
        const bool orbit = a.s.tabletop.seq == static_cast<int>(tt::SeqKind::ORBIT);
        const bool mini = a.s.tabletop.seq == static_cast<int>(tt::SeqKind::MINIKEY);
        if (any(3) == 0) {
            tt::SeqView& sv = a.seq_view();
            sv.row          = static_cast<tt::SeqRow>(any(5));
            while (!tt::seq_has_row(static_cast<tt::SeqKind>(a.s.tabletop.seq), sv.row))
                sv.row = static_cast<tt::SeqRow>(any(5));
            sv.knob = any(orbit ? tt::ORBIT_COLUMNS
                          : mini ? (a.s.tabletop.arp ? tt::MINI_KNOBS : tt::MINI_SEQ_KNOBS) : tt::STEP_KNOBS);
            sv.key  = any(orbit ? tt::ORBIT_LANES : a.s.tabletop.arp ? tt::PIANO_KEYS + 1 : tt::PIANO_KEYS);
            a.view().slot = any(tt::SLOTS);
            if (any(2)) a.view().step = any(tt::BLOCK);
        }
        a.s.statusMessage.clear();
        switch (any(12)) {
            case 0: case 1: case 2: case 3: case 4: a.tap(Button::A); break;
            case 5: case 6: case 7: {
                // Now and then many presses one way: a gate goes from HOLD down to parts of a step.
                const Button to = way[any(4)];
                for (int n = any(5) ? 1 : 10; n > 0; --n) a.chord(Button::A, to);
                break;
            }
            case 8: a.chord(Button::A, any(3) ? Button::START : Button::B); break;
            case 9: a.chord(Button::B, way[any(4)]); break;
            case 10: a.chord(Button::R_SHIFT, any(2) ? Button::DPAD_LEFT : Button::DPAD_RIGHT); break;
            default: a.tap(way[any(4)]); break;
        }
        written.arps += a.s.statusMessage.rfind("WRITTEN", 0) == 0;
        CHECK(a.s.tabletop.open);
        remember(a.s.tabletop.rig, seen);
        if (i % 20 == 19 || i + 1 == presses)
            for (const songcore::Phrase& ph : a.p().phrases)
                for (const PhraseStep& s : ph.steps) {
                    written.off += songcore::note_is_off(s.note);
                    for (const songcore::FxSlot& f : s.fx) {
                        written.lat += f.type == songcore::FX_LAT;
                        written.cha += f.type == songcore::FX_CHA && (f.value & 0x0F) == 0x0F;
                        written.kil += f.type == songcore::FX_KILL;
                    }
                }
    }
}

// Every pattern cell of the first `tracks` tracks filled: notes of other sounds, drum hits and commands.
Project busy_song(int tracks, unsigned seed) {
    App a;
    a.r.host.set_instrument_type(0, InstrumentType::BOOM, false);
    a.r.host.set_instrument_type(1, InstrumentType::ACID, false);
    Project p = a.p();
    std::mt19937 rng(seed);
    const int commands[] = {songcore::FX_HIT, songcore::FX_VOLUME, songcore::FX_CHA, songcore::FX_KILL,
                            songcore::FX_HOP, songcore::FX_GRV, songcore::FX_REPEAT};
    int next = 0;
    for (int t = 0; t < tracks; ++t) {
        p.tracks[static_cast<size_t>(t)].chainRefs.assign(10, -1);
        for (int row = 0; row < 10; ++row) {   // two rows below the patterns, to stay as they are
            if (rng() % 3 == 0) continue;
            p.tracks[static_cast<size_t>(t)].chainRefs[static_cast<size_t>(row)] = next;
            p.chains[static_cast<size_t>(next)].phraseRefs[0] = next;
            p.chains[static_cast<size_t>(next)].transposeValues[0] = static_cast<int>(rng() % 3);
            for (PhraseStep& s : p.phrases[static_cast<size_t>(next)].steps) {
                if (rng() % 3 == 0) {
                    s.note       = Note{static_cast<int>(rng() % 12), 4};
                    s.instrument = t < 3 && rng() % 4 ? 0 : 1;
                    s.volume     = static_cast<int>(rng() % 128);
                }
                for (FxSlot& f : s.fx)
                    if (rng() % 4 == 0)
                        f = FxSlot{commands[rng() % 7], static_cast<int>(rng() % 256), rng() % 8 == 0};
            }
            ++next;
        }
    }
    return p;
}

void test_only_shown(const std::vector<std::string>& songs) {
    std::vector<std::pair<std::string, Project>> all;
    {
        App a;
        all.emplace_back("a new song", a.p());
    }
    all.emplace_back("every track busy", busy_song(8, 1));
    all.emplace_back("four tracks busy", busy_song(4, 2));
    all.emplace_back("one track busy", busy_song(1, 3));
    for (const std::string& path : songs) {
        App a;
        all.emplace_back(path, a.r.open(path));
    }
    for (const auto& song : all) {
        int changed = 0;
        size_t most = 0;
        // Seeds 7 to 12 start with both sequencers on the table, 10 to 12 with a chord to arpeggiate, and
        // every third with LIVE 4 for a mixer.
        for (unsigned seed = 1; seed <= 12; ++seed) {
            App a(&song.second);
            const std::string start = a.blob();
            a.open_table();
            CHECK(a.blob() == start);   // opening writes nothing
            const Project before = a.p();
            const std::string music = a.music();
            std::vector<tt::Device> seen;
            if (seed > 6) {
                a.place_seq(tt::SeqKind::MINIKEY);
                a.place_seq(tt::SeqKind::QUADKEY);
                a.place_seq(tt::SeqKind::ORBIT);
                a.place_seq(tt::SeqKind::KNOB_ROW);
            }
            if (seed > 9) {
                a.s.tabletop.arp         = true;
                a.s.tabletop.chord.notes = {48, 52, 55, -1, -1, -1, -1, -1};
            }
            bool live = seed % 3 == 0;
            if (live) a.place_mixer(tt::MixerKind::LIVE);
            bool       boxes      = false;
            const bool sequencers = mash(a, seed, 2500, seen, live, boxes) || seed > 6;
            CHECK(only_shown_changed(before, a.p(), a.s.tabletop.rig, seen, sequencers, live, boxes));
            changed += a.music() != music;
            most = std::max(most, seen.size());
        }
        // Random presses with CRATE on the table, most of them on its panel.
        for (unsigned seed = 1; seed <= 4; ++seed) {
            App a(&song.second);
            a.open_table();
            const Project before = a.p();
            std::vector<tt::Device> seen;
            remember(a.s.tabletop.rig, seen);
            // A busy song has no free tracks: make room on the table, then place it where it fits.
            if (!a.place(tt::DeviceKind::CRATE)) continue;
            remember(a.s.tabletop.rig, seen);
            const int at = a.s.tabletop.rig.count - 1;
            std::mt19937 rng(seed);
            const Button way[] = {Button::DPAD_UP, Button::DPAD_DOWN, Button::DPAD_LEFT, Button::DPAD_RIGHT};
            for (int i = 0; i < 1500; ++i) {
                if (!a.s.tabletop.panel() || a.s.tabletop.device != at) {
                    while (a.s.tabletop.screen != tt::Screen::TABLE) a.tap(Button::B);
                    a.s.tabletop.cell = at;
                    a.a();
                }
                if (rng() % 3 == 0) {
                    a.view().row  = rng() % 3 == 0 ? tt::Row::KNOBS : rng() % 2 ? tt::Row::STEPS : tt::Row::ACCENT;
                    a.view().pad  = static_cast<int>(rng() % tt::CRATE_PADS);
                    a.view().knob = static_cast<int>(rng() % tt::CRATE_KNOBS);
                }
                switch (rng() % 8) {
                    case 0: a.tap(way[rng() % 4]); break;
                    case 1: case 2: case 3: a.tap(Button::A); break;
                    case 4: case 5: a.chord(Button::A, way[rng() % 4]); break;
                    case 6: a.chord(Button::A, rng() % 2 ? Button::B : Button::START); break;
                    default: a.chord(Button::B, way[rng() % 4]); break;
                }
                remember(a.s.tabletop.rig, seen);
            }
            CHECK(only_shown_changed(before, a.p(), a.s.tabletop.rig, seen));
            if (song.first == "a new song") CHECK(a.music() != songcore::serialize_project(before));
        }

        // Random turns and cables on LIVE 4 alone.
        int filtered = 0;
        for (unsigned seed = 1; seed <= 4; ++seed) {
            App a(&song.second);
            a.open_table();
            const Project before = a.p();
            std::vector<tt::Device> seen;
            remember(a.s.tabletop.rig, seen);
            a.place_mixer(tt::MixerKind::LIVE);
            std::mt19937 rng(seed);
            const Button way[] = {Button::DPAD_UP, Button::DPAD_DOWN, Button::DPAD_LEFT, Button::DPAD_RIGHT};
            a.open_live(0, tt::LiveRow::FILTER);
            for (int i = 0; i < 1500; ++i) {
                switch (rng() % 8) {
                    case 0: a.tap(way[rng() % 4]); break;
                    case 1: a.tap(Button::A); break;
                    case 2: case 3: case 4: a.chord(Button::A, way[rng() % 4]); break;
                    case 5: a.chord(Button::A, Button::B); break;
                    case 6: a.latch(rng() % 2 ? Button::A : Button::B); break;
                    default:
                        if (rng() % 6 == 0) {   // recable a track, and back to the mixer
                            a.tap(Button::B);
                            while (a.s.tabletop.screen != tt::Screen::TABLE) a.tap(Button::B);
                            a.chord(Button::R_SHIFT, Button::DPAD_RIGHT);
                            for (unsigned n = rng() % 8; n > 0; --n) a.tap(Button::DPAD_DOWN);
                            a.a();
                            for (unsigned n = rng() % 4; n > 0; --n) a.tap(Button::DPAD_DOWN);
                            a.a();
                            a.chord(Button::R_SHIFT, Button::DPAD_DOWN);
                        }
                        break;
                }
                if (!a.s.tabletop.desk()) a.open_live(static_cast<int>(rng() % 5), tt::LiveRow::FILTER);
                filtered += !a.s.tabletop.rig.kept.empty();
            }
            CHECK(only_shown_changed(before, a.p(), a.s.tabletop.rig, seen, false, true));
            // Every filter comes back with DESK 8.
            a.place_mixer(tt::MixerKind::DESK);
            CHECK(a.p().tabletop.kept.empty() && a.p().tabletop.filters.empty());
            for (size_t i = 0; i < before.instruments.size(); ++i)
                CHECK(a.p().instruments[i].filterType == before.instruments[i].filterType &&
                      a.p().instruments[i].filterCut == before.instruments[i].filterCut);
        }
        if (song.first == "a new song" || song.first == "every track busy")
            std::printf("    LIVE 4 held a filter after %d presses\n", filtered);

        std::printf("ok: %s: only what the panel shows changed (%d of 12 runs wrote, up to %zu devices)\n",
                    song.first.c_str(), changed, most);

        Written written;
        for (unsigned seed = 1; seed <= 6; ++seed) {
            App a(&song.second);
            a.open_table();
            const Project before = a.p();
            std::vector<tt::Device> seen;
            remember(a.s.tabletop.rig, seen);
            a.place_seq(tt::SeqKind::MINIKEY);
            a.place_seq(tt::SeqKind::QUADKEY);
            a.place_seq(tt::SeqKind::ORBIT);   // cabled to the drum machine, where the table has one
            a.place_seq(tt::SeqKind::KNOB_ROW);
            // Every part onto a synth: the ones a new sequencer left out, too. A busy song can have none.
            int       targets[tt::MAX_DEVICES];
            int       synths = tt::midi_targets(a.s.tabletop.rig, targets);
            synths           = static_cast<int>(std::remove_if(targets, targets + synths, [&](int d) {
                         return tt::is_drum(a.s.tabletop.rig.device[d].kind);
                     }) - targets);
            if (synths == 0) break;
            for (int k = 0, n = 0; k < tt::SEQ_KINDS; ++k)
                for (int part = 0; k != static_cast<int>(tt::SeqKind::ORBIT) && part < tt::SEQS[k].parts; ++part)
                    tt::cable_part(a.s.tabletop.rig, static_cast<tt::SeqKind>(k), part, targets[n++ % synths]);
            mash_seq(a, seed, 4000, seen, written);
            CHECK(only_shown_changed(before, a.p(), a.s.tabletop.rig, seen, /*sequencers=*/true));
        }
        // A new song has room for everything, so the runs must have used every writer.
        if (song.first == "a new song")
            CHECK(written.lat > 0 && written.cha > 0 && written.kil > 0 && written.off > 0 && written.arps > 0);
        std::printf("ok: %s: the sequencers change only what they show (seen: %d LAT, %d CHA, %d KIL, %d OFF, "
                    "%d arpeggios)\n",
                    song.first.c_str(), written.lat, written.cha, written.kil, written.off, written.arps);
    }
}

// ─── What a press does ───────────────────────────────────────────────────────────────────────────


int mask_at(App& a, int i) {
    int mask = 0;
    for (int t = 0; t < a.drum().trackCount; ++t)
        if (const PhraseStep* s = tt::find_step(a.p(), a.drum().tracks[t], a.view().pattern, i))
            mask |= songcore::drum_step_mask(*s, a.drum().instrument);
    return mask;
}

void test_new_song() {
    App a;
    const std::string empty = a.blob();
    a.open();
    a.close();
    CHECK(a.blob() == empty);

    a.open();
    CHECK(a.s.tabletop.rig.count == 3 && a.drum().kind == tt::DeviceKind::DRUM);
    CHECK(a.drum().instrument < 0 && a.drum().trackCount == 1);   // a track, no instrument yet
    a.close();
}

// The factory sounds in the user's folders, as the app installs them.
void install_sounds() {
    for (const char* folder : {"Samples", "Soundfonts"})
        std::filesystem::copy(g_sounds + "/" + folder, g_dir + "/" + folder,
                              std::filesystem::copy_options::recursive |
                                  std::filesystem::copy_options::skip_existing);
}

// PROJECT > NEW, and YES where it asks.
void new_project(App& a) {
    while (a.s.tabletop.open) a.tap(Button::B);
    a.s.currentScreen = ScreenType::PROJECT;
    a.s.projectCursor = {static_cast<int>(ProjectRow::PROJECT), 3};
    a.a();
    if (a.s.confirm.is_open()) a.a();
    CHECK(a.s.statusMessage == "NEW PROJECT");
}

// The panel of the table's device of `kind`, placed where the table has none.
void open_kind(App& a, tt::DeviceKind kind) {
    a.open_table();
    int at = -1;
    for (int i = 0; i < a.s.tabletop.rig.count; ++i)
        if (a.s.tabletop.rig.device[i].kind == kind) at = i;
    if (at < 0) {
        CHECK(a.place(kind));
        at = a.s.tabletop.rig.count - 1;
    }
    while (a.s.tabletop.screen != tt::Screen::TABLE) a.tap(Button::B);
    a.s.tabletop.cell = a.s.tabletop.device = at;
    a.a();
    CHECK(a.s.tabletop.panel() && a.s.tabletop.device == at);
}

// A new song is heard from every sound device: steps then START, and START on the empty song, then steps.
void test_new_song_sounds() {
    install_sounds();
    for (int k = 0; k < tt::KIND_COUNT; ++k) {
        const auto kind = static_cast<tt::DeviceKind>(k);
        if (kind == tt::DeviceKind::MIDI) continue;   // it sounds in other gear
        for (const bool started : {false, true}) {
            App a;
            a.r.host.set_app_root(g_dir);
            // The song before: the device with steps, muted, and another device.
            open_kind(a, kind);
            for (int i = 0; i < 16; i += 4) a.hit(0, i);
            a.latch(Button::B);
            new_project(a);

            open_kind(a, kind);
            if (started) {
                a.tap(Button::START);
                a.run(200);
                CHECK(a.r.host.playing_song());
            }
            for (int i = 0; i < 16; i += 4) a.hit(0, i);
            if (!started) a.tap(Button::START);
            a.run(1200);   // past the sound of the button presses
            const float peak = a.run(800);
            if (peak < 0.02f)
                std::fprintf(stderr, "silent: %s, START %s the steps (peak %f)\n", tt::kind_def(kind).name,
                             started ? "before" : "after", peak);
            CHECK(a.r.host.playing_song() && peak >= 0.02f);
        }
    }
    // The first opening's ready table, after PROJECT > NEW.
    App a;
    a.r.host.set_app_root(g_dir);
    std::filesystem::remove(g_dir + "/starter.seen");
    new_project(a);
    a.d->offerStarter = true;
    a.open_table();
    CHECK(a.s.tabletop.rig.count == 3 && a.drum().instrument >= 0);
    while (a.s.tabletop.open) a.tap(Button::B);
    a.open_table();
    a.tap(Button::START);
    a.run(200);
    CHECK(a.run(800) >= 0.02f);
    // The tests after this one start with no sounds in the user's folders.
    std::filesystem::remove_all(g_dir + "/Samples");
    std::filesystem::remove_all(g_dir + "/Soundfonts");
    std::filesystem::remove(g_dir + "/starter.seen");
    std::printf("ok: a new song is heard from every sound device and the ready table\n");
}

void test_groups() {
    const Project old = older_song();
    App a(&old);
    a.open();
    a.hit(PAD_BD, 0);
    a.hit(PAD_SD, 0);
    a.hit(PAD_CH, 0);
    CHECK(a.drum().instrument >= 0 && a.drum().trackCount == 3);
    CHECK(a.drum().tracks[0] == 0 && a.drum().tracks[1] == 1 && a.drum().tracks[2] == 2);
    CHECK(mask_at(a, 0) == ((1 << drums::BD) | (1 << drums::SD) | (1 << drums::CH)));
    for (int t = 0; t < 3; ++t) {
        const PhraseStep* s = tt::find_step(a.p(), t, 0, 0);
        CHECK(s && s->note.pitch == (t == 0 ? drums::BD : t == 1 ? drums::SD : drums::CH));
        CHECK(s->volume == songcore::BOOM_PLAIN_VOLUME);
    }
    const songcore::Instrument& ins = a.p().instruments[static_cast<size_t>(a.drum().instrument)];
    CHECK(ins.instrumentType == InstrumentType::BOOM && ins.name == "BOOM" && !ins.transposeEnabled);
    // The same song opened again reads the same devices.
    a.close();
    const tt::Device first = a.drum();
    a.open();
    CHECK(a.drum().instrument == first.instrument && a.drum().trackCount == 3 && a.drum().tracks[2] == 2);

    // A new machine has one track, with the three on one step.
    App b;
    b.open();
    b.hit(PAD_BD, 0);
    b.hit(PAD_SD, 0);
    b.hit(PAD_CH, 0);
    CHECK(b.drum().trackCount == 1 &&
          mask_at(b, 0) == ((1 << drums::BD) | (1 << drums::SD) | (1 << drums::CH)));
    std::printf("ok: an older machine keeps a track a group; a new one has one track\n");
}

void test_refusals() {
    App a;
    a.open();
    a.hit(PAD_BD, 0);
    const int id = a.drum().instrument;
    PhraseStep* s = tt::make_step(a.p(), 0, 0, 1);
    s->fx[1] = FxSlot{songcore::FX_CHA, 0x40, false};
    a.hit(PAD_BD, 1);
    CHECK(s->note.pitch == drums::BD && s->instrument == id && s->fx[1].type == songcore::FX_CHA);
    a.hit(PAD_BD, 1);
    CHECK(!songcore::step_has_note(*s) && s->fx[1].type == songcore::FX_CHA && s->fx[1].value == 0x40);

    // Another sound's note (PHRASE can write one) stays, and the machine says why.
    s = tt::make_step(a.p(), 0, 0, 2);
    s->note = Note{0, 4};
    s->instrument = 5;
    a.hit(PAD_BD, 2);
    CHECK(s->note.pitch == 0 && s->instrument == 5 && a.drum().trackCount == 1);
    CHECK(a.s.statusMessage == "STEP HAS ANOTHER SOUND");

    // No free command column: the step takes every drum all the same.
    s = tt::make_step(a.p(), 0, 0, 3);
    for (FxSlot& f : s->fx) f = FxSlot{songcore::FX_VOLUME, 0x40, false};
    a.hit(PAD_CH, 3);
    a.hit(10, 3);   // the cow bell (pad 10)
    CHECK(s->note.pitch == drums::CH && s->hits == 1 << drums::CB && a.drum().trackCount == 1);
    std::string before;

    // No free track: every track plays the synth, so there is no drum machine and none can be added.
    Project full = busy_song(8, 7);
    for (songcore::Phrase& ph : full.phrases)
        for (PhraseStep& step : ph.steps)
            if (songcore::step_has_note(step)) step.instrument = 1;
    App b(&full);
    b.open_table();
    before = b.blob();
    // The pool's BOOM stands there with no track; ACID has the one it plays.
    CHECK(b.s.tabletop.rig.count == 2 && b.drum().trackCount == 0);
    CHECK(b.s.tabletop.rig.device[1].kind == tt::DeviceKind::ACID && b.s.tabletop.rig.device[1].trackCount == 1);
    b.a();
    CHECK(b.s.tabletop.panel());
    for (int i = 0; i < 16; ++i) b.hit(PAD_CH, i);
    CHECK(b.blob() == before && b.s.statusMessage == "NO FREE TRACK");
    b.tap(Button::B);
    CHECK(!b.place(tt::DeviceKind::DRUM) && b.s.statusMessage == "NO FREE TRACK");
    CHECK(!b.place(tt::DeviceKind::MONO) && b.s.statusMessage == "NO FREE TRACK");
    CHECK(b.blob() == before);
    std::printf("ok: a refused step writes nothing\n");
}

// START plays the pattern in LIVE mode, R+B mutes one of the three, STOP gives SONG its mode back.
void test_playing() {
    const Project old = older_song();   // a track a drum group
    App a(&old);
    a.open();
    for (int i = 0; i < 16; i += 4) a.hit(PAD_BD, i);
    a.run(400);   // the auditions end
    a.tap(Button::START);
    CHECK(a.r.host.is_playing() && a.r.host.live_mode());
    CHECK(a.run(200) > 0.01f);
    CHECK(a.r.host.playheads(0).songRow == 0);
    // A track with no chain at START plays once it has one.
    a.view().pad = PAD_CH;
    a.latch(Button::A);   // the hats alone
    a.run(100);
    for (int i = 0; i < 16; i += 2) a.hit(PAD_CH, i);
    a.run(400);
    CHECK(a.run(400) > 0.001f);
    CHECK(a.r.host.playheads(2).songRow == 0);
    a.latch(Button::B);   // the hats muted too
    a.run(400);
    CHECK(a.run(200) < 0.0001f);
    a.chord(Button::L_SHIFT, Button::R_SHIFT);
    CHECK(a.run(400) > 0.01f);
    a.tap(Button::START);
    CHECK(!a.r.host.is_playing() && !a.r.host.live_mode());
    a.close();

    // Closed while playing, the pattern goes on.
    a.open();
    a.tap(Button::START);
    a.close();
    CHECK(a.r.host.is_playing() && a.r.host.live_mode());

    // The same notes, rendered from the song.
    a.r.host.stop();
    const Project song = a.p();
    Rig r;
    r.host.set_app_root(g_sounds);
    r.load(song);
    r.host.load_media("");
    CHECK(audible(r.render(song)));
    std::printf("ok: START, mute and STOP\n");
}

// ─── Patterns and length ─────────────────────────────────────────────────────────────────────────

void on_length(App& a) {
    a.view().row  = tt::Row::PATTERN;
    a.view().slot = tt::SLOT_LENGTH;
}
void shorter(App& a) { a.chord(Button::A, Button::DPAD_LEFT); }
void longer(App& a) { a.chord(Button::A, Button::DPAD_RIGHT); }
void longer8(App& a) { a.chord(Button::A, Button::DPAD_UP); }
void shorter8(App& a) { a.chord(Button::A, Button::DPAD_DOWN); }

int length_of(App& a, int track, int pattern) { return tt::cell_length(a.p(), track, pattern); }

void test_length() {
    const Project old = older_song();   // a track a drum group
    App a(&old);
    a.open();
    a.hit(PAD_BD, 0);
    a.hit(PAD_BD, 4);
    CHECK(length_of(a, 0, 0) == 16);
    on_length(a);
    shorter(a);
    CHECK(length_of(a, 0, 0) == 15);
    CHECK(tt::find_step(a.p(), 0, 0, 15)->fx[0].type == songcore::FX_HOP);
    CHECK(songcore::chain_at(a.p(), 1, 0) < 0);   // a track with no hit gets no chain
    longer8(a);
    CHECK(length_of(a, 0, 0) == 23);
    CHECK(tt::find_step(a.p(), 0, 0, 15)->fx[0].type == songcore::FX_NONE);
    shorter8(a);
    CHECK(length_of(a, 0, 0) == 15);
    shorter8(a);
    shorter8(a);
    CHECK(length_of(a, 0, 0) == 1);
    shorter(a);
    CHECK(length_of(a, 0, 0) == 1);
    for (int i = 0; i < 8; ++i) longer8(a);
    CHECK(length_of(a, 0, 0) == 64);
    longer(a);
    CHECK(length_of(a, 0, 0) == 64);

    // A hit on the last page stays through a shorter length.
    for (int i = 0; i < 4; ++i) a.chord(Button::B, Button::DPAD_RIGHT);
    CHECK(a.view().page == 3 && a.s.tabletop.open);
    a.hit(PAD_BD, 5);
    CHECK(mask_at(a, 53) == 1 << drums::BD);
    on_length(a);
    a.chord(Button::A, Button::B);
    CHECK(length_of(a, 0, 0) == 16 && a.view().page == 0);
    for (int i = 0; i < 6; ++i) longer8(a);
    CHECK(length_of(a, 0, 0) == 64 && mask_at(a, 53) == 1 << drums::BD);

    // Past the end, nothing is written.
    a.chord(Button::A, Button::B);
    for (int i = 0; i < 8; ++i) shorter(a);
    std::string before = a.blob();
    a.hit(PAD_BD, 10);
    CHECK(a.blob() == before && a.s.statusMessage == "STEP IS PAST THE END");

    // The pattern loops at its length: eight steps play, never the ninth.
    a.run(400);
    a.tap(Button::START);
    int top = 0;
    for (int i = 0; i < 600; ++i) {
        a.run(1);
        top = std::max(top, a.r.host.playheads(0).phraseStep);
    }
    CHECK(top == 7);
    a.tap(Button::START);

    // A new chain takes the machine's length.
    a.chord(Button::B, Button::DPAD_UP);
    CHECK(a.view().pattern == 1);
    on_length(a);
    longer8(a);
    longer8(a);
    CHECK(length_of(a, 0, 1) == 32);
    a.hit(PAD_SD, 4);
    CHECK(length_of(a, 1, 1) == 32 && mask_at(a, 4) == 1 << drums::SD);

    // A HOP of the user's own is left alone, and so is a full step.
    PhraseStep* s = tt::make_step(a.p(), 0, 2, 9);
    s->fx[0] = FxSlot{songcore::FX_HOP, 4, false};
    a.chord(Button::B, Button::DPAD_UP);
    on_length(a);
    before = a.blob();
    shorter(a);
    CHECK(a.blob() == before && a.s.statusMessage == "PHRASE HAS ITS OWN HOP");
    s = tt::make_step(a.p(), 0, 3, 15);
    for (FxSlot& f : s->fx) f = FxSlot{songcore::FX_VOLUME, 0x40, false};
    a.chord(Button::B, Button::DPAD_UP);
    on_length(a);
    before = a.blob();
    shorter(a);
    CHECK(a.blob() == before && a.s.statusMessage == "STEP FULL, NO FREE FX COLUMN");
    std::printf("ok: length 1 to 64, HOP 00 ends it, a shorter one keeps the notes\n");
}

// Runs until `track` plays SONG row `row`; returns the last step track 1 played before that.
int run_to_row(App& a, int track, int row) {
    int last = -1;
    for (int i = 0; i < 4000; ++i) {
        if (a.r.host.playheads(track).songRow == row) return last;
        const songcore::PlaybackPosition at = a.r.host.playheads(0);
        if (at.songRow == 0 && at.phraseStep >= 0) last = at.phraseStep;
        a.run(1);
    }
    CHECK(!"the queued pattern never started");
    return -1;
}

// The frames, in steps of `step` samples from the first, where a sound starts in `blocks` of audio.
// `at` runs once, when `when` first holds.
std::vector<int> onsets(App& a, int blocks, double step, const std::function<bool()>& when,
                        const std::function<void()>& at) {
    float out[512];
    std::vector<int> found;
    long long frame = 0, first = -1, quiet = 100000;
    bool done = false;
    for (int i = 0; i < blocks; ++i) {
        if (i % 3 == 0) a.r.host.poll();
        a.r.engine->processLiveBlock(out, 256, 2, static_cast<float>(AudioEngine::SAMPLE_RATE));
        for (int f = 0; f < 256; ++f, ++frame) {
            const float v = std::fabs(out[2 * f]);
            if (v > 0.002f && quiet > 2000) {
                if (first < 0) first = frame;
                found.push_back(static_cast<int>(std::lround(static_cast<double>(frame - first) / step)));
                CHECK(std::fabs(static_cast<double>(frame - first) - found.back() * step) < 0.1 * step);
            }
            quiet = v > 0.002f ? 0 : quiet + 1;
        }
        if (!done && when()) {
            done = true;
            at();
        }
    }
    CHECK(done);
    return found;
}

// A new LEN while the song plays, heard: the next steps follow it, on the same grid.
void test_length_live() {
    const Project old = older_song();   // a track a drum group
    App a(&old);
    a.open();
    a.hit(PAD_CH, 0);
    on_length(a);
    for (int i = 0; i < 6; ++i) longer(a);
    CHECK(length_of(a, 2, 0) == 22);
    a.run(400);   // the audition ends
    const double step = AudioEngine::SAMPLE_RATE * 15.0 / a.p().tempo;
    const auto   on_step = [&](int n) { return [&a, n] { return a.r.host.playheads(2).phraseStep == n; }; };

    // 22 to 6 on step 9: the pass would have gone on to step 22. It goes on as a pattern of 6 instead.
    a.tap(Button::START);
    std::vector<int> at = onsets(a, 900, step, on_step(8), [&] { shorter8(a), shorter8(a); });
    CHECK(length_of(a, 2, 0) == 6);
    CHECK(at.size() >= 4 && at[1] == 12 && at[2] == 18 && at[3] == 24);
    a.tap(Button::START);

    // 6 to 22, early in a pass: this pass is the long one already.
    a.run(400);
    a.tap(Button::START);
    at = onsets(a, 1500, step, on_step(1), [&] { longer8(a), longer8(a); });
    CHECK(length_of(a, 2, 0) == 22);
    CHECK(at.size() >= 3 && at[1] == 22 && at[2] == 44);
    a.tap(Button::START);
    std::printf("ok: a new length applies at once while the song plays, in time\n");
}

// L+A copies the shown pattern of every track of the machine, SELECT+B wipes it.
void test_wipe_copy() {
    const Project old = older_song();   // a track a drum group
    App a(&old);
    a.open();
    a.hit(PAD_BD, 0);
    a.hit(PAD_CH, 2);
    on_length(a);
    shorter(a);
    const tt::Device d = a.drum();

    // Off the steps, the chords do nothing.
    std::string before = a.blob();
    a.chord(Button::L_SHIFT, Button::A);
    a.chord(Button::SELECT, Button::B);
    CHECK(a.blob() == before && !a.s.confirm.is_open() && !a.s.helpFull);

    on(a, tt::Row::STEPS, 0);
    a.chord(Button::L_SHIFT, Button::A);
    CHECK(a.view().pattern == 1 && length_of(a, 0, 1) == 15 && length_of(a, 2, 1) == 15);
    CHECK(a.s.statusMessage == "PATTERN 1 COPIED TO 2");
    CHECK(tt::step_phrase(a.p(), 0, 1, 0) != tt::step_phrase(a.p(), 0, 0, 0));
    CHECK(tt::find_step(a.p(), 2, 1, 2)->note == tt::find_step(a.p(), 2, 0, 2)->note);
    // The next empty one, past the ones with notes.
    a.view().pattern = 0;
    a.chord(Button::L_SHIFT, Button::A);
    CHECK(a.view().pattern == 2);
    for (int i = 0; i < 5; ++i) a.chord(Button::L_SHIFT, Button::A);
    CHECK(a.view().pattern == 7);
    before = a.blob();
    a.chord(Button::L_SHIFT, Button::A);
    CHECK(a.blob() == before && a.s.statusMessage == "NO EMPTY PATTERN");

    // Wipe: the notes of every track go, the length stays, the other patterns stay.
    a.view().pattern = 0;
    const std::string full = a.music();
    a.chord(Button::SELECT, Button::B);
    a.a();
    CHECK(tt::pattern_empty(a.p(), d, 0) && !tt::pattern_empty(a.p(), d, 1));
    CHECK(length_of(a, 0, 0) == 15 && a.s.statusMessage == "PATTERN 1 WIPED");
    a.chord(Button::L_SHIFT, Button::A);
    CHECK(a.s.statusMessage == "PATTERN IS EMPTY");
    a.chord(Button::L_SHIFT, Button::B);
    CHECK(a.music() == full);
    // L+B then A is an undo and no copy.
    before = a.blob();
    a.event(Button::L_SHIFT, true);
    a.tap(Button::B);
    const std::string undone = a.blob();
    a.tap(Button::A);
    a.event(Button::L_SHIFT, false);
    CHECK(undone != before && a.blob() == undone);

    // While the song plays, the copy is queued.
    a.view().pattern = 0;
    a.run(400);
    a.tap(Button::START);
    a.run(100);
    a.chord(Button::L_SHIFT, Button::A);
    const songcore::LiveSlot q = a.r.host.live_queue(d.tracks[0]);
    CHECK(a.view().pattern == 7 && q.armed() && q.targetRow == 7 && a.r.host.playheads(0).songRow == 0);
    a.tap(Button::START);
    std::printf("ok: copy to the next empty pattern, wipe, and undo of both\n");
}

// The knob lane of a pattern goes with its copy, L+B takes it back, and a wipe leaves it.
void test_copy_lanes() {
    App a;
    a.open();
    a.chord(Button::R_SHIFT, Button::DPAD_RIGHT);
    CHECK(a.s.tabletop.rig.device[a.s.tabletop.device].kind == tt::DeviceKind::ACID);
    on(a, tt::Row::STEPS, 0);
    a.a();
    const tt::Device d     = a.s.tabletop.rig.device[a.s.tabletop.device];
    const int        track = d.tracks[0];
    const std::string knob = songcore::lock_key(synth::va::acid_engine(), 0, songcore::ParamPart{});
    songcore::make_lane(a.r.host.edit_project(), track, 0).steps[4] = {{knob, 10}};
    // A lane alone fills a pattern: the copy passes it by.
    songcore::make_lane(a.r.host.edit_project(), track, 1).steps[0] = {{knob, 20}};
    CHECK(!tt::pattern_empty(a.p(), d, 1));

    a.chord(Button::L_SHIFT, Button::A);
    CHECK(a.view().pattern == 2);
    const songcore::KnobLane* copy = songcore::find_lane(a.p(), track, 2);
    CHECK(copy && copy->steps == songcore::find_lane(a.p(), track, 0)->steps);
    a.chord(Button::L_SHIFT, Button::B);
    CHECK(!songcore::find_lane(a.p(), track, 2) && tt::pattern_empty(a.p(), d, 2));

    a.view().pattern = 0;
    a.chord(Button::SELECT, Button::B);
    a.a();
    CHECK(tt::find_step(a.p(), track, 0, 0)->note == songcore::Note::EMPTY());
    CHECK(songcore::find_lane(a.p(), track, 0)->steps.size() == 1);
    std::printf("ok: a copy takes the knob lane along, undo takes it back, a wipe leaves it\n");
}

void test_queue() {
    const Project old = older_song();   // a track a drum group
    App a(&old);
    a.open();
    a.hit(PAD_BD, 0);
    a.chord(Button::B, Button::DPAD_UP);
    a.hit(PAD_CH, 2);
    a.chord(Button::B, Button::DPAD_DOWN);
    CHECK(a.view().pattern == 0 && a.s.tabletop.open && !a.r.host.is_playing());

    // Queued: it starts when the pattern ends.
    a.run(400);
    a.tap(Button::START);
    a.run(100);
    a.view().row  = tt::Row::PATTERN;
    a.view().slot = 1;
    a.a();
    CHECK(a.view().pattern == 1 && a.r.host.playheads(0).songRow == 0);
    CHECK(run_to_row(a, 2, 1) == 15);
    a.close();

    // Opened while the song plays, the panel shows the pattern that plays.
    a.open();
    CHECK(a.view().pattern == 1);
    a.tap(Button::START);

    // Stopped, START plays the pattern on the panel.
    a.tap(Button::START);
    a.run(100);
    CHECK(a.r.host.playheads(2).songRow == 1);
    std::printf("ok: a queued pattern waits for the end of this one\n");
}

// ─── ACID and MONO ───────────────────────────────────────────────────────────────────────────────

const PhraseStep* synth_step(App& a, int i) {
    return tt::find_step(a.p(), a.s.tabletop.rig.device[a.s.tabletop.device].tracks[0], a.view().pattern, i);
}

void on(App& a, tt::Row row, int step) {
    a.view().row  = row;
    a.view().step = step;
}

// ─── Knob lanes ──────────────────────────────────────────────────────────────────────────────────

// How bright each step of a render of SONG row 0 sounds: the level of the sample-to-sample change over
// the level.
std::vector<double> brightness(const Project& p, int steps) {
    Rig               r;
    const std::string wav = r.render(p);
    const double      perStep = AudioEngine::SAMPLE_RATE * 60.0 / p.tempo / 4.0;
    std::vector<double> out;
    for (int i = 0; i < steps; ++i) {
        double all = 0, change = 0, last = 0;
        for (size_t n = static_cast<size_t>(i * perStep) + 600; n < static_cast<size_t>((i + 1) * perStep); ++n) {
            int16_t x = 0;
            CHECK(44 + n * 4 + 2 <= wav.size());
            std::memcpy(&x, wav.data() + 44 + n * 4, 2);
            all += static_cast<double>(x) * x;
            change += (x - last) * (x - last);
            last = x;
        }
        CHECK(all > 0);
        out.push_back(std::sqrt(change / all));
    }
    return out;
}

void test_lane_render() {
    const synth::va::Engine& e = synth::va::acid_engine();
    int cutoff = -1;
    for (int i = 0; i < e.paramCount; ++i)
        if (std::strcmp(e.params[i].name, "CUTOFF") == 0) cutoff = i;
    CHECK(cutoff >= 0);
    const std::string key = songcore::lock_key(e, cutoff, songcore::ParamPart{});

    Project p = songcore::make_default_project();
    p.tempo = 120;
    p.instruments[0].instrumentType = InstrumentType::ACID;
    songcore::va_set(p.instruments[0], e, cutoff, 0x20);
    for (PhraseStep& s : p.phrases[0].steps) s.note = Note{0, 3};
    p.tracks[0].chainRefs = {0};
    for (int i = 0; i < 4; ++i) p.chains[0].phraseRefs[static_cast<size_t>(i)] = 0;   // 64 steps
    CHECK(songcore::serialize_project(p).find("knobLanes") == std::string::npos);

    songcore::KnobLane& lane = songcore::make_lane(p, 0, 0);
    lane.steps[0][key] = 0x10;
    lane.steps[6][key] = 0xE0;

    const auto check = [&](int period, const char* what) {
        const std::vector<double> b = brightness(p, 64);
        double dark = 0, bright = 1e9;
        for (int i = 0; i < 64; ++i)
            if (i % period < 6) dark = std::max(dark, b[static_cast<size_t>(i)]);
            else bright = std::min(bright, b[static_cast<size_t>(i)]);
        std::printf("   %s: 64 steps, brightest dark step %.3f, darkest bright step %.3f\n", what, dark, bright);
        CHECK(bright > 1.3 * dark);
    };
    check(64, "locked: the pattern's 64 steps");
    lane.lock   = false;
    lane.length = 12;
    check(12, "12 steps of its own");

    // The file holds it, and a second save writes the same bytes.
    const std::string saved = songcore::serialize_project(p);
    Rig r;
    r.load(p);
    CHECK(songcore::serialize_project(r.host.project()) == saved);
    const songcore::KnobLane* back = songcore::find_lane(r.host.project(), 0, 0);
    CHECK(back && !back->lock && back->length == 12 && back->steps == lane.steps);
    std::printf("ok: a knob lane loops on its own length in the render, and saves\n");
}

// OVERDUB, the length box, the AUTO row and a step being set, all through the buttons.
void test_lane_buttons() {
    for (const tt::DeviceKind kind : {tt::DeviceKind::ACID, tt::DeviceKind::MONO, tt::DeviceKind::POLY,
                                      tt::DeviceKind::SUCKER}) {
        App a;
        a.open_table();
        a.s.tabletop.rig = tt::Rig{};
        a.place(kind);
        a.s.tabletop.screen = tt::Screen::DEVICE;
        const tt::Device& d = a.s.tabletop.rig.device[a.s.tabletop.device];
        CHECK(d.kind == kind);
        const auto holds = [&](int step, int knob = -1) { return tt::lane_holds(a.p(), d, 0, step, knob); };
        const auto value = [&](int step, int knob) { return tt::lane_value(a.p(), d, 0, step, knob); };

        // OVERDUB stands right of REC, and A switches it.
        a.view().row  = tt::Row::PATTERN;
        a.view().slot = tt::SLOT_REC;
        a.tap(Button::DPAD_RIGHT);
        CHECK(a.view().slot == tt::SLOT_OVERDUB && help_topic(a.s) == HelpTopic::TT_OVERDUB);
        a.a();
        CHECK(!a.s.tabletop.rec.overdub);
        a.a();
        CHECK(a.s.tabletop.rec.overdub && a.p().knobLanes.empty());
        a.tap(Button::DPAD_LEFT);
        CHECK(a.view().slot == tt::SLOT_REC);

        // Down from the knobs: the macros, the length box, ..., SLIDE, then AUTO.
        a.view().row  = tt::Row::KNOBS;
        a.view().knob = 0;
        std::vector<tt::Row> seen{tt::Row::KNOBS};
        for (int i = 0; i < 12; ++i) {
            a.tap(Button::DPAD_DOWN);
            if (a.view().row != seen.back()) seen.push_back(a.view().row);
        }
        CHECK(seen.back() == tt::Row::AUTO);
        CHECK(std::find(seen.begin(), seen.end(), tt::Row::LANE) != seen.end());

        // A on a box opens the step; a turn there changes that step only.
        a.view().step = 4;
        CHECK(help_topic(a.s) == HelpTopic::TT_AUTO && !holds(4));
        a.a();
        CHECK(a.s.tabletop.editing_lane() && a.s.tabletop.laneEdit == 4 && help_topic(a.s) == HelpTopic::TT_AUTO_EDIT);
        CHECK(a.p().knobLanes.empty());   // looking changes nothing
        a.view().knob = 0;
        const int base = value(0, 0);
        const Button way = base >= tt::knob_at(a.p().instruments[static_cast<size_t>(d.instrument)], kind, 0).top
                               ? Button::DPAD_LEFT : Button::DPAD_RIGHT;
        a.chord(Button::A, way);
        const int set = value(4, 0);
        CHECK(set != base && holds(4, 0) && value(3, 0) == base && value(5, 0) == base && value(15, 0) == base);
        CHECK(tt::lane_returns(a.p(), d, 0, 5) && !tt::lane_returns(a.p(), d, 0, 4));
        CHECK(tt::knob_at(a.p().instruments[static_cast<size_t>(d.instrument)], kind, 0).value == base);
        // Another knob on the same step, and A+B takes only the one under the cursor off.
        a.tap(Button::DPAD_RIGHT);
        a.chord(Button::A, Button::DPAD_UP);
        a.chord(Button::A, Button::DPAD_DOWN);
        CHECK(holds(4, 1));
        a.chord(Button::A, Button::B);
        CHECK(!holds(4, 1) && holds(4, 0));
        a.tap(Button::B);
        CHECK(!a.s.tabletop.editing_lane() && a.view().row == tt::Row::AUTO && a.s.tabletop.open);
        // A+B on the box clears the step, and the way back on the next one with it.
        a.chord(Button::A, Button::B);
        CHECK(a.p().knobLanes.empty());

        // The length box: A unlocks, A with an arrow changes the length, A+B locks.
        a.view().row = tt::Row::LANE;
        CHECK(help_topic(a.s) == HelpTopic::TT_LANE_LEN && tt::lane_locked(a.p(), d, 0));
        a.chord(Button::A, Button::DPAD_RIGHT);
        CHECK(tt::lane_locked(a.p(), d, 0) && a.s.statusMessage == "PRESS A TO UNLOCK");
        a.a();
        CHECK(!tt::lane_locked(a.p(), d, 0) && tt::lane_length(a.p(), d, 0, 16) == 16);
        a.chord(Button::A, Button::DPAD_UP);
        CHECK(tt::lane_length(a.p(), d, 0, 16) == 24);
        a.chord(Button::A, Button::DPAD_RIGHT);
        CHECK(tt::lane_length(a.p(), d, 0, 16) == 25);
        // A lane longer than the pattern: its boxes have a second page.
        a.view().row  = tt::Row::AUTO;
        a.view().step = 2;
        a.chord(Button::B, Button::DPAD_RIGHT);
        CHECK(a.view().lanePage == 1 && a.view().page == 0);
        a.a();
        CHECK(a.s.tabletop.laneEdit == 18);
        a.tap(Button::B);
        a.view().step = 12;   // step 29
        a.a();
        CHECK(!a.s.tabletop.editing_lane() && a.s.statusMessage == "STEP IS PAST THE END");
        a.view().row = tt::Row::LANE;
        a.chord(Button::A, Button::B);
        CHECK(tt::lane_locked(a.p(), d, 0) && a.p().knobLanes.empty());

        // Any other gesture ends the edit and does its own job.
        a.view().row  = tt::Row::AUTO;
        a.view().step = 0;
        a.a();
        a.chord(Button::R_SHIFT, Button::DPAD_UP);
        CHECK(a.s.tabletop.screen == tt::Screen::TABLE && a.s.tabletop.laneEdit == -1);
    }
    std::printf("ok: OVERDUB, the lane length and the AUTO boxes work on all four synths\n");
}

// A value set through the step boxes is heard on that step, and on no other.
void test_lane_step_sound() {
    App a;
    a.open();
    a.chord(Button::R_SHIFT, Button::DPAD_RIGHT);
    const tt::Device& d = a.s.tabletop.rig.device[a.s.tabletop.device];
    CHECK(d.kind == tt::DeviceKind::ACID);
    for (int i = 0; i < 16; ++i) {
        on(a, tt::Row::STEPS, i);
        a.a();
    }
    const synth::va::Engine& e = synth::va::acid_engine();
    int cutoff = -1;
    for (int i = 0; i < e.paramCount; ++i)
        if (std::strcmp(e.params[i].name, "CUTOFF") == 0) cutoff = i;
    a.view().row  = tt::Row::KNOBS;
    a.view().knob = cutoff;
    for (int i = 0; i < 16; ++i) a.chord(Button::A, Button::DPAD_DOWN);
    const std::vector<double> dry = brightness(a.p(), 16);
    a.view().row  = tt::Row::AUTO;
    a.view().step = 6;
    a.a();
    a.view().knob = cutoff;
    for (int i = 0; i < 12; ++i) a.chord(Button::A, Button::DPAD_UP);
    const std::vector<double> wet = brightness(a.p(), 16);
    double other = 0;
    for (int i = 0; i < 16; ++i)
        if (i != 6) other = std::max(other, std::fabs(wet[static_cast<size_t>(i)] / dry[static_cast<size_t>(i)] - 1.0));
    std::printf("   step 7: %.2f times as bright, other steps within %.3f\n", wet[6] / dry[6], other);
    CHECK(wet[6] > 1.3 * dry[6] && other < 0.05);
    std::printf("ok: a value set on a step box changes the sound at that step only\n");
}

void test_lane_record() {
    App a;
    a.open();
    a.chord(Button::R_SHIFT, Button::DPAD_RIGHT);
    const int device = a.s.tabletop.device;
    CHECK(a.s.tabletop.rig.device[device].kind == tt::DeviceKind::ACID);
    const tt::Device& d     = a.s.tabletop.rig.device[device];
    const int         track = d.tracks[0];
    for (int i = 0; i < 16; i += 4) {
        on(a, tt::Row::STEPS, i);
        a.a();
    }
    const synth::va::Engine& e = synth::va::acid_engine();
    const auto turn = [&](Button dir) {
        a.view().row  = tt::Row::KNOBS;
        a.view().knob = 1;
        a.chord(Button::A, dir);
    };
    const auto base = [&] { return songcore::va_value(a.p().instruments[static_cast<size_t>(d.instrument)], e, 1); };
    const auto holds = [&](int step) { return tt::lane_holds(a.p(), d, 0, step, 1); };
    const auto value = [&](int step) { return tt::lane_value(a.p(), d, 0, step, 1); };
    const int  def   = base();

    // Stopped, a knob turn with REC on sets the instrument, as ever.
    a.chord(Button::R_SHIFT, Button::START);
    turn(Button::DPAD_UP);
    CHECK(base() == def + 16 && a.p().knobLanes.empty());
    a.chord(Button::A, Button::B);
    CHECK(base() == def);

    // Playing: the turn goes on the step that plays, and the instrument stays.
    a.s.tabletop.rec.loop = true;
    a.tap(Button::START);
    CHECK(a.s.tabletop.rec.armed && a.s.tabletop.rec.overdub);
    run_to(a, track, 3);
    turn(Button::DPAD_UP);
    CHECK(base() == def && holds(3) && value(3) == def + 16 && value(2) == def && value(9) == def + 16);
    CHECK(a.d->tabletop_lane_step(device) == 3);
    // Overdub: another step adds to it.
    run_to(a, track, 9);
    turn(Button::DPAD_UP);
    CHECK(holds(3) && holds(9) && value(9) == def + 32);
    run_to(a, track, 2);
    run_to(a, track, 5);
    CHECK(holds(3) && holds(9));

    // Replace: the steps passed lose what they had, and the turned knob is recorded anew.
    a.d->tabletop_overdub_switch();
    CHECK(!a.s.tabletop.rec.overdub && a.s.statusMessage == "OVERDUB OFF");
    run_to(a, track, 11);
    CHECK(holds(3) && !holds(9));   // step 3 was not passed yet
    run_to(a, track, 5);
    CHECK(!holds(3) && a.p().knobLanes.empty());
    // A knob turned while it replaces is held: it goes on, and starts the next round.
    run_to(a, track, 8);
    turn(Button::DPAD_UP);
    CHECK(holds(8) && value(8) == def + 16);
    run_to(a, track, 2);
    run_to(a, track, 9);
    CHECK(holds(0) && value(0) == def + 16 && !holds(8));
    a.d->tabletop_overdub_switch();
    a.d->tabletop_overdub_switch();
    run_to(a, track, 2);
    CHECK(a.p().knobLanes.empty());

    // Unlocked, 12 steps: the turn goes on the lane's own step.
    a.d->tabletop_overdub_switch();
    a.d->tabletop_lane_lock(false);
    CHECK(!tt::lane_locked(a.p(), d, 0) && tt::lane_length(a.p(), d, 0, 16) == 16);
    a.d->tabletop_lane_length(12);
    CHECK(tt::lane_length(a.p(), d, 0, 16) == 12);
    run_to(a, track, 7);
    const int at = a.d->tabletop_lane_step(device);
    CHECK(at >= 0 && at < 12);
    turn(Button::DPAD_UP);
    CHECK(holds(at));
    // A pattern later the lane stands 16 - 12 = 4 steps further on.
    run_to(a, track, 8);
    run_to(a, track, 7);
    CHECK(a.d->tabletop_lane_step(device) == (at + 4) % 12);

    // Undo takes the take's lane changes back.
    a.tap(Button::START);
    a.chord(Button::L_SHIFT, Button::B);
    CHECK(!holds(at));
    // The same round had cleared step 0 while replacing: that comes back too.
    CHECK(holds(0));

    // By hand, one step at a time.
    a.d->tabletop_lane_lock(true);
    a.d->tabletop_lane_clear(0);
    CHECK(a.p().knobLanes.empty());
    CHECK(a.d->tabletop_lane_turn(5, 1, 16, false));
    CHECK(holds(5) && value(5) == def + 16 && value(4) == def && base() == def);
    a.d->tabletop_lane_clear(5, 1);
    CHECK(a.p().knobLanes.empty());

    // One loop: a take that turned a knob ends with the pattern.
    a.s.tabletop.rec.loop = false;
    a.chord(Button::R_SHIFT, Button::START);
    a.tap(Button::START);
    CHECK(a.s.tabletop.rec.armed);
    run_to(a, track, 6);
    turn(Button::DPAD_UP);
    run_to(a, track, 2);
    CHECK(!a.s.tabletop.rec.armed && holds(6) && !holds(2));
    std::printf("ok: REC puts knob turns on the step that plays, OVERDUB off replaces, per step by hand\n");
}

void test_synth() {
    App a;
    a.open();
    a.chord(Button::R_SHIFT, Button::DPAD_RIGHT);
    CHECK(a.s.tabletop.device == 1 && a.s.tabletop.rig.device[1].tracks[0] == 3);
    CHECK(a.s.tabletop.rig.device[2].tracks[0] == 4);

    // A note, an accent, a slide.
    on(a, tt::Row::STEPS, 0);
    a.a();
    const int id = a.s.tabletop.rig.device[1].instrument;
    CHECK(id >= 0 && a.p().instruments[static_cast<size_t>(id)].instrumentType == InstrumentType::ACID);
    CHECK(a.p().instruments[static_cast<size_t>(id)].transposeEnabled);
    CHECK(synth_step(a, 0)->note == songcore::note_from_midi(36) && synth_step(a, 0)->volume == 0x60);
    on(a, tt::Row::ACCENT, 0);
    a.a();
    on(a, tt::Row::SLIDE, 0);
    a.a();
    CHECK(synth_step(a, 0)->volume == 0x7F && synth_step(a, 0)->fx[0].type == songcore::FX_LEG);
    // A step without a note takes neither.
    std::string before = a.blob();
    on(a, tt::Row::ACCENT, 1);
    a.a();
    CHECK(a.blob() == before && a.s.statusMessage == "NO NOTE ON THIS STEP");

    // The pitch moves, and the next note takes it.
    on(a, tt::Row::STEPS, 0);
    a.chord(Button::A, Button::DPAD_UP);
    a.chord(Button::A, Button::DPAD_RIGHT);
    on(a, tt::Row::STEPS, 8);
    a.a();
    CHECK(songcore::note_to_midi(synth_step(a, 8)->note) == 49 && synth_step(a, 8)->volume == 0x60);

    // A knob changes the instrument.
    a.view().row  = tt::Row::KNOBS;
    a.view().knob = 1;
    a.chord(Button::A, Button::DPAD_UP);
    const synth::va::Engine& acid = synth::va::acid_engine();
    CHECK(songcore::va_value(a.p().instruments[static_cast<size_t>(id)], acid, 1) == acid.params[1].def + 16);
    a.chord(Button::A, Button::B);
    CHECK(songcore::va_value(a.p().instruments[static_cast<size_t>(id)], acid, 1) == acid.params[1].def);

    // Another sound's note stays.
    PhraseStep* s = tt::make_step(a.p(), 3, 0, 2);
    s->note = Note{0, 4};
    s->instrument = 9;
    before = a.blob();
    on(a, tt::Row::STEPS, 2);
    a.a();
    a.chord(Button::A, Button::B);
    CHECK(a.blob() == before && a.s.statusMessage == "STEP HAS ANOTHER SOUND");

    // MONO has its own instrument and track, and both play.
    a.chord(Button::R_SHIFT, Button::DPAD_RIGHT);
    on(a, tt::Row::STEPS, 4);
    a.a();
    const int mono = a.s.tabletop.rig.device[2].instrument;
    CHECK(mono >= 0 && mono != id && synth_step(a, 4)->volume == 0x7F);
    CHECK(synth_step(a, 4)->note == songcore::note_from_midi(48));
    a.run(600);
    a.tap(Button::START);
    CHECK(a.run(200) > 0.01f);
    a.latch(Button::A);   // MONO alone
    CHECK(!a.p().tracks[4].mute && a.p().tracks[3].mute);
    a.run(200);
    CHECK(a.run(800) > 0.01f);
    a.tap(Button::START);

    // The same devices are read from the song again.
    a.close();
    a.open();
    CHECK(a.s.tabletop.rig.device[1].instrument == id && a.s.tabletop.rig.device[1].tracks[0] == 3);
    CHECK(a.s.tabletop.rig.device[2].instrument == mono && a.s.tabletop.rig.device[2].tracks[0] == 4);
    std::printf("ok: ACID and MONO: notes, accent, slide and knobs go into the song\n");
}

void test_desk() {
    const Project old = older_song();   // a track a drum group
    App a(&old);
    a.open();
    a.hit(PAD_BD, 0);
    a.chord(Button::R_SHIFT, Button::DPAD_RIGHT);
    on(a, tt::Row::STEPS, 0);
    a.a();
    const int boom = a.s.tabletop.rig.device[0].instrument, acid = a.s.tabletop.rig.device[1].instrument;
    const auto ins = [&](int id) -> songcore::Instrument& { return a.p().instruments[static_cast<size_t>(id)]; };
    const auto way = [&](Button d) { a.chord(Button::A, d); };

    a.chord(Button::R_SHIFT, Button::DPAD_DOWN);
    CHECK(a.s.tabletop.desk() && a.s.tabletop.open && a.s.tabletop.strip == 0);
    // Up from the fader: FILT, PAN, DEL, REV.
    for (int i = 0; i < 4; ++i) a.tap(Button::DPAD_UP);
    CHECK(a.s.tabletop.deskRow == tt::DeskRow::REV);
    way(Button::DPAD_UP);
    CHECK(ins(boom).reverbSend == 16 && ins(acid).reverbSend == 0);
    CHECK(tt::strip_instrument(a.p(), a.s.tabletop.rig, 2) == boom);   // the drum machine's three strips
    a.tap(Button::DPAD_DOWN);
    way(Button::DPAD_RIGHT);
    CHECK(ins(boom).delaySend == 1);
    a.tap(Button::DPAD_DOWN);
    for (int i = 0; i < 3; ++i) a.tap(Button::DPAD_RIGHT);
    way(Button::DPAD_LEFT);
    CHECK(ins(acid).pan == 0x7F && ins(boom).pan == 0x80);
    for (int i = 0; i < 2; ++i) a.tap(Button::DPAD_DOWN);   // past FILT, onto the fader
    way(Button::DPAD_DOWN);
    CHECK(a.p().tracks[3].volume == 0xEF && a.p().tracks[0].volume == 0xFF);
    for (int i = 0; i < 2; ++i) a.tap(Button::DPAD_DOWN);   // past PRE / POST, onto MUTE
    a.a();
    CHECK(a.p().tracks[3].mute && !a.p().tracks[0].mute);
    a.a();
    CHECK(!a.p().tracks[3].mute);
    for (int i = 0; i < 5; ++i) a.tap(Button::DPAD_RIGHT);
    CHECK(a.s.tabletop.strip == tt::STRIP_MIX);
    a.tap(Button::DPAD_UP);   // MIX has the fader only
    way(Button::DPAD_DOWN);
    CHECK(a.p().masterVolume == 0xEF);
    a.chord(Button::A, Button::B);
    CHECK(a.p().masterVolume == 0xFF);

    // A track with no sound has no knobs.
    a.tap(Button::DPAD_LEFT);
    for (int i = 0; i < 4; ++i) a.tap(Button::DPAD_UP);
    const std::string before = a.blob();
    way(Button::DPAD_UP);
    CHECK(a.blob() == before && a.s.statusMessage == "NO SOUND HERE");

    // The meters move while the desk is up, and MIX turned down is heard.
    EngineFeed feed;
    a.s.currentScreen = ScreenType::PROJECT;
    a.run(600);
    a.tap(Button::START);
    float meter = 0, mix = 0;
    for (int i = 0; i < 200; ++i) {
        a.run(1);
        a.s.isPlaying = true;
        feed.poll(*a.r.engine, a.r.host, a.s, static_cast<long long>(a.now += 70));
        meter = std::max(meter, a.s.trackPeaks[0]);
        mix   = std::max(mix, a.s.masterPeaks[0]);
    }
    CHECK(meter > 0.01f && mix > 0.01f);
    a.tap(Button::START);

    a.tap(Button::B);
    CHECK(a.s.tabletop.panel() && a.s.tabletop.open);
    a.close();
    std::printf("ok: the desk turns REV, DEL, PAN, MUTE, the faders and MIX\n");
}

// ─── The mixers' knobs ───────────────────────────────────────────────────────────────────────────

// An empty table with one device of `kind` and one note on it; its track. A sampler gets a sample.
int lone_device(App& a, tt::DeviceKind kind) {
    if (kind == tt::DeviceKind::SOUNDFONT)   // the factory one, where the app looks for it
        std::filesystem::copy_file(g_sounds + "/Soundfonts/Factory.sf2",
                                   StdFileSystem{g_dir}.soundfonts_directory() + "/Factory.sf2",
                                   std::filesystem::copy_options::overwrite_existing);
    a.open_table();
    while (a.s.tabletop.rig.count > 0) {
        a.s.tabletop.cell = 0;
        a.chord(Button::A, Button::B);
    }
    CHECK(a.place(kind));
    a.a();
    if (kind == tt::DeviceKind::DRUM) {
        a.hit(PAD_BD, 0);
    } else {
        on(a, tt::Row::STEPS, 0);
        a.a();
    }
    const tt::Device& d = a.s.tabletop.rig.device[0];
    if (kind == tt::DeviceKind::SAMPLER) {
        songcore::Instrument& ins = a.p().instruments[static_cast<size_t>(d.instrument)];
        CHECK(a.r.host.load_sample(d.instrument, g_sounds + "/Samples/Factory/" + tt::CRATE_KIT[0].file));
        CHECK(ins.sampleFilePath.has_value());
    }
    a.a();   // the step again: the panel stays as it is below
    a.a();
    return d.tracks[0];
}

// Every knob that stands on a DESK 8 strip changes the sound and is in the file; A+B takes it back.
void test_strip_sounds() {
    for (int k = 0; k < tt::KIND_COUNT; ++k) {
        const tt::DeviceKind kind = static_cast<tt::DeviceKind>(k);
        if (kind == tt::DeviceKind::CRATE || kind == tt::DeviceKind::MIDI) continue;
        App       a;
        const int track = lone_device(a, kind);
        a.chord(Button::R_SHIFT, Button::DPAD_DOWN);
        CHECK(a.s.tabletop.desk() && a.s.tabletop.rig.input[track] == track);
        a.s.tabletop.strip = track;
        const Project     base  = a.p();
        const std::string plain = a.r.render(base);
        CHECK(audible(plain));
        a.r.load(base);
        const std::vector<int> ids = tt::strip_sounds(a.p(), a.s.tabletop.rig, track);
        CHECK(ids.size() == 1);
        const size_t id = static_cast<size_t>(ids.front());
        std::string  dead;
        for (int row = 0; row < tt::KNOB_COUNT; ++row) {
            const tt::StripKnob knob = static_cast<tt::StripKnob>(row);
            a.s.tabletop.deskRow     = static_cast<tt::DeskRow>(row);
            const bool down = knob == tt::StripKnob::TRIM || knob == tt::StripKnob::PAN || knob == tt::StripKnob::FILTER;
            const int presses = tt::is_eq_knob(knob) ? 3 : knob == tt::StripKnob::REV || knob == tt::StripKnob::DEL ? 8 : 4;
            for (int i = 0; i < presses; ++i) a.chord(Button::A, down ? Button::DPAD_DOWN : Button::DPAD_UP);
            const Project turned = a.p();
            if (a.r.render(turned) == plain) dead += std::string(" ") + tt::KNOB_NAMES[row];
            // And the file holds it: the song read back has the knob where it was left.
            const Project back = songcore::parse_project(nlohmann::json::parse(songcore::serialize_project(turned)));
            const songcore::Instrument &was = turned.instruments[id], &is = back.instruments[id];
            CHECK(is.volume == was.volume && is.eqSlot == was.eqSlot && is.reverbSend == was.reverbSend &&
                  is.delaySend == was.delaySend && is.pan == was.pan && is.filterType == was.filterType &&
                  is.filterCut == was.filterCut && back.tabletop == turned.tabletop);
            if (tt::is_eq_knob(knob))
                CHECK(was.eqSlot == 127 && tt::eq_gain(back, ids.front(), tt::eq_band_of(knob)) == tt::EQ_TOP);
            a.r.load(turned);
            a.chord(Button::A, Button::B);
            Project now  = a.p();
            now.tabletop = base.tabletop;
            CHECK(songcore::serialize_project(now) == songcore::serialize_project(base));
        }
        if (!dead.empty()) std::printf("    %s: no change in the sound from%s\n", tt::kind_def(kind).name, dead.c_str());
        CHECK(dead.empty());
        std::printf("ok: %s: the 8 knobs of its strip change the sound, are saved and go back\n",
                    tt::kind_def(kind).name);
    }
    std::filesystem::remove(StdFileSystem{g_dir}.soundfonts_directory() + "/Factory.sf2");
}

// What the knobs never write, and what they do not show.
void test_strip_guards() {
    App       a;
    const int track = lone_device(a, tt::DeviceKind::ACID);
    a.chord(Button::R_SHIFT, Button::DPAD_DOWN);
    a.s.tabletop.strip = track;
    const int    id = a.s.tabletop.rig.device[0].instrument;
    const size_t i  = static_cast<size_t>(id);
    const auto   turn = [&](tt::DeskRow row, Button way, int times = 1) {
        a.s.tabletop.deskRow = row;
        a.s.statusMessage.clear();
        for (int n = 0; n < times; ++n) a.chord(Button::A, way);
    };
    const auto refused = [&](const char* why) {
        for (const tt::DeskRow row : {tt::DeskRow::HI, tt::DeskRow::MID, tt::DeskRow::LOW}) {
            for (const Button way : {Button::DPAD_UP, Button::DPAD_DOWN, Button::B}) {
                const std::string before = a.blob();
                turn(row, way);
                CHECK(a.blob() == before && a.s.statusMessage == why);
            }
        }
    };

    // The user's own curve on INSTRUMENT: a band of another shape.
    a.p().eqPresets[3].bands[1] = songcore::EqBand{EQ_BELL, 0x60, 180, 0xC0};
    a.p().instruments[i].eqSlot = 3;
    refused("EQ 03 IS YOUR OWN");
    turn(tt::DeskRow::REV, Button::DPAD_UP);   // the other knobs still turn
    CHECK(a.p().instruments[i].reverbSend == 16 && a.p().instruments[i].eqSlot == 3);

    // The mixer's own shape, but something else plays through it.
    a.p().instruments[i].eqSlot = -1;
    turn(tt::DeskRow::LOW, Button::DPAD_UP);
    const int slot = a.p().instruments[i].eqSlot;
    CHECK(slot == 127 && tt::eq_gain(a.p(), id, 0) == 160);
    const songcore::EqPreset mine = a.p().eqPresets[127];
    a.p().masterEqSlot = 127;
    refused("EQ 7F IS SHARED");
    a.p().masterEqSlot = -1;
    a.p().delayInputEq = 127;
    refused("EQ 7F IS SHARED");
    a.p().delayInputEq = -1;
    a.p().phrases[200].steps[0].fx[0] = songcore::FxSlot{songcore::FX_EQN, 127};
    refused("EQ 7F IS SHARED");
    a.p().phrases[200].steps[0].fx[0] = songcore::FxSlot{};
    a.p().tables[5].rows[3].fx[2]     = songcore::FxSlot{songcore::FX_EQM, 127};
    refused("EQ 7F IS SHARED");
    a.p().tables[5].rows[3].fx[2] = songcore::FxSlot{};
    a.p().instruments[90].eqSlot  = 127;
    refused("EQ 7F IS SHARED");
    a.p().instruments[90].eqSlot = -1;
    CHECK(a.p().eqPresets[127].bands[0].gain == mine.bands[0].gain);

    // A turn stops at 0 dB, goes no further than 12, and all flat leaves no EQ behind.
    turn(tt::DeskRow::LOW, Button::DPAD_DOWN, 2);
    CHECK(tt::eq_gain(a.p(), id, 0) == 80);
    turn(tt::DeskRow::LOW, Button::DPAD_RIGHT, 3);
    CHECK(tt::eq_gain(a.p(), id, 0) == 110);
    turn(tt::DeskRow::LOW, Button::DPAD_UP);   // 4 dB from -1: it stops at 0
    CHECK(tt::eq_gain(a.p(), id, 0) == tt::EQ_FLAT);
    CHECK(a.p().instruments[i].eqSlot == -1 && tt::eq_is_empty(a.p().eqPresets[127]));
    turn(tt::DeskRow::HI, Button::DPAD_UP, 9);
    CHECK(tt::eq_gain(a.p(), id, 2) == tt::EQ_TOP);
    a.chord(Button::A, Button::B);
    CHECK(a.p().instruments[i].eqSlot == -1);

    // A new preset skips one the user made and one a command names; with none free, nothing is written.
    a.p().eqPresets[127].bands[0] = songcore::EqBand{EQ_LOW_CUT, 0x40, 120, 0x80};
    a.p().phrases[200].steps[0].fx[0] = songcore::FxSlot{songcore::FX_EQN, 126};
    turn(tt::DeskRow::MID, Button::DPAD_UP);
    CHECK(a.p().instruments[i].eqSlot == 125 && a.p().eqPresets[127].bands[0].type == EQ_LOW_CUT &&
          tt::eq_is_empty(a.p().eqPresets[126]));
    a.chord(Button::A, Button::B);
    for (songcore::EqPreset& e : a.p().eqPresets) e.bands[0].type = EQ_HIGH_CUT;
    const std::string full = a.blob();
    turn(tt::DeskRow::MID, Button::DPAD_UP);
    CHECK(a.blob() == full && a.s.statusMessage == "NO FREE EQ");

    // A knob that has nothing to take back writes nothing, not even the table.
    a.p().tabletop = {};
    const std::string unsaved = a.blob();
    a.s.tabletop.deskRow      = tt::DeskRow::FILTER;
    a.chord(Button::A, Button::B);
    CHECK(a.blob() == unsaved);

    // A filter the user set on INSTRUMENT comes back from the knob's middle; one set while the knob
    // holds it stays.
    a.p().instruments[i].filterType = "bp";
    a.p().instruments[i].filterCut  = 0x55;
    turn(tt::DeskRow::FILTER, Button::DPAD_UP);
    CHECK(a.p().instruments[i].filterType == "hp" && a.p().tabletop.kept.size() == 1);
    turn(tt::DeskRow::FILTER, Button::DPAD_DOWN);
    CHECK(a.p().instruments[i].filterType == "bp" && a.p().instruments[i].filterCut == 0x55 &&
          a.p().tabletop.kept.empty());
    turn(tt::DeskRow::FILTER, Button::DPAD_UP);
    a.p().instruments[i].filterType = "bp";
    a.p().instruments[i].filterCut  = 0x22;
    a.chord(Button::A, Button::B);
    CHECK(a.p().instruments[i].filterType == "bp" && a.p().instruments[i].filterCut == 0x22 &&
          a.p().tabletop.kept.empty());
    // LIVE 4 takes DESK 8's filters off.
    turn(tt::DeskRow::FILTER, Button::DPAD_DOWN);
    CHECK(a.p().instruments[i].filterType == "lp");
    a.place_mixer(tt::MixerKind::LIVE);
    CHECK(a.p().instruments[i].filterType == "bp" && a.p().instruments[i].filterCut == 0x22 &&
          a.p().tabletop.kept.empty());
    // And one set while a knob held it survives the other mixer.
    a.place_mixer(tt::MixerKind::DESK);
    a.chord(Button::R_SHIFT, Button::DPAD_DOWN);
    a.s.tabletop.strip = track;
    turn(tt::DeskRow::FILTER, Button::DPAD_UP);
    a.p().instruments[i].filterType = "off";
    a.place_mixer(tt::MixerKind::LIVE);
    CHECK(a.p().instruments[i].filterType == "off" && a.p().tabletop.kept.empty());

    // MIDI OUT has TRIM and PAN only.
    Project p = a.p();
    tt::Rig rig;
    p.instruments[i].instrumentType = songcore::InstrumentType::EXTERNAL;
    for (int k = 0; k < tt::KNOB_COUNT; ++k) {
        const tt::StripKnob knob = static_cast<tt::StripKnob>(k);
        const bool          has  = knob == tt::StripKnob::TRIM || knob == tt::StripKnob::PAN;
        const tt::Turned    t    = tt::turn_knob(p, rig, {id}, knob, -1, false, false);
        CHECK(has ? t.any() && t.refused.empty() : !t.any() && t.refused == "NOT ON MIDI OUT");
    }
    std::printf("ok: the knobs keep the user's EQ and filter, and MIDI OUT has TRIM and PAN\n");
}

// A group of two sounds on LIVE 4: each moves by the same amount from its own value, and one EQ of the
// user's keeps the group's EQ knobs off both.
void test_strip_groups() {
    App a;
    a.open();
    a.chord(Button::R_SHIFT, Button::DPAD_RIGHT);
    on(a, tt::Row::STEPS, 0);
    a.a();
    a.chord(Button::R_SHIFT, Button::DPAD_RIGHT);
    on(a, tt::Row::STEPS, 0);
    a.a();
    while (a.s.tabletop.screen != tt::Screen::TABLE) a.tap(Button::B);
    const size_t acid = static_cast<size_t>(a.s.tabletop.rig.device[1].instrument);
    const size_t mono = static_cast<size_t>(a.s.tabletop.rig.device[2].instrument);
    a.place_mixer(tt::MixerKind::LIVE);
    a.open_live(1, tt::LiveRow::TRIM);
    const auto ins = [&](size_t i) -> songcore::Instrument& { return a.p().instruments[i]; };
    CHECK((tt::channel_instruments(a.p(), a.s.tabletop.rig, 1) ==
           std::vector<int>{static_cast<int>(acid), static_cast<int>(mono)}));
    const auto turn = [&](tt::LiveRow row, Button way) {
        a.s.tabletop.liveRow = row;
        a.s.statusMessage.clear();
        a.chord(Button::A, way);
    };

    ins(mono).volume = 0x80;
    turn(tt::LiveRow::TRIM, Button::DPAD_DOWN);
    CHECK(ins(acid).volume == 0xEF && ins(mono).volume == 0x70);
    ins(mono).delaySend = 0x20;
    turn(tt::LiveRow::DEL, Button::DPAD_UP);
    CHECK(ins(acid).delaySend == 0x10 && ins(mono).delaySend == 0x30);

    turn(tt::LiveRow::HI, Button::DPAD_UP);
    CHECK(ins(acid).eqSlot >= 0 && ins(mono).eqSlot >= 0 && ins(acid).eqSlot != ins(mono).eqSlot);
    turn(tt::LiveRow::HI, Button::DPAD_RIGHT);
    CHECK(tt::eq_gain(a.p(), static_cast<int>(acid), 2) == 170 && tt::eq_gain(a.p(), static_cast<int>(mono), 2) == 170);
    a.chord(Button::A, Button::B);
    CHECK(ins(acid).eqSlot == -1 && ins(mono).eqSlot == -1);

    a.p().eqPresets[7].bands[0] = songcore::EqBand{EQ_LOW_CUT, 0x40, 120, 0x80};
    ins(mono).eqSlot            = 7;
    const std::string before = a.blob();
    turn(tt::LiveRow::LOW, Button::DPAD_UP);
    CHECK(a.blob() == before && a.s.statusMessage == "EQ 07 IS YOUR OWN");
    std::printf("ok: LIVE 4 moves a group's knobs together, and leaves a group with the user's EQ\n");
}

// The page of the returns, by the buttons: where ←/→ go on both mixers, a box taken off, its mute, and a
// case slider on a return's knob.
void test_return_strips() {
    for (const bool live : {false, true}) {
        App a;
        a.open();
        a.hit(PAD_BD, 0);
        if (live) a.place_mixer(tt::MixerKind::LIVE);
        songcore::init_bus(a.p(), 4, songcore::BUS_COMP);   // AUX 3: the two before it stay empty
        while (a.s.tabletop.screen != tt::Screen::TABLE) a.tap(Button::B);
        a.chord(Button::R_SHIFT, Button::DPAD_DOWN);
        tt::State& t = a.s.tabletop;
        CHECK(t.desk() && !tt::on_returns_page(t.strip));
        const int last = live ? tt::LIVE_MIX : tt::STRIP_MIX;
        for (int i = 0; i < last; ++i) a.tap(Button::DPAD_RIGHT);
        CHECK((live ? t.channel : t.strip) == last);
        for (const int want : {tt::STRIP_RETURN, tt::STRIP_RETURN + 1, tt::STRIP_RETURN + 4, tt::STRIP_MIX_RETURNS}) {
            a.tap(Button::DPAD_RIGHT);
            CHECK(t.strip == want);
        }
        a.tap(Button::DPAD_RIGHT);
        CHECK(!tt::on_returns_page(t.strip) && (live ? t.channel : t.strip) == 0);
        for (int i = 0; i < 2; ++i) a.tap(Button::DPAD_LEFT);
        CHECK(t.strip == tt::STRIP_RETURN + 4);
        a.a();   // the fader: A does nothing
        t.deskRow = tt::DeskRow::MUTE;
        a.a();
        CHECK(a.p().fxSlots[4].mute && !a.p().reverbMute);
        t.deskRow = tt::DeskRow::DRIVE;
        a.chord(Button::A, Button::DPAD_UP);
        CHECK(a.p().fxSlots[4].drive == 16);
        // A slider moves the return's knob, on either mixer.
        t.deskRow = tt::DeskRow::PAN;
        a.event(Button::R_SHIFT, true);
        a.d->slider_move(0, 1);
        a.event(Button::R_SHIFT, false);
        const songcore::SliderMap& m = a.p().sliders[0];
        CHECK(m.kind == songcore::SliderKind::TT_DESK && m.a == tt::STRIP_RETURN + 4);
        a.d->slider_move(0, 0);
        a.d->slider_move(0, pt::ui::SLIDER_TOP);
        CHECK(a.p().fxSlots[4].pan == 0xFF);
        // The box off the rack: the cursor goes to REV.
        songcore::remove_bus(a.p(), 4);
        a.tap(Button::B);
        a.chord(Button::R_SHIFT, Button::DPAD_DOWN);
        CHECK(t.strip == tt::STRIP_RETURN);
    }
    std::printf("ok: the returns have a page on both mixers, past MIX\n");
}

// Random turns on both mixers beside an EQ of the user's: it and its instrument stay as they were.
void test_strip_random() {
    int wrote = 0;
    for (unsigned seed = 1; seed <= 6; ++seed) {
        App a;
        a.open();
        a.hit(PAD_BD, 0);
        a.chord(Button::R_SHIFT, Button::DPAD_RIGHT);
        on(a, tt::Row::STEPS, 0);
        a.a();
        const int acid = a.s.tabletop.rig.device[1].instrument;
        CHECK(acid >= 0 && a.s.tabletop.rig.device[0].instrument >= 0);
        a.p().eqPresets[0].bands[1] = songcore::EqBand{EQ_BELL, 0x60, 180, 0xC0};
        a.p().instruments[static_cast<size_t>(acid)].eqSlot = 0;
        while (a.s.tabletop.screen != tt::Screen::TABLE) a.tap(Button::B);
        if (seed % 2 == 0) a.place_mixer(tt::MixerKind::LIVE);
        const Project before = a.p();
        std::mt19937  rng(seed);
        const Button  way[] = {Button::DPAD_UP, Button::DPAD_DOWN, Button::DPAD_LEFT, Button::DPAD_RIGHT};
        for (int n = 0; n < 2000; ++n) {
            const tt::Screen on_box = a.s.tabletop.screen;   // an insert jack's shelf or box: back first
            if (on_box == tt::Screen::SHELF || on_box == tt::Screen::INSERT) a.tap(Button::B);
            if (!a.s.tabletop.desk()) a.chord(Button::R_SHIFT, Button::DPAD_DOWN);
            switch (rng() % 6) {
                case 0: case 1: a.tap(way[rng() % 4]); break;
                case 2: case 3: case 4: a.chord(Button::A, way[rng() % 4]); break;
                default: a.chord(Button::A, Button::B); break;
            }
            const songcore::EqPreset& e = a.p().eqPresets[0];
            CHECK(a.p().instruments[static_cast<size_t>(acid)].eqSlot == 0 && e.bands[1].gain == 180 &&
                  e.bands[1].freq == 0x60 && e.bands[1].q == 0xC0 && e.bands[0].type == EQ_OFF);
            wrote += !tt::eq_is_empty(a.p().eqPresets[127]);
        }
        std::vector<tt::Device> seen;
        remember(a.s.tabletop.rig, seen);
        CHECK(only_shown_changed(before, a.p(), a.s.tabletop.rig, seen, false, a.s.tabletop.live()));
    }
    CHECK(wrote > 0);
    std::printf("ok: 12000 random presses on the mixers left the user's EQ as it was (the mixer held an EQ of its own after %d)\n",
                wrote);
}

// The table: add, take off and get back.
void test_table() {
    App a;
    const std::string empty = a.blob();
    a.open_table();
    CHECK(a.s.tabletop.rig.count == 3);
    CHECK(a.place(tt::DeviceKind::POLY));
    CHECK(a.s.tabletop.rig.count == 4 && a.s.tabletop.cell == 3 && a.s.tabletop.rig.device[3].tracks[0] == 5);
    CHECK(a.music() == empty && a.p().tabletop.present);   // on the table, not yet in the music
    // A note on it makes its instrument.
    a.a();
    CHECK(a.s.tabletop.panel());
    on(a, tt::Row::STEPS, 0);
    a.a();
    const int poly = a.s.tabletop.rig.device[3].instrument;
    CHECK(poly >= 0 && a.p().instruments[static_cast<size_t>(poly)].instrumentType == InstrumentType::POLY);
    CHECK(a.p().instruments[static_cast<size_t>(poly)].name == "POLY");
    // Taken off, its step stays; added again, it gets its track and its sound back.
    a.tap(Button::B);
    const std::string with = a.music();
    a.chord(Button::A, Button::B);
    CHECK(a.s.tabletop.rig.count == 3 && a.music() == with);
    CHECK(a.place(tt::DeviceKind::POLY));
    CHECK(a.s.tabletop.rig.device[3].instrument == poly && a.s.tabletop.rig.device[3].tracks[0] == 5);
    CHECK(a.music() == with);
    // A track a device: all eight places fill, and then the table is full.
    CHECK(a.place(tt::DeviceKind::DRUM) && a.place(tt::DeviceKind::ACID) && a.place(tt::DeviceKind::FM) &&
          a.place(tt::DeviceKind::MACRO));
    CHECK(a.s.tabletop.rig.count == 8 && a.music() == with);
    CHECK(tt::owned_tracks(a.s.tabletop.rig) == 0xFF);
    // Two of one kind keep apart: the second ACID takes a slot of its own.
    int acids[2], n = 0;
    for (int k = 0; k < a.s.tabletop.rig.count; ++k)
        if (a.s.tabletop.rig.device[k].kind == tt::DeviceKind::ACID) {
            while (a.s.tabletop.screen != tt::Screen::TABLE) a.tap(Button::B);
            a.s.tabletop.cell = k;
            a.a();
            on(a, tt::Row::STEPS, 2);
            a.a();
            acids[n++] = a.s.tabletop.rig.device[k].instrument;
        }
    CHECK(n == 2 && acids[0] >= 0 && acids[1] >= 0 && acids[0] != acids[1]);
    std::printf("ok: devices go on the table and off it, and the song keeps their steps\n");
}

// Each kind of device: every knob and every lane, and nothing else of the song.
void test_every_kind() {
    for (int k = 0; k < tt::KIND_COUNT; ++k) {
        const tt::DeviceKind kind = static_cast<tt::DeviceKind>(k);
        if (kind == tt::DeviceKind::CRATE) continue;   // test_crate
        App a;
        a.open_table();
        while (a.s.tabletop.rig.count > 0) {   // an empty table
            a.s.tabletop.cell = 0;
            a.chord(Button::A, Button::B);
        }
        const Project before = a.p();
        CHECK(a.place(kind));
        const int at = a.s.tabletop.rig.count - 1;
        a.a();
        CHECK(a.s.tabletop.panel() && a.s.tabletop.device == at);
        const tt::Device& d = a.s.tabletop.rig.device[at];
        if (kind == tt::DeviceKind::DRUM) {
            a.hit(PAD_BD, 0);
        } else {
            on(a, tt::Row::STEPS, 0);
            a.a();
            a.chord(Button::A, Button::DPAD_UP);
            on(a, tt::Row::SLIDE, 0);
            a.a();
        }
        CHECK(d.instrument >= 0);
        const songcore::Instrument& ins = a.p().instruments[static_cast<size_t>(d.instrument)];
        CHECK(ins.instrumentType == tt::kind_def(kind).type && ins.name == tt::kind_def(kind).name);
        int turned = 0;
        for (int i = 0; kind != tt::DeviceKind::DRUM && i < tt::knob_count(kind); ++i) {
            a.view().row  = tt::Row::KNOBS;
            a.view().knob = i;
            const int was = tt::knob_at(ins, kind, i).value;
            const tt::Field field = tt::knob_at(ins, kind, i).field;
            a.s.statusMessage.clear();
            a.chord(Button::A, Button::DPAD_RIGHT);
            if (tt::knob_at(ins, kind, i).value == was) a.chord(Button::A, Button::DPAD_LEFT);
            if (kind == tt::DeviceKind::MIDI) {
                // No CC picked: the knob says so and writes nothing.
                CHECK(tt::knob_at(ins, kind, i).value == was && a.s.statusMessage == "SET THE CC ON INSTRUMENT");
                continue;
            }
            CHECK(tt::knob_at(ins, kind, i).value != was);
            ++turned;
            if (field == tt::Field::FILTER) continue;   // CUT and RES need it on
            a.chord(Button::A, Button::B);
            CHECK(tt::knob_at(ins, kind, i).value == tt::knob_at(ins, kind, i).def);
        }
        std::vector<tt::Device> seen;
        remember(a.s.tabletop.rig, seen);
        CHECK(only_shown_changed(before, a.p(), a.s.tabletop.rig, seen));
        std::printf("ok: %s: a step and %d knobs, nothing else\n", tt::kind_def(kind).name, turned);
    }

    // CUT with the filter off writes nothing; a CC knob turns once INSTRUMENT has picked its CC.
    App a;
    a.open_table();
    CHECK(a.place(tt::DeviceKind::MACRO));
    a.a();
    a.view().row  = tt::Row::KNOBS;
    a.view().knob = 3;
    const std::string before = a.blob();
    a.chord(Button::A, Button::DPAD_UP);
    CHECK(a.blob() == before && a.s.statusMessage == "TURN FILT UP FIRST");
    a.view().knob = 2;
    a.chord(Button::A, Button::DPAD_RIGHT);
    const int id = a.s.tabletop.rig.device[a.s.tabletop.device].instrument;
    CHECK(a.p().instruments[static_cast<size_t>(id)].filterType == "lp");
    a.view().knob = 3;
    a.chord(Button::A, Button::DPAD_UP);
    CHECK(a.p().instruments[static_cast<size_t>(id)].filterCut == 16);

    App m;
    m.p().instruments[7].instrumentType   = InstrumentType::EXTERNAL;
    m.p().instruments[7].name             = "GEAR";
    m.p().instruments[7].midiCC[0].cc     = 74;
    m.open_table();
    CHECK(m.place(tt::DeviceKind::MIDI));
    CHECK(m.s.tabletop.rig.device[m.s.tabletop.device].instrument == 7);
    m.a();
    m.view().row  = tt::Row::KNOBS;
    m.view().knob = 0;
    m.chord(Button::A, Button::DPAD_RIGHT);
    CHECK(m.p().instruments[7].midiCC[0].value == 0);
    for (int i = 0; i < 9; ++i) m.chord(Button::A, Button::DPAD_UP);
    CHECK(m.p().instruments[7].midiCC[0].value == 127);
    m.chord(Button::A, Button::B);
    CHECK(m.p().instruments[7].midiCC[0].value == -1);
    std::printf("ok: a filter off and a CC not picked write nothing\n");
}

// The cables, and the table kept in the song.
void test_layout() {
    App a;
    a.open_table();
    CHECK(a.blob().find("\"tabletop\"") == std::string::npos);
    CHECK(a.place(tt::DeviceKind::FM));
    CHECK(a.p().tabletop.present && a.p().tabletop.devices.size() == 4 && a.p().tabletop.inputs.empty());
    CHECK(a.p().tabletop.devices[3].type == "FM" && a.p().tabletop.devices[3].instrument == -1);

    // FM's cable to input 1: the strips swap, and the notes stay where they are.
    a.chord(Button::R_SHIFT, Button::DPAD_RIGHT);
    CHECK(a.s.tabletop.screen == tt::Screen::CABLES);
    a.tap(Button::DPAD_DOWN);   // FM's track is the first free one, T2
    a.a();
    a.tap(Button::DPAD_UP);
    a.a();
    CHECK(a.s.tabletop.rig.input[0] == 1 && a.s.tabletop.rig.input[1] == 0);
    CHECK(a.p().tabletop.inputs == (std::vector<int>{1, 0, 2, 3, 4, 5, 6, 7}));
    // The desk's first strip is that track now.
    a.chord(Button::R_SHIFT, Button::DPAD_DOWN);
    a.s.tabletop.strip = 0;
    CHECK(a.s.tabletop.deskRow == tt::DeskRow::FADER);
    a.chord(Button::A, Button::DPAD_DOWN);
    CHECK(a.p().tracks[1].volume == 0xEF && a.p().tracks[0].volume == 0xFF);
    for (int i = 0; i < 2; ++i) a.tap(Button::DPAD_DOWN);   // MUTE, under the fader and PRE / POST
    a.a();
    CHECK(a.p().tracks[1].mute && !a.p().tracks[0].mute);
    a.close();

    // The file, read again, has the same table.
    const std::string blob = a.blob();
    const Project     back = songcore::parse_project(nlohmann::json::parse(blob));
    CHECK(back.tabletop == a.p().tabletop);
    App b(&back);
    b.open_table();
    CHECK(b.s.tabletop.rig.count == 4 && b.s.tabletop.rig.input[0] == 1 && b.s.tabletop.rig.input[1] == 0);
    CHECK(b.s.tabletop.rig.device[3].kind == tt::DeviceKind::FM && b.s.tabletop.rig.device[3].tracks[0] == 1);

    // An empty table stays empty.
    while (b.s.tabletop.rig.count > 0) {
        b.s.tabletop.cell = 0;
        b.chord(Button::A, Button::B);
    }
    b.close();
    b.open_table();
    CHECK(b.s.tabletop.rig.count == 0 && b.p().tabletop.present);

    // A song changed on the tracker's screens: the instrument is another type, a cable list is broken.
    App c;
    c.open();
    c.a();   // a kick on the step under the cursor
    c.close();
    Project p = c.p();
    p.tabletop = tt::to_layout(c.s.tabletop.rig);
    const int boom = p.tabletop.devices[0].instrument;
    CHECK(boom >= 0);
    p.instruments[static_cast<size_t>(boom)].instrumentType = InstrumentType::SAMPLER;
    p.tabletop.inputs = {0, 0, 0, 0, 0, 0, 0, 0};
    p.tabletop.devices.push_back({"THEREMIN", 3, {7}, {}});
    p.tabletop.devices.push_back({"ACID", 500, {0, 99, -1}, {}});
    const tt::Rig rig = tt::layout_rig(p);
    CHECK(rig.count == 4 && rig.device[0].instrument < 0 && rig.input[3] == 3);
    CHECK(rig.device[3].kind == tt::DeviceKind::ACID && rig.device[3].trackCount == 0);
    std::printf("ok: the cables set the desk, and the song keeps the table\n");
}

// LIVE 4: its filters come and go without a trace, its faders keep the balance, its cables group.
void test_live() {
    const Project old = older_song();   // a track a drum group
    App a(&old);
    a.open();
    for (int i = 0; i < 16; i += 4) a.hit(PAD_BD, i);
    a.tap(Button::B);
    a.s.tabletop.cell = 1;
    a.a();
    for (int i = 0; i < 16; i += 2) {
        a.view().step = i;
        a.a();
    }
    const Project     song  = a.p();
    const std::string plain = a.r.render(song);
    a.r.load(song);
    CHECK(audible(plain));

    a.tap(Button::B);
    a.place_mixer(tt::MixerKind::LIVE);
    CHECK(a.p().tabletop.mixer == "LIVE 4" && a.p().tabletop.filters.empty());
    const int acid = a.s.tabletop.rig.device[1].instrument;
    const size_t ai = static_cast<size_t>(acid);
    a.open_live(1, tt::LiveRow::FILTER);   // BASS
    const std::string own = a.p().instruments[ai].filterType;
    const int         cut = a.p().instruments[ai].filterCut;
    for (int i = 0; i < 5; ++i) a.chord(Button::A, Button::DPAD_DOWN);   // far to the left
    CHECK(a.s.tabletop.rig.filter[1] == 0x80 - 80 && a.p().instruments[ai].filterType == "lp");
    CHECK(a.p().tabletop.kept.size() == 1 && a.p().tabletop.kept[0].instrument == acid &&
          a.p().tabletop.kept[0].type == own && a.p().tabletop.kept[0].cut == cut);
    const Project filtered = a.p();
    CHECK(a.r.render(filtered) != plain);
    a.r.load(filtered);

    // The file keeps the knob and the old filter.
    const Project back = songcore::parse_project(nlohmann::json::parse(a.blob()));
    CHECK(back.tabletop == a.p().tabletop);
    {
        App b(&back);
        b.open_table();
        CHECK(b.s.tabletop.live() && b.s.tabletop.rig.filter[1] == 0x80 - 80 && b.s.tabletop.rig.kept.size() == 1);
        b.open_live(1, tt::LiveRow::FILTER);
        b.chord(Button::A, Button::B);
        CHECK(b.p().instruments[ai].filterType == own && b.p().instruments[ai].filterCut == cut);
        CHECK(b.p().tabletop.kept.empty() && b.p().tabletop.filters.empty());
    }

    // Past the middle in one press: it stops there, and the song is as it was.
    a.s.tabletop.rig.filter[1] = 0x88;
    a.chord(Button::A, Button::DPAD_DOWN);
    CHECK(a.s.tabletop.rig.filter[1] == 0x80 && a.p().instruments[ai].filterType == own);
    Project now = a.p();
    now.tabletop = {};
    CHECK(a.r.render(now) == plain);
    a.r.load(a.r.host.project());

    // The group fader: DRUMS' tracks keep their balance, down to silence and back.
    a.s.tabletop.channel = 0;
    a.s.tabletop.liveRow = tt::LiveRow::FADER;
    a.p().tracks[1].volume = 0x80;
    a.p().tracks[2].volume = 0x40;
    for (int i = 0; i < 20; ++i) a.chord(Button::A, Button::DPAD_DOWN);
    CHECK(a.p().tracks[0].volume == 0 && a.p().tracks[1].volume == 0 && a.p().tracks[2].volume == 0);
    for (int i = 0; i < 20; ++i) a.chord(Button::A, Button::DPAD_UP);
    CHECK(a.p().tracks[0].volume == 0xFF && a.p().tracks[1].volume == 0x80 && a.p().tracks[2].volume == 0x40);
    CHECK(a.p().tracks[3].volume == 0xFF);

    // A track's cable into another group: the group's filter follows it, and lets it go again.
    a.s.tabletop.channel = 2;   // SYNTH: nobody
    a.s.tabletop.liveRow = tt::LiveRow::FILTER;
    a.chord(Button::A, Button::DPAD_UP);
    CHECK(a.s.statusMessage == "NO SOUND HERE" && a.s.tabletop.rig.filter[2] == 0x80);
    a.s.tabletop.channel = 1;
    a.chord(Button::A, Button::DPAD_UP);
    CHECK(a.p().instruments[ai].filterType == "hp");
    a.tap(Button::B);
    while (a.s.tabletop.screen != tt::Screen::TABLE) a.tap(Button::B);
    a.chord(Button::R_SHIFT, Button::DPAD_RIGHT);
    for (int i = 0; i < 3; ++i) a.tap(Button::DPAD_DOWN);   // ACID's track, T4
    a.a();
    a.tap(Button::DPAD_DOWN);   // BASS to SYNTH
    a.a();
    CHECK(a.s.tabletop.rig.channel[3] == 2 && a.p().instruments[ai].filterType == own);
    CHECK((tt::channel_tracks(a.p(), a.s.tabletop.rig, 2) == 1u << 3));
    a.a();
    a.chord(Button::A, Button::B);   // back to the group of its sound
    CHECK(a.s.tabletop.rig.channel[3] == -1 && a.p().instruments[ai].filterType == "hp");
    CHECK(a.p().tabletop.channels.empty());
    a.tap(Button::B);
    a.place_mixer(tt::MixerKind::DESK);
    CHECK(a.p().instruments[ai].filterType == own && a.p().instruments[ai].filterCut == cut);
    CHECK(a.p().tabletop.mixer.empty());
    std::printf("ok: LIVE 4 filters and lets go, keeps the balance of a group, and follows its cables\n");
}

// The shipped kit in the test's own Samples folder, as the app installs it.
void install_kit() {
    std::filesystem::create_directories(g_dir + "/Samples");
    std::filesystem::copy(g_sounds + "/Samples/Factory", g_dir + "/Samples/Factory",
                          std::filesystem::copy_options::recursive | std::filesystem::copy_options::skip_existing);
}

// CRATE's KIT: all eight pads in one step; a folder of Samples/Kits/ is a kit too.
void test_kits() {
    install_kit();
    // Every file of the factory kits is listed with its licence, and no kit repeats a pad's file twice.
    std::ifstream     list(g_sounds + "/SOURCES.tsv");
    const std::string sources((std::istreambuf_iterator<char>(list)), std::istreambuf_iterator<char>());
    for (const tt::CrateKit& kit : tt::CRATE_KITS)
        for (const char* file : kit.file) {
            CHECK(std::filesystem::exists(g_sounds + "/Samples/Factory/" + file));
            CHECK(sources.find(std::string("Samples/Factory/") + file + "\t") != std::string::npos);
        }

    App a;
    a.open_table();
    CHECK(a.place(tt::DeviceKind::CRATE));
    a.a();
    const tt::Device& d = a.s.tabletop.rig.device[a.s.tabletop.device];
    const auto pad  = [&](int i) -> songcore::Instrument& { return a.p().instruments[static_cast<size_t>(d.pads[i])]; };
    const auto file = [&](int i) { return pad(i).sampleFilePath ? *pad(i).sampleFilePath : std::string(); };
    const auto kit  = [&] { return tt::crate_kit_name(a.p(), d); };
    a.view().row  = tt::Row::KNOBS;
    a.view().knob = static_cast<int>(tt::CrateKnob::KIT);
    CHECK(kit() == "HAUS" && d.pads[0] < 0);
    a.chord(Button::A, Button::DPAD_LEFT);   // the first kit: nothing before it
    a.chord(Button::A, Button::DPAD_UP);     // not a gesture of KIT
    CHECK(d.pads[0] < 0);
    a.chord(Button::A, Button::DPAD_RIGHT);
    CHECK(kit() == "KLUB");
    for (int i = 0; i < tt::CRATE_PADS; ++i)
        CHECK(d.pads[i] >= 0 && tt::is_factory_sample(file(i), tt::CRATE_KITS[1].file[i]) &&
              tt::crate_label(a.p(), d, i) == tt::CRATE_KIT[i].name);
    // A pad keeps its sends; TUNE, START and END go back.
    tt::set_crate_value(pad(2), tt::CrateKnob::REV, 0x40);
    tt::set_crate_value(pad(2), tt::CrateKnob::TUNE, 3);
    tt::set_crate_value(pad(2), tt::CrateKnob::START, 0x10);
    a.chord(Button::A, Button::DPAD_RIGHT);
    CHECK(kit() == "TEK" && pad(2).reverbSend == 0x40 && tt::crate_tune(pad(2)) == 0 && pad(2).sampleStart == 0);
    // One sample to one pad still works, and the kit no longer has its name.
    a.view().pad  = 3;
    a.view().knob = static_cast<int>(tt::CrateKnob::SAMPLE);
    const std::string other = file(0);
    a.chord(Button::A, Button::DPAD_RIGHT);
    CHECK(file(0) == other && !tt::is_factory_sample(file(3), tt::CRATE_KITS[2].file[3]) && kit().empty());
    a.view().knob = static_cast<int>(tt::CrateKnob::KIT);
    a.chord(Button::A, Button::DPAD_RIGHT);   // from a mixed kit: the first
    CHECK(kit() == "HAUS");

    // The user's own kit: two files, so two pads change and the others stay.
    std::filesystem::create_directories(g_dir + "/Samples/Kits/MINE");
    for (const char* name : {"2.wav", "1.wav"})
        std::filesystem::copy_file(g_sounds + "/Samples/Factory/Claps/clap_solo.wav",
                                   g_dir + "/Samples/Kits/MINE/" + name,
                                   std::filesystem::copy_options::overwrite_existing);
    for (int i = 0; i < tt::CRATE_KIT_COUNT; ++i) a.chord(Button::A, Button::DPAD_RIGHT);
    CHECK(kit() == "MINE" && file(0).find("MINE/1.wav") != std::string::npos &&
          file(1).find("MINE/2.wav") != std::string::npos &&
          tt::is_factory_sample(file(2), tt::CRATE_KITS[3].file[2]));
    // The song holds the files.
    const Project back = songcore::parse_project(nlohmann::json::parse(a.blob()));
    CHECK(tt::crate_kit_name(back, d) == "MINE");
    std::filesystem::remove_all(g_dir + "/Samples/Kits");
}

// POLY's PATCH: the one unit here with patch memory.
void test_patches() {
    CHECK(tt::has_patches(tt::DeviceKind::POLY));
    for (const tt::DeviceKind kind : {tt::DeviceKind::ACID, tt::DeviceKind::MONO, tt::DeviceKind::SUCKER,
                                      tt::DeviceKind::FM, tt::DeviceKind::MACRO, tt::DeviceKind::CRATE})
        CHECK(!tt::has_patches(kind) && !tt::kind_has_row(kind, tt::Row::PATCH));
    const synth::va::Engine& poly = synth::va::poly_engine();
    CHECK(poly.presetCount == 10);

    App a;
    a.open_table();
    CHECK(a.place(tt::DeviceKind::POLY));
    int at = 0;
    while (a.s.tabletop.rig.device[at].kind != tt::DeviceKind::POLY) ++at;
    a.s.tabletop.cell = at;
    a.a();
    const tt::Device& d = a.s.tabletop.rig.device[at];
    while (a.view().row != tt::Row::PATCH) a.tap(Button::DPAD_UP);
    CHECK(d.instrument < 0);
    a.chord(Button::A, Button::B);             // no patch yet: nothing
    a.chord(Button::A, Button::DPAD_UP);       // not a gesture of PATCH
    CHECK(d.instrument < 0);
    for (int i = 0; i < poly.presetCount + 2; ++i) a.chord(Button::A, Button::DPAD_RIGHT);
    const auto ins = [&]() -> const songcore::Instrument& {
        return a.p().instruments[static_cast<size_t>(d.instrument)];
    };
    CHECK(songcore::va_preset(ins(), poly) == poly.presetCount);   // stops at the last
    for (int i = 0; i < poly.paramCount; ++i)
        CHECK(songcore::va_value(ins(), poly, i) == poly.presets[poly.presetCount - 1].value[i]);
    const Project back = songcore::parse_project(nlohmann::json::parse(a.blob()));
    CHECK(songcore::va_preset(back.instruments[static_cast<size_t>(d.instrument)], poly) == poly.presetCount);

    // The plain sounds: what a RESET of a whole synth gives (ticket #77).
    for (int e = 0; e < synth::va::ENGINES; ++e) {
        const synth::va::Engine& engine = synth::va::engine(e);
        songcore::Instrument     x;
        songcore::va_apply_preset(x, engine, 1);
        tt::plain_sound(x, engine);
        CHECK(songcore::va_preset(x, engine) == 0);
    }
    songcore::Instrument x;
    tt::plain_sound(x, poly);
    CHECK(x.va["POLY"].params.at("SWITCH") == 0x10);
}

// CRATE: eight pads of samples on two tracks.
void test_crate() {
    {
        App a;   // no sounds in the user's folder: a pad says so, and still writes its step
        a.open_table();
        CHECK(a.place(tt::DeviceKind::CRATE));
        a.a();
        a.view().row = tt::Row::STEPS;
        a.a();
        CHECK(a.s.statusMessage == "NO SAMPLE: PICK ONE" && a.s.tabletop.rig.device[3].pads[0] >= 0);
    }
    install_kit();
    App a;
    const std::string empty = a.blob();
    a.open_table();
    CHECK(a.place(tt::DeviceKind::CRATE));
    CHECK(a.s.tabletop.rig.count == 4 && a.music() == empty);
    const tt::Device& d = a.s.tabletop.rig.device[3];
    CHECK(d.kind == tt::DeviceKind::CRATE && d.trackCount == 1 && d.tracks[0] == 1);
    CHECK(a.p().tabletop.devices[3].type == "CRATE" && a.p().tabletop.devices[3].pads.size() == 8);
    a.a();
    CHECK(a.s.tabletop.panel() && a.view().row == tt::Row::STEPS);
    const auto step = [&](int track, int i) { return tt::find_step(a.p(), track, a.view().pattern, i); };
    const auto pad  = [&](int i) -> const songcore::Instrument& { return a.p().instruments[static_cast<size_t>(d.pads[i])]; };
    const auto hit  = [&](int which, int i) {
        a.view().row  = tt::Row::STEPS;
        a.view().pad  = which;
        a.view().step = i;
        a.a();
    };
    hit(0, 0);
    CHECK(d.pads[0] >= 0 && pad(0).name == "CRATE1" && pad(0).instrumentType == InstrumentType::SAMPLER);
    CHECK(pad(0).sampleFilePath && pad(0).sampleFilePath->find("bd_haus.flac") != std::string::npos);
    CHECK(step(1, 0)->instrument == d.pads[0] && step(1, 0)->volume == 0x60 && step(1, 0)->note == (Note{0, 4}));
    hit(4, 0);   // the hat joins the kick on the step
    CHECK(tt::step_plays(*step(1, 0), d.pads[4]) && step(1, 0)->instrument == d.pads[0]);
    hit(4, 0);
    CHECK(!tt::step_plays(*step(1, 0), d.pads[4]) && d.trackCount == 1);
    hit(0, 0);
    CHECK(!songcore::step_has_note(*step(1, 0)));
    for (int i = 0; i < 16; i += 4) hit(0, i);
    a.view().row  = tt::Row::ACCENT;
    a.view().step = 4;
    a.a();
    CHECK(step(1, 4)->volume == 0x7F);
    a.a();
    CHECK(step(1, 4)->volume == 0x60);
    CHECK(audible(a.r.render(a.p())));
    a.r.load(a.r.host.project());

    // The knobs of the pad.
    a.view().pad  = 0;
    a.view().row  = tt::Row::KNOBS;
    a.view().knob = 0;
    a.chord(Button::A, Button::DPAD_RIGHT);
    CHECK(pad(0).root == (Note{11, 3}) && tt::crate_tune(pad(0)) == 1);
    a.chord(Button::A, Button::DPAD_UP);
    a.chord(Button::A, Button::DPAD_UP);
    a.chord(Button::A, Button::DPAD_UP);
    CHECK(tt::crate_tune(pad(0)) == 24);
    a.chord(Button::A, Button::B);
    CHECK(tt::crate_tune(pad(0)) == 0);
    a.view().knob = 1;
    a.chord(Button::A, Button::DPAD_UP);
    CHECK(pad(0).sampleStart == 16);
    a.view().knob = 5;
    a.chord(Button::A, Button::DPAD_RIGHT);
    CHECK(pad(0).sampleFilePath->find("bd_klub.flac") != std::string::npos && pad(0).name == "CRATE1");
    CHECK(tt::crate_label(a.p(), d, 0) == "BD_K");
    a.chord(Button::A, Button::DPAD_UP);   // the folder after Kicks
    CHECK(pad(0).sampleFilePath->find("/Pads/") != std::string::npos);
    a.chord(Button::A, Button::DPAD_DOWN);
    CHECK(pad(0).sampleFilePath->find("/Kicks/") != std::string::npos);
    a.chord(Button::A, Button::B);
    CHECK(pad(0).sampleFilePath->find("bd_haus.flac") != std::string::npos && tt::crate_label(a.p(), d, 0) == "KICK");
    CHECK(a.s.tabletop.open);

    // The file keeps the pads, and a CRATE that comes back finds them.
    const Project back = songcore::parse_project(nlohmann::json::parse(a.blob()));
    CHECK(back.tabletop == a.p().tabletop);
    const int kick = d.pads[0];
    a.tap(Button::B);
    const std::string music = a.music();
    a.chord(Button::A, Button::B);
    CHECK(a.s.tabletop.rig.count == 3 && a.music() == music);
    CHECK(a.place(tt::DeviceKind::CRATE));
    CHECK(a.s.tabletop.rig.device[3].pads[0] == kick && a.s.tabletop.rig.device[3].tracks[0] == 1 && a.music() == music);

    // The desk turns every pad of the track, and LIVE 4 puts CRATE with the drums.
    std::set<int> made;
    for (const int id : a.s.tabletop.rig.device[3].pads)
        if (id >= 0) made.insert(id);
    CHECK(made.size() >= 2 && tt::track_sounds(a.p(), a.s.tabletop.rig.device[3], 1).size() == made.size());
    a.chord(Button::R_SHIFT, Button::DPAD_DOWN);
    a.s.tabletop.strip   = 1;
    a.s.tabletop.deskRow = tt::DeskRow::REV;
    a.chord(Button::A, Button::DPAD_UP);
    for (const int id : made) CHECK(a.p().instruments[static_cast<size_t>(id)].reverbSend == 16);
    CHECK(tt::channel_of(a.p(), a.s.tabletop.rig, 1) == 0);
    std::printf("ok: CRATE loads the kit, writes its pads' notes and keeps them\n");
}

// The sequencers: what their knobs and keys write on the steps of the synth they are cabled to.
void test_sequencers() {
    App a;
    a.open_table();
    CHECK(a.place_seq(tt::SeqKind::QUADKEY));
    const tt::Rig& rig  = a.s.tabletop.rig;
    const tt::Seq& quad = rig.seq[static_cast<int>(tt::SeqKind::QUADKEY)];
    // BOOM takes no MIDI: parts 1 and 2 go to ACID and MONO.
    CHECK(quad.part[0] == 1 && quad.part[1] == 2 && quad.part[2] == -1 && quad.part[3] == -1);
    CHECK(tt::table_count(rig) == 6 && a.s.tabletop.cell == 3);
    CHECK(a.p().tabletop.seqs.size() == 1 && a.p().tabletop.seqs[0].type == "QUADKEY");
    a.s.statusMessage.clear();
    CHECK(!a.place_seq(tt::SeqKind::QUADKEY) && a.s.statusMessage == "ALREADY ON THE TABLE");

    a.open_seq(tt::SeqKind::QUADKEY);
    const int  acid = rig.device[1].tracks[0], mono = rig.device[2].tracks[0];
    const auto at   = [&](int track, int step) -> PhraseStep {
        const PhraseStep* s = tt::find_step(a.p(), track, 0, step);
        return s ? *s : PhraseStep{};
    };
    const auto step = [&](int i) {
        a.seq_view().row = tt::SeqRow::STEPS;
        a.view().step    = i;
    };
    const auto knob = [&](tt::StepKnob k, Button way) {
        a.seq_view().row  = tt::SeqRow::KNOBS;
        a.seq_view().knob = static_cast<int>(k);
        a.s.statusMessage.clear();
        a.chord(Button::A, way);
    };
    step(0);
    a.a();
    CHECK(songcore::step_has_note(at(acid, 0)) && at(acid, 0).instrument == rig.device[1].instrument);
    CHECK(at(acid, 0).volume == songcore::ACID_NEW_NOTE_VOLUME);

    const int note = songcore::note_to_midi(at(acid, 0).note);
    knob(tt::StepKnob::PITCH, Button::DPAD_RIGHT);
    CHECK(songcore::note_to_midi(at(acid, 0).note) == note + 1);
    knob(tt::StepKnob::PITCH, Button::DPAD_UP);
    CHECK(songcore::note_to_midi(at(acid, 0).note) == note + 13);
    knob(tt::StepKnob::PITCH, Button::B);
    CHECK(songcore::note_to_midi(at(acid, 0).note) == tt::kind_def(tt::DeviceKind::ACID).note);

    knob(tt::StepKnob::VEL, Button::DPAD_RIGHT);
    CHECK(at(acid, 0).volume == songcore::ACID_NEW_NOTE_VOLUME + 1);
    knob(tt::StepKnob::VEL, Button::DPAD_UP);
    knob(tt::StepKnob::VEL, Button::DPAD_UP);
    CHECK(at(acid, 0).volume == 0x7F);
    knob(tt::StepKnob::VEL, Button::B);
    CHECK(at(acid, 0).volume == songcore::ACID_NEW_NOTE_VOLUME);

    // GATE: HOLD, then whole steps as an OFF, then parts of a step as KIL. ACID's new note is one step.
    const auto hold = [&] {
        for (int i = 0; i < 8; ++i) knob(tt::StepKnob::GATE, Button::DPAD_UP);
    };
    step(13);
    a.a();
    CHECK(songcore::note_is_off(at(acid, 14).note) && tt::gate_of(a.p(), acid, 0, 13, 16) == 12);
    hold();
    CHECK(tt::gate_of(a.p(), acid, 0, 13, 16) == tt::GATE_HOLD);
    knob(tt::StepKnob::GATE, Button::DPAD_LEFT);
    CHECK(songcore::note_is_off(at(acid, 15).note) && tt::gate_of(a.p(), acid, 0, 13, 16) == 24);
    knob(tt::StepKnob::GATE, Button::DPAD_LEFT);
    CHECK(songcore::note_is_off(at(acid, 14).note) && at(acid, 15).note == songcore::Note::EMPTY());
    knob(tt::StepKnob::GATE, Button::DPAD_LEFT);
    CHECK(at(acid, 14).note == songcore::Note::EMPTY() && at(acid, 13).fx[0].type == songcore::FX_KILL &&
          at(acid, 13).fx[0].value == 11);
    knob(tt::StepKnob::GATE, Button::DPAD_RIGHT);
    CHECK(songcore::note_is_off(at(acid, 14).note) && at(acid, 13).fx[0].type == songcore::FX_NONE);
    knob(tt::StepKnob::GATE, Button::B);
    CHECK(songcore::note_is_off(at(acid, 14).note) && tt::gate_of(a.p(), acid, 0, 13, 16) == 12);
    // The OFF stays before the next note.
    step(0);
    hold();
    knob(tt::StepKnob::GATE, Button::DPAD_LEFT);
    CHECK(songcore::note_is_off(at(acid, 12).note) && songcore::step_has_note(at(acid, 13)));
    knob(tt::StepKnob::GATE, Button::B);

    // SHIFT is LAT; CHANCE is a CHA that stands first, so it gates the note.
    knob(tt::StepKnob::SHIFT, Button::DPAD_RIGHT);
    CHECK(at(acid, 0).fx[0].type == songcore::FX_LAT && at(acid, 0).fx[0].value == 1);
    knob(tt::StepKnob::CHANCE, Button::DPAD_LEFT);
    CHECK(at(acid, 0).fx[0].type == songcore::FX_CHA && at(acid, 0).fx[0].value == 0xEF);
    CHECK(at(acid, 0).fx[1].type == songcore::FX_LAT && at(acid, 0).fx[1].value == 1);
    knob(tt::StepKnob::GATE, Button::DPAD_LEFT);   // the OFF
    for (int i = 0; i < 4; ++i) knob(tt::StepKnob::GATE, Button::DPAD_DOWN);
    CHECK(at(acid, 0).fx[0].type == songcore::FX_CHA && at(acid, 0).fx[2].type == songcore::FX_KILL);
    knob(tt::StepKnob::CHANCE, Button::B);
    CHECK(at(acid, 0).fx[0].type == songcore::FX_NONE && at(acid, 0).fx[1].type == songcore::FX_LAT);
    knob(tt::StepKnob::SHIFT, Button::B);
    knob(tt::StepKnob::GATE, Button::B);
    CHECK(tt::fx_count(at(acid, 0)) == 0);

    // A full step, and one whose first column is taken: nothing is written.
    hold();
    PhraseStep& full = a.p().phrases[static_cast<size_t>(tt::step_phrase(a.p(), acid, 0, 0))].steps[0];
    for (songcore::FxSlot& f : full.fx) f = songcore::FxSlot{songcore::FX_VOLUME, 0x40, false};
    std::string was = a.blob();
    knob(tt::StepKnob::SHIFT, Button::DPAD_RIGHT);
    CHECK(a.blob() == was && a.s.statusMessage == "STEP FULL, NO FREE FX COLUMN");
    knob(tt::StepKnob::CHANCE, Button::DPAD_LEFT);
    CHECK(a.blob() == was && a.s.statusMessage == "FX1 IS TAKEN");
    knob(tt::StepKnob::GATE, Button::DPAD_LEFT);   // HOLD to an OFF needs no column
    CHECK(songcore::note_is_off(at(acid, 12).note));
    hold();
    for (songcore::FxSlot& f : full.fx) f = songcore::FxSlot{};
    full.fx[0] = songcore::FxSlot{songcore::FX_KILL, 3, true};   // switched off: not read, not written over
    CHECK(tt::gate_of(a.p(), acid, 0, 0, 13) == tt::GATE_HOLD);
    was = a.blob();
    knob(tt::StepKnob::CHANCE, Button::DPAD_LEFT);
    CHECK(a.blob() == was && a.s.statusMessage == "FX1 IS TAKEN");
    full.fx[0] = songcore::FxSlot{};

    // A off takes the note with its OFF, its shift and its chance.
    knob(tt::StepKnob::GATE, Button::DPAD_LEFT);
    knob(tt::StepKnob::SHIFT, Button::DPAD_RIGHT);
    knob(tt::StepKnob::CHANCE, Button::DPAD_LEFT);
    step(0);
    a.a();
    CHECK(!songcore::step_has_note(at(acid, 0)) && tt::fx_count(at(acid, 0)) == 0);
    CHECK(at(acid, 12).note == songcore::Note::EMPTY());

    // Part 2 writes MONO's track; part 3 has no cable and writes nothing.
    a.chord(Button::R_SHIFT, Button::DPAD_RIGHT);
    step(2);
    a.a();
    CHECK(songcore::step_has_note(at(mono, 2)) && at(mono, 2).instrument == rig.device[2].instrument);
    a.chord(Button::R_SHIFT, Button::DPAD_RIGHT);
    CHECK(a.seq_view().row == tt::SeqRow::PARTS);
    was = a.blob();
    a.tap(Button::DPAD_DOWN);
    CHECK(a.seq_view().row == tt::SeqRow::PARTS);
    a.s.statusMessage.clear();
    a.a();
    a.chord(Button::A, Button::DPAD_UP);
    CHECK(a.blob() == was && a.s.statusMessage == "NO CABLE ON THIS PART");

    // MIDI: part 3 to ACID. The cable is saved and no note moves.
    a.tap(Button::B);
    a.chord(Button::R_SHIFT, Button::DPAD_RIGHT);
    a.tap(Button::DPAD_RIGHT);
    CHECK(a.s.tabletop.screen == tt::Screen::CABLES && a.s.tabletop.cablePage == 1);
    const std::string music = a.music();
    a.tap(Button::DPAD_DOWN);
    a.tap(Button::DPAD_DOWN);
    a.a();
    CHECK(a.s.tabletop.midiHeld == 2);
    a.a();
    CHECK(quad.part[2] == 1 && a.music() == music);
    CHECK(a.p().tabletop.seqs[0].parts == (std::vector<int>{1, 2, 1, -1}));
    a.chord(Button::A, Button::B);
    CHECK(quad.part[2] == -1 && a.music() == music);
    a.a();
    a.tap(Button::DPAD_DOWN);
    a.a();
    CHECK(quad.part[2] == 2);

    // The file keeps the cables. Taking ACID off pulls its cable and keeps the others on their synths.
    const Project back = songcore::parse_project(nlohmann::json::parse(a.blob()));
    CHECK(back.tabletop == a.p().tabletop);
    const tt::Rig read = tt::layout_rig(back);
    CHECK(read.seq[1].placed && read.seq[1].part[0] == 1 && read.seq[1].part[1] == 2 && read.seq[1].part[2] == 2);
    a.tap(Button::B);
    a.s.tabletop.cell = 1;
    a.chord(Button::A, Button::B);
    CHECK(quad.part[0] == -1 && quad.part[1] == 1 && quad.part[2] == 1 && rig.device[1].kind == tt::DeviceKind::MONO);
    a.s.tabletop.cell = tt::seq_cell(rig, tt::SeqKind::QUADKEY);
    a.chord(Button::A, Button::B);
    CHECK(tt::seq_count(rig) == 0 && a.p().tabletop.seqs.empty() && a.music() == music);
    std::printf("ok: QUADKEY writes pitch, gate, velocity, shift and chance, and its cables are saved\n");
}

// MINIKEY: keys into steps, and the arpeggio.
void test_minikey() {
    App a;
    a.open_table();
    CHECK(a.place_seq(tt::SeqKind::MINIKEY));
    const tt::Rig& rig = a.s.tabletop.rig;
    CHECK(rig.seq[0].part[0] == 1);
    a.open_seq(tt::SeqKind::MINIKEY);
    const int  track = rig.device[1].tracks[0];
    const auto midi  = [&](int step) {
        const PhraseStep* s = tt::find_step(a.p(), track, 0, step);
        return s && songcore::step_has_note(*s) ? songcore::note_to_midi(s->note) : -1;
    };
    const auto key = [&](int k) {
        a.seq_view().row = tt::SeqRow::KEYS;
        a.seq_view().key = k;
        a.a();
    };
    // Stepping: each key goes on the marked step, and the mark moves on.
    a.view().step = 0;
    key(0);
    key(4);
    CHECK(midi(0) == 48 && midi(1) == 52 && a.view().step == 2);
    a.chord(Button::A, Button::DPAD_UP);
    CHECK(a.s.tabletop.octave == 4);
    a.view().step = 1;
    key(4);
    CHECK(midi(1) == 64 && a.view().step == 2);
    a.chord(Button::A, Button::DPAD_DOWN);

    // Arpeggio: the keys held, then WRITE. The notes of step mode are its own: it asks first.
    a.seq_view().row  = tt::SeqRow::KNOBS;
    a.seq_view().knob = 0;
    a.a();
    CHECK(a.s.tabletop.arp);
    std::string was = a.blob();
    a.s.statusMessage.clear();
    key(tt::KEY_WRITE);
    CHECK(a.blob() == was && a.s.statusMessage == "PRESS A KEY FIRST");
    key(0);
    key(4);
    key(7);
    CHECK(a.blob() == was);   // holding keys writes nothing
    CHECK(a.s.tabletop.chord.notes[0] == 48 && a.s.tabletop.chord.notes[2] == 55);
    key(tt::KEY_WRITE);
    CHECK(a.s.confirm.is_open() && a.blob() == was);
    a.tap(Button::B);
    CHECK(!a.s.confirm.is_open() && a.blob() == was && a.s.tabletop.open);
    key(tt::KEY_WRITE);
    a.a();
    CHECK(!a.s.confirm.is_open() && midi(0) == 48 && midi(1) == 52 && midi(2) == 55 && midi(3) == 48);
    CHECK(midi(15) >= 0);
    // The notes take the volume of a new ACID note: no accent.
    CHECK(tt::find_step(a.p(), track, 0, 0)->volume == songcore::ACID_NEW_NOTE_VOLUME);

    // MODE: DOWN.
    a.seq_view().row  = tt::SeqRow::KNOBS;
    a.seq_view().knob = static_cast<int>(tt::MiniKnob::MODE);
    a.chord(Button::A, Button::DPAD_RIGHT);
    key(tt::KEY_WRITE);
    a.a();
    CHECK(midi(0) == 55 && midi(1) == 52 && midi(2) == 48);

    // A shorter pattern gets no step past its end.
    a.seq_view().row = tt::SeqRow::PATTERN;
    a.view().slot    = tt::SLOT_LENGTH;
    for (int i = 0; i < 6; ++i) a.chord(Button::A, Button::DPAD_LEFT);
    CHECK(tt::cell_length(a.p(), track, 0) == 10);
    key(tt::KEY_WRITE);
    a.a();
    CHECK(tt::cell_length(a.p(), track, 0) == 10 && midi(9) >= 0);

    // Another sound or another command on a step: WRITE is refused.
    PhraseStep& own = a.p().phrases[static_cast<size_t>(tt::step_phrase(a.p(), track, 0, 3))].steps[3];
    const PhraseStep keep = own;
    for (const bool command : {true, false}) {
        if (command) own.fx[2] = songcore::FxSlot{songcore::FX_TBL, 1, false};
        else own.instrument = 99;
        was = a.blob();
        a.s.statusMessage.clear();
        key(tt::KEY_WRITE);
        CHECK(!a.s.confirm.is_open() && a.blob() == was);
        CHECK(a.s.statusMessage == (command ? "STEPS HOLD OTHER COMMANDS" : "STEPS HOLD ANOTHER SOUND"));
        own = keep;
    }
    // A HOP on the first row, a pattern of no steps: a key and WRITE do not crash and add none.
    PhraseStep& first = a.p().phrases[static_cast<size_t>(tt::step_phrase(a.p(), track, 0, 0))].steps[0];
    first.fx[2] = songcore::FxSlot{songcore::FX_HOP, 0, false};
    CHECK(tt::cell_length(a.p(), track, 0) == 0);
    key(tt::KEY_WRITE);
    CHECK(a.s.statusMessage == "STEP IS PAST THE END" && !a.s.confirm.is_open());
    a.s.tabletop.arp = false;
    a.view().step    = 0;
    a.view().page    = 0;
    key(7);
    CHECK(midi(0) == 55 && a.view().step == 0);
    first.fx[2]      = songcore::FxSlot{};
    a.s.tabletop.arp = true;

    // A+B on the keys lifts them all.
    a.seq_view().row = tt::SeqRow::KEYS;
    a.chord(Button::A, Button::B);
    CHECK(!songcore::arp_has_notes(a.s.tabletop.chord));
    std::printf("ok: MINIKEY steps keys in, and writes its arpeggio only over its own notes\n");
}

// What the sequencer writes is heard as it says: chance 0 is silent, with a shift on the same step.
void test_sequencer_sound() {
    float peak[2];
    for (int never = 0; never < 2; ++never) {
        App a;
        a.open_table();
        CHECK(a.place_seq(tt::SeqKind::QUADKEY));
        a.open_seq(tt::SeqKind::QUADKEY);
        a.a();   // a note on step 1
        a.seq_view().row  = tt::SeqRow::KNOBS;
        a.seq_view().knob = static_cast<int>(tt::StepKnob::SHIFT);
        a.chord(Button::A, Button::DPAD_RIGHT);
        a.seq_view().knob = static_cast<int>(tt::StepKnob::CHANCE);
        if (never) a.chord(Button::A, Button::DPAD_DOWN);
        a.run(1500);   // what was heard on the way has died away
        a.tap(Button::START);
        peak[never] = a.run(600);
        a.tap(Button::START);
    }
    std::printf("  peak %.4f with chance 100%%, %.4f with 0%%\n", peak[0], peak[1]);
    CHECK(peak[0] > 0.01f && peak[1] < 0.001f);
    std::printf("ok: a chance of 0 is silent\n");
}

// The layout changes no rendered byte.
void test_sound_unchanged(const std::string& path) {
    Rig r;
    const Project song  = r.open(path);
    const std::string plain = r.render(song);
    Project with = song;
    with.tabletop = tt::to_layout(tt::read_rig(song));
    with.tabletop.inputs   = {7, 6, 5, 4, 3, 2, 1, 0};
    with.tabletop.mixer    = "LIVE 4";
    with.tabletop.channels = {0, 1, 2, 3, 0, 1, 2, 3};
    CHECK(songcore::serialize_project(with).find("\"tabletop\"") != std::string::npos);
    CHECK(audible(plain) && r.render(with) == plain);
    std::printf("ok: %s renders the same with a layout (%zu bytes)\n", path.c_str(), plain.size());
}

// The devices a song's table has, and the tracks each gets.
void report_tracks(const std::string& path) {
    App a;
    const Project song = a.r.open(path);
    const tt::Rig rig  = tt::read_rig(song);
    std::printf("table of %s:", path.c_str());
    for (int k = 0; k < rig.count; ++k)
        std::printf(" %s (%d)", tt::kind_def(rig.device[k].kind).name, rig.device[k].trackCount);
    std::printf("\n");
}

// ─── Screens ─────────────────────────────────────────────────────────────────────────────────────

std::string g_shots;
bool        g_time = false;   // --time: each shot prints what a frame of it takes, and writes no file

// The frame as the app draws it, as a PPM file.
void shot(App& a, const std::string& name) {
    if (g_shots.empty()) return;
    for (const Theme& theme : theme_builtins()) {
        if (theme.name != "BLUE" && theme.name != "PHOSPHOR" && theme.name != "AMBER") continue;
        a.s.theme = theme;
        a.s.isPlaying = a.r.host.is_playing();
        for (int t = 0; t < 8; ++t) {
            const songcore::PlaybackPosition at = a.r.host.playheads(t);
            a.s.playheads[t] = {at.songRow, at.chainId, at.chainRow, at.phraseId, at.phraseStep, at.laneCount};
            const songcore::LiveSlot q = a.r.host.live_queue(t);
            a.s.liveQueue[t] = {q.targetRow, q.stop, q.immediate, q.armed()};
        }
        TrackerLayout layout;
        Canvas        canvas;
        if (g_time) {
            if (theme.name != "BLUE") continue;
            layout.draw(canvas, a.s);   // the fonts and caches
            std::vector<double> us;
            for (int i = 0; i < 101; ++i) {
                const auto from = std::chrono::steady_clock::now();
                layout.draw(canvas, a.s);
                us.push_back(std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - from).count());
            }
            std::sort(us.begin(), us.end());
            std::printf("frame %s %.1f\n", name.c_str(), us[50]);
            return;
        }
        layout.draw(canvas, a.s);
        std::ofstream f(g_shots + "/" + name + "-" + theme.name + ".ppm", std::ios::binary);
        f << "P6\n640 480\n255\n";
        for (int i = 0; i < 640 * 480; ++i) {
            const uint32_t p = canvas.pixels()[i];
            const char rgb[3] = {static_cast<char>(p >> 16), static_cast<char>(p >> 8), static_cast<char>(p)};
            f.write(rgb, 3);
        }
    }
}

// A beat on the drum machine, then each screen.
void beat(App& a) {
    for (int i = 0; i < 16; i += 4) a.hit(PAD_BD, i);
    for (int i = 4; i < 16; i += 8) a.hit(PAD_SD, i);
    for (int i = 2; i < 16; i += 2) a.hit(PAD_CH, i);
    a.hit(PAD_CH + 1, 15);   // not with the closed hat: it stops the open one
}

void shots() {
    {   // the chords of a step section
        const Project old = older_song();
        App b(&old);
        b.open();
        b.hit(PAD_BD, 0);
        on(b, tt::Row::STEPS, 0);
        b.s.statusMessage.clear();
        shot(b, "40-step-lines");
        b.s.helpFull = true;
        shot(b, "41-step-help");
        b.s.helpFull = false;
        b.chord(Button::SELECT, Button::B);
        shot(b, "42-wipe-question");
        b.a();
        shot(b, "43-wiped");
    }
    App a;
    a.s.currentScreen = ScreenType::PROJECT;
    a.s.projectCursor = {static_cast<int>(ProjectRow::TABLETOP), 1};
    shot(a, "01-project-row");
    a.open_table();
    shot(a, "17-table-new");
    a.a();
    CHECK(a.s.tabletop.panel());
    shot(a, "02-drum-empty");
    beat(a);
    a.view().pad = PAD_BD;
    a.view().step = 4;
    a.run(400);
    a.tap(Button::START);
    a.run(150);
    shot(a, "03-drum-playing");
    a.view().row = tt::Row::PADS;
    a.view().pad = PAD_CH;
    a.latch(Button::B);
    shot(a, "04-drum-pad-muted");
    a.s.helpFull = true;
    shot(a, "05-drum-help");
    a.s.helpFull = false;

    // Pattern 2 queued while pattern 1 plays, and a pattern of 24 steps, on its second page.
    a.view().row  = tt::Row::PATTERN;
    a.view().slot = 1;
    a.a();
    a.s.blinkPhaseMs = 0;
    shot(a, "06-pattern-queued");
    a.tap(Button::START);
    on_length(a);
    longer8(a);
    longer8(a);
    for (int i = 0; i < 8; ++i) shorter(a);
    a.hit(PAD_BD, 0);
    on_length(a);
    a.chord(Button::B, Button::DPAD_RIGHT);
    shot(a, "07-length-24-page-2");
    a.view().row = tt::Row::STEPS;
    a.view().step = 3;
    shot(a, "08-steps-past-end");
}

// The desk under a playing song.
void return_shots() {
    for (const bool live : {false, true}) {
        App a;
        a.open();
        beat(a);
        if (live) a.place_mixer(tt::MixerKind::LIVE);
        songcore::init_bus(a.p(), 2, songcore::BUS_COMP);
        songcore::init_bus(a.p(), 3, songcore::BUS_CHORUS);
        songcore::init_bus(a.p(), 5, songcore::BUS_MVERB);
        while (a.s.tabletop.screen != tt::Screen::TABLE) a.tap(Button::B);
        a.chord(Button::R_SHIFT, Button::DPAD_DOWN);
        const std::string name = live ? "live" : "desk";
        if (live) {
            shot(a, "90-" + name + "-channels");
            a.s.tabletop.channel = 0;
            a.s.tabletop.liveRow = tt::LiveRow::HI;
            a.a();
            shot(a, "91-" + name + "-eq-switch");
        }
        a.s.tabletop.strip   = tt::STRIP_RETURN;
        a.s.tabletop.deskRow = tt::DeskRow::HI;
        for (int i = 0; i < 6; ++i) a.chord(Button::A, Button::DPAD_LEFT);
        a.a();
        shot(a, "92-" + name + "-returns");
        a.s.helpFull = true;
        shot(a, "93-" + name + "-returns-help");
        a.s.helpFull = false;
        a.s.tabletop.strip   = tt::STRIP_MIX_RETURNS;
        a.s.tabletop.deskRow = tt::DeskRow::FILTER;
        for (int i = 0; i < 3; ++i) a.chord(Button::A, Button::DPAD_DOWN);
        shot(a, "94-" + name + "-mix");
    }
}

// The insert jacks, the shelf and each box, and the input EQ on REV's box screen.
void insert_shots() {
    for (const bool live : {false, true}) {
        App a;
        a.open();
        beat(a);
        if (live) a.place_mixer(tt::MixerKind::LIVE);
        while (a.s.tabletop.screen != tt::Screen::TABLE) a.tap(Button::B);
        a.chord(Button::R_SHIFT, Button::DPAD_DOWN);
        const std::string name = live ? "live" : "desk";
        if (live) {
            a.s.tabletop.channel = 0;
            a.s.tabletop.liveRow = tt::LiveRow::INSERT;
        } else {
            a.s.tabletop.strip   = 0;
            a.s.tabletop.deskRow = tt::DeskRow::INSERT;
        }
        shot(a, "95-" + name + "-jack");
        a.a();
        shot(a, "96-" + name + "-insert-shelf");
        a.a();
        shot(a, "97-" + name + "-comp");
        a.s.helpFull = true;
        shot(a, "98-" + name + "-comp-help");
        a.s.helpFull = false;
        a.tap(Button::B);
        shot(a, "99-" + name + "-jack-full");
        a.s.tabletop.strip   = tt::STRIP_MIX_RETURNS;
        a.s.tabletop.deskRow = tt::DeskRow::INSERT;
        shot(a, "100-" + name + "-mix-jack");
        a.s.tabletop.screen = tt::Screen::BOX;
        a.s.tabletop.rack   = songcore::BUS_REV;
        a.s.tabletop.boxKnob = 2;
        a.chord(Button::A, Button::DPAD_UP);
        shot(a, "101-" + name + "-rev-eq");
    }
}

void desk_shots() {
    App a;
    a.open();
    beat(a);
    a.chord(Button::R_SHIFT, Button::DPAD_RIGHT);
    for (int i = 0; i < 16; i += 2) {
        a.view().note = 33 + (i % 6);
        on(a, tt::Row::STEPS, i);
        a.a();
    }
    a.chord(Button::R_SHIFT, Button::DPAD_DOWN);
    a.s.tabletop.strip   = 3;
    a.s.tabletop.deskRow = tt::DeskRow::REV;
    for (int i = 0; i < 6; ++i) a.chord(Button::A, Button::DPAD_UP);
    a.s.tabletop.strip   = 0;
    a.s.tabletop.deskRow = tt::DeskRow::FADER;
    for (int i = 0; i < 2; ++i) a.chord(Button::A, Button::DPAD_DOWN);
    a.s.tabletop.strip   = 2;
    a.s.tabletop.deskRow = tt::DeskRow::MUTE;
    a.a();
    a.run(400);
    a.tap(Button::START);
    EngineFeed feed;
    for (int i = 0; i < 40; ++i) {
        a.run(1);
        a.s.isPlaying = true;
        feed.poll(*a.r.engine, a.r.host, a.s, static_cast<long long>(a.now += 70));
    }
    a.s.tabletop.strip   = 0;
    a.s.tabletop.deskRow = tt::DeskRow::REV;
    shot(a, "14-desk-shared");
    a.s.tabletop.strip   = 3;
    a.s.tabletop.deskRow = tt::DeskRow::FADER;
    shot(a, "15-desk-fader");
    a.s.helpFull = true;
    shot(a, "16-desk-help");
    a.s.helpFull = false;
    // The knobs turned: the longest values, and a strip whose EQ is the user's own.
    const auto turn = [&](int strip, tt::DeskRow row, Button way, int times) {
        a.s.tabletop.strip   = strip;
        a.s.tabletop.deskRow = row;
        for (int i = 0; i < times; ++i) a.chord(Button::A, way);
    };
    turn(0, tt::DeskRow::TRIM, Button::DPAD_DOWN, 3);
    turn(0, tt::DeskRow::LOW, Button::DPAD_UP, 3);
    turn(0, tt::DeskRow::HI, Button::DPAD_DOWN, 3);
    turn(0, tt::DeskRow::FILTER, Button::DPAD_UP, 3);
    turn(3, tt::DeskRow::MID, Button::DPAD_DOWN, 1);
    turn(3, tt::DeskRow::DEL, Button::DPAD_UP, 4);
    turn(3, tt::DeskRow::PAN, Button::DPAD_DOWN, 4);
    turn(3, tt::DeskRow::FILTER, Button::DPAD_DOWN, 4);
    a.s.statusMessage.clear();
    a.s.tabletop.strip   = 3;
    a.s.tabletop.deskRow = tt::DeskRow::MID;
    shot(a, "18-desk-knobs");
    // ACID's EQ made on INSTRUMENT: the strip shows it, and a turn says why nothing moves.
    const int acid = a.s.tabletop.rig.device[1].instrument;
    a.p().instruments[static_cast<size_t>(acid)].eqSlot = 3;
    a.p().eqPresets[3].bands[1] = songcore::EqBand{EQ_BELL, 0x60, 180, 0xC0};
    turn(3, tt::DeskRow::HI, Button::DPAD_UP, 1);
    shot(a, "19-desk-own-eq");
}

// A bass line on ACID, a few notes on MONO.
void synth_shots() {
    App a;
    a.open();
    a.chord(Button::R_SHIFT, Button::DPAD_RIGHT);
    shot(a, "09-acid-empty");
    const int line[] = {33, 0, 45, 36, 33, 0, 40, 33, 0, 45, 43, 0, 33, 36, 0, 38};
    for (int i = 0; i < 16; ++i) {
        if (line[i] == 0) continue;
        a.view().note = line[i];
        on(a, tt::Row::STEPS, i);
        a.a();
    }
    for (const int i : {6, 12}) {
        on(a, tt::Row::ACCENT, i);
        a.a();
    }
    for (const int i : {3, 10}) {
        on(a, tt::Row::SLIDE, i);
        a.a();
    }
    on(a, tt::Row::STEPS, 5);
    a.chord(Button::A, Button::B);   // an OFF
    a.view().row  = tt::Row::KNOBS;
    a.view().knob = 1;
    a.run(400);
    a.tap(Button::START);
    a.run(150);
    shot(a, "10-acid-knobs-playing");
    a.tap(Button::START);
    on(a, tt::Row::SLIDE, 3);
    shot(a, "11-acid-slide");
    a.chord(Button::R_SHIFT, Button::DPAD_RIGHT);
    for (const int i : {0, 6, 12}) {
        on(a, tt::Row::STEPS, i);
        a.a();
    }
    a.view().row  = tt::Row::KNOBS;
    a.view().knob = 12;
    shot(a, "12-mono-knobs");
    a.s.helpFull = true;
    shot(a, "13-mono-knob-help");
}

// The SOUNDFONT device's instrument starts with the factory SoundFont, when the file is there.
void test_factory_soundfont() {
    const std::string folder = StdFileSystem{g_dir}.soundfonts_directory();
    const std::string file   = folder + "/Factory.sf2";
    for (const bool there : {true, false}) {
        if (there) std::filesystem::copy_file(g_sounds + "/Soundfonts/Factory.sf2", file);
        else std::filesystem::remove(file);
        App a;
        a.open_table();
        CHECK(a.place(tt::DeviceKind::SOUNDFONT));
        a.a();   // its panel
        on(a, tt::Row::STEPS, 0);
        a.a();
        const int slot = a.s.tabletop.rig.device[a.s.tabletop.device].instrument;
        CHECK(slot >= 0);
        const songcore::Instrument& ins = a.p().instruments[static_cast<size_t>(slot)];
        CHECK(ins.instrumentType == InstrumentType::SOUNDFONT && ins.name == "SOUNDFONT");
        CHECK(ins.soundfontPath.has_value() == there);
        if (there) CHECK(*ins.soundfontPath == file);
    }
}

// A full table, the shelf, and the new kinds' panels.
void table_shots() {
    App a;
    a.open();
    beat(a);
    a.chord(Button::R_SHIFT, Button::DPAD_RIGHT);
    for (int i = 0; i < 16; i += 3) {
        on(a, tt::Row::STEPS, i);
        a.a();
    }
    CHECK(a.place(tt::DeviceKind::POLY));
    CHECK(a.place(tt::DeviceKind::SAMPLER));
    a.tap(Button::DPAD_LEFT);
    a.tap(Button::DPAD_LEFT);
    a.run(400);
    a.tap(Button::START);
    a.run(150);
    shot(a, "18-table");
    a.tap(Button::START);
    a.s.helpFull = true;
    shot(a, "19-table-help");
    a.s.helpFull = false;
    a.s.tabletop.cell = tt::table_count(a.s.tabletop.rig) - 1;
    a.a();
    a.tap(Button::DPAD_DOWN);
    shot(a, "20-shelf-synths");
    a.tap(Button::B);
    a.s.tabletop.cell = 4;
    a.a();
    on(a, tt::Row::STEPS, 0);
    a.a();
    a.view().row  = tt::Row::KNOBS;
    a.view().knob = 0;
    shot(a, "21-sampler");
    a.tap(Button::B);
    CHECK(a.place(tt::DeviceKind::MACRO));
    a.a();
    a.view().row  = tt::Row::KNOBS;
    a.view().knob = 2;
    for (int i = 0; i < 1; ++i) a.chord(Button::A, Button::DPAD_RIGHT);
    shot(a, "22-macro");
    a.tap(Button::B);
    a.chord(Button::R_SHIFT, Button::DPAD_RIGHT);
    shot(a, "23-cables");
    for (int i = 0; i < 3; ++i) a.tap(Button::DPAD_DOWN);
    a.a();
    for (int i = 0; i < 4; ++i) a.tap(Button::DPAD_DOWN);
    shot(a, "24-cable-in-hand");
    a.a();
    shot(a, "25-cables-crossed");
    a.chord(Button::R_SHIFT, Button::DPAD_DOWN);
    shot(a, "26-desk-cabled");
}

void live_shots() {
    App a;
    a.open();
    beat(a);
    a.tap(Button::B);
    a.s.tabletop.cell = 1;
    a.a();
    for (int i = 0; i < 16; i += 2) {
        a.view().note = 33 + (i % 6);
        on(a, tt::Row::STEPS, i);
        a.a();
    }
    CHECK(a.place(tt::DeviceKind::POLY));
    a.a();
    on(a, tt::Row::STEPS, 0);
    a.a();
    a.tap(Button::B);
    a.s.tabletop.cell = tt::table_count(a.s.tabletop.rig) - 1;
    a.a();
    while (a.s.tabletop.tab != tt::SHELF_MIXERS) a.tap(Button::DPAD_RIGHT);
    a.tap(Button::DPAD_DOWN);
    shot(a, "30-shelf-mixers");
    a.a();
    shot(a, "31-table-live4");
    a.open_live(1, tt::LiveRow::FILTER);
    for (int i = 0; i < 3; ++i) a.chord(Button::A, Button::DPAD_DOWN);
    a.s.tabletop.channel = 0;
    for (int i = 0; i < 2; ++i) a.chord(Button::A, Button::DPAD_UP);
    a.s.tabletop.liveRow = tt::LiveRow::REV;
    for (int i = 0; i < 4; ++i) a.chord(Button::A, Button::DPAD_UP);
    a.s.tabletop.liveRow = tt::LiveRow::FILTER;
    a.s.tabletop.channel = 1;
    a.run(400);
    a.tap(Button::START);
    a.run(150);
    shot(a, "32-live4");
    a.latch(Button::B);
    a.s.tabletop.channel = tt::LIVE_MIX;
    a.s.tabletop.mixRow  = tt::MixRow::DEPTH;
    for (int i = 0; i < 5; ++i) a.chord(Button::A, Button::DPAD_UP);
    shot(a, "33-live4-mix-bass-muted");
    a.tap(Button::START);
    a.s.helpFull = true;
    shot(a, "34-live4-help");
    a.s.helpFull = false;
    a.tap(Button::B);
    while (a.s.tabletop.screen != tt::Screen::TABLE) a.tap(Button::B);
    a.chord(Button::R_SHIFT, Button::DPAD_RIGHT);
    shot(a, "35-live4-cables");
    for (int i = 0; i < 3; ++i) a.tap(Button::DPAD_DOWN);
    a.a();
    a.tap(Button::DPAD_DOWN);
    shot(a, "36-live4-cable-in-hand");
    a.tap(Button::B);
    // The knobs turned: the longest values, and a group whose EQ is the user's own.
    const auto turn = [&](int channel, tt::LiveRow row, Button way, int times) {
        a.open_live(channel, row);
        for (int i = 0; i < times; ++i) a.chord(Button::A, way);
    };
    turn(0, tt::LiveRow::TRIM, Button::DPAD_DOWN, 3);
    turn(0, tt::LiveRow::LOW, Button::DPAD_UP, 3);
    turn(0, tt::LiveRow::HI, Button::DPAD_DOWN, 3);
    turn(1, tt::LiveRow::DEL, Button::DPAD_UP, 4);
    turn(1, tt::LiveRow::MID, Button::DPAD_DOWN, 1);
    const std::vector<int> synth = tt::channel_instruments(a.p(), a.s.tabletop.rig, 2);
    if (!synth.empty()) {
        a.p().eqPresets[3].bands[1] = songcore::EqBand{EQ_BELL, 0x60, 180, 0xC0};
        a.p().instruments[static_cast<size_t>(synth.front())].eqSlot = 3;
    }
    a.s.statusMessage.clear();
    a.s.tabletop.channel = 1;
    a.s.tabletop.liveRow = tt::LiveRow::MID;
    shot(a, "37-live4-knobs");
}

void record_shots() {
    App a;
    a.open();
    a.hit(PAD_BD, 0);
    a.hit(PAD_BD, 4);
    a.view().row  = tt::Row::PATTERN;
    a.view().slot = tt::SLOT_REC;
    shot(a, "50-rec-off");
    a.a();
    a.tap(Button::START);
    frames(a, 40);
    shot(a, "51-rec-armed-playing");
    a.tap(Button::SELECT);
    shot(a, "52-rec-help");
}

void lane_shots() {
    App a;
    a.open();
    a.chord(Button::R_SHIFT, Button::DPAD_RIGHT);
    for (int i = 0; i < 16; i += 3) {
        on(a, tt::Row::STEPS, i);
        a.a();
    }
    const int track = a.s.tabletop.rig.device[a.s.tabletop.device].tracks[0];
    a.view().row  = tt::Row::KNOBS;
    a.view().knob = 1;
    shot(a, "auto-1-normal");
    a.view().row  = tt::Row::PATTERN;
    a.view().slot = tt::SLOT_OVERDUB;
    shot(a, "auto-2-overdub");
    a.s.tabletop.rec.loop = true;
    a.view().slot = tt::SLOT_REC;
    a.a();
    a.tap(Button::START);
    a.view().row  = tt::Row::KNOBS;
    for (const int step : {2, 7}) {
        run_to(a, track, step);
        a.chord(Button::A, Button::DPAD_UP);
    }
    run_to(a, track, 10);
    shot(a, "auto-3-rec-on");
    a.tap(Button::START);
    a.chord(Button::R_SHIFT, Button::START);
    a.view().row  = tt::Row::AUTO;
    a.view().step = 4;
    shot(a, "auto-4-box");
    a.a();
    a.chord(Button::A, Button::DPAD_UP);
    shot(a, "auto-5-edit-step");
    a.tap(Button::SELECT);
    shot(a, "auto-6-edit-help");
    a.tap(Button::SELECT);
    shot(a, "auto-7-manual");
    a.tap(Button::B);
    a.tap(Button::B);
    a.view().row = tt::Row::LANE;
    a.a();
    a.chord(Button::A, Button::DPAD_UP);
    shot(a, "auto-8-unlocked");
    for (const tt::DeviceKind kind : {tt::DeviceKind::POLY, tt::DeviceKind::SUCKER, tt::DeviceKind::MONO}) {
        App b;
        b.open_table();
        b.s.tabletop.rig = tt::Rig{};
        b.place(kind);
        b.s.tabletop.screen = tt::Screen::DEVICE;
        on(b, tt::Row::STEPS, 0);
        b.a();
        b.view().row = tt::Row::CHORD;
        if (!tt::plays_chords(kind)) b.view().row = tt::Row::LANE;
        shot(b, std::string("auto-9-") + tt::kind_def(kind).name);
    }
}

void defeat_shots() {
    App a;
    a.open();
    a.tap(Button::B);
    a.chord(Button::R_SHIFT, Button::DPAD_LEFT);
    a.s.tabletop.rack = 4;
    a.a();
    for (int i = 0; i < 4; ++i) a.tap(Button::DPAD_DOWN);
    a.a();
    a.a();
    a.chord(Button::A, Button::DPAD_LEFT);   // UNIT I
    shot(a, "midiverb-1");
    a.tap(Button::DPAD_RIGHT);
    a.tap(Button::DPAD_RIGHT);
    a.a();
    shot(a, "midiverb-2-defeat");
}

void orbit_shots() {
    install_kit();
    App a;
    a.open_table();
    a.place_seq(tt::SeqKind::ORBIT);
    a.a();
    shot(a, "70-shelf-orbit");
    while (a.s.tabletop.screen != tt::Screen::TABLE) a.tap(Button::B);
    shot(a, "71-table-orbit");
    a.open_seq(tt::SeqKind::ORBIT);
    shot(a, "72-orbit-empty");
    a.chord(Button::A, Button::DPAD_RIGHT);   // no change of drum: KICK's ring
    a.chord(Button::A, Button::DPAD_LEFT);
    a.tap(Button::DPAD_RIGHT);
    a.chord(Button::A, Button::DPAD_UP);
    a.tap(Button::DPAD_DOWN);
    a.chord(Button::A, Button::DPAD_UP);
    a.tap(Button::DPAD_RIGHT);
    a.chord(Button::A, Button::DPAD_RIGHT);
    a.chord(Button::A, Button::DPAD_RIGHT);
    a.tap(Button::DPAD_LEFT);
    a.tap(Button::DPAD_DOWN);
    for (int i = 0; i < 3; ++i) a.chord(Button::A, Button::DPAD_RIGHT);
    a.tap(Button::START);
    a.run(150);
    shot(a, "73-orbit-playing");
    a.tap(Button::START);
}

void knob_row_shots() {
    App a;
    a.open_table();
    a.place_seq(tt::SeqKind::KNOB_ROW);
    a.open_seq(tt::SeqKind::KNOB_ROW);
    const int up[tt::BLOCK] = {0, 12, 3, 0, 7, -2, 0, 5, 0, 12, 15, 0, 7, 10, 0, 5};
    for (int i = 0; i < tt::BLOCK; ++i) {
        a.view().step = i;
        for (int n = 0; n < up[i]; ++n) a.chord(Button::A, Button::DPAD_RIGHT);
        for (int n = 0; n > up[i]; --n) a.chord(Button::A, Button::DPAD_LEFT);
        if (i % 5 != 3) a.a();
    }
    a.view().step = 2;
    a.tap(Button::START);
    a.run(150);
    shot(a, "80-knobrow");
    a.tap(Button::START);
    while (a.s.tabletop.screen != tt::Screen::TABLE) a.tap(Button::B);
    shot(a, "81-table-knobrow");
}

void box_shots() {
    App a;
    a.open();
    a.hit(PAD_BD, 0);
    a.tap(Button::B);
    a.chord(Button::R_SHIFT, Button::DPAD_LEFT);
    a.s.tabletop.rack = 2;
    a.a();
    a.tap(Button::DPAD_DOWN);
    a.tap(Button::DPAD_DOWN);
    shot(a, "60-shelf-boxes");
    a.a();   // CHORUS
    a.s.tabletop.rack = 3;
    a.a();
    for (int i = 0; i < 5; ++i) a.tap(Button::DPAD_DOWN);
    a.a();   // MVERB
    shot(a, "61-rack");
    a.a();
    shot(a, "62-box-mverb");
    a.tap(Button::DPAD_DOWN);
    a.chord(Button::A, Button::DPAD_UP);
    shot(a, "63-box-send");
}

void patch_shots() {
    App a;
    a.open_table();
    a.place(tt::DeviceKind::POLY);
    int at = 0;
    while (a.s.tabletop.rig.device[at].kind != tt::DeviceKind::POLY) ++at;
    a.s.tabletop.cell = at;
    a.a();
    shot(a, "90-poly-no-patch");
    a.view().row = tt::Row::PATCH;
    for (int i = 0; i < 10; ++i) a.chord(Button::A, Button::DPAD_RIGHT);
    shot(a, "91-poly-patch");
    a.s.helpFull = true;
    shot(a, "92-poly-patch-help");
    a.s.helpFull = false;
    a.view().row = tt::Row::RESET;
    shot(a, "93-poly-reset");
    a.s.helpFull = true;
    shot(a, "94-poly-reset-help");
    a.s.helpFull = false;
    a.a();
    shot(a, "95-poly-reset-ask");
}

void crate_shots() {
    install_kit();
    App a;
    a.open_table();
    a.s.tabletop.cell = tt::table_count(a.s.tabletop.rig) - 1;
    a.a();
    while (a.s.tabletop.tab != 0) a.tap(Button::DPAD_RIGHT);
    a.tap(Button::DPAD_DOWN);
    shot(a, "40-shelf-drums");
    a.a();
    a.a();
    CHECK(a.s.tabletop.panel());
    shot(a, "41-crate-empty");
    const auto hit = [&](int which, int i) {
        a.view().row  = tt::Row::STEPS;
        a.view().pad  = which;
        a.view().step = i;
        a.a();
    };
    for (int i = 0; i < 16; i += 4) hit(0, i);
    for (int i = 4; i < 16; i += 8) hit(2, i);
    for (int i = 2; i < 16; i += 4) hit(4, i);
    hit(5, 14);
    a.view().pad  = 0;
    a.view().row  = tt::Row::ACCENT;
    a.view().step = 8;
    a.a();
    a.view().row = tt::Row::STEPS;
    a.run(400);
    a.tap(Button::START);
    a.run(150);
    shot(a, "42-crate-playing");
    a.tap(Button::START);
    a.view().row  = tt::Row::KNOBS;
    a.view().knob = 0;
    a.chord(Button::A, Button::DPAD_RIGHT);
    shot(a, "43-crate-tune");
    a.view().knob = 5;
    shot(a, "44-crate-sample");
    a.view().knob = 6;
    a.chord(Button::A, Button::DPAD_RIGHT);
    shot(a, "47-crate-kit");
    a.s.helpFull = true;
    shot(a, "48-crate-kit-help");
    a.s.helpFull = false;
    a.view().knob = 5;
    a.s.helpFull = true;
    shot(a, "45-crate-help");
    a.s.helpFull = false;
    a.tap(Button::B);
    shot(a, "46-table-crate");
}

void seq_shots() {
    App a;
    a.open();
    beat(a);
    CHECK(a.place_seq(tt::SeqKind::MINIKEY));   // cabled to ACID
    CHECK(a.place_seq(tt::SeqKind::QUADKEY));   // part 1 to MONO
    shot(a, "27-table-sequencers");
    a.s.tabletop.cell = tt::table_count(a.s.tabletop.rig) - 1;
    a.a();
    while (a.s.tabletop.tab != tt::SHELF_SEQS) a.tap(Button::DPAD_RIGHT);
    shot(a, "28-shelf-sequencers");
    a.tap(Button::B);
    a.chord(Button::R_SHIFT, Button::DPAD_RIGHT);
    a.tap(Button::DPAD_RIGHT);
    a.tap(Button::DPAD_DOWN);
    a.tap(Button::DPAD_DOWN);
    a.a();   // part 2's cable in the hand
    shot(a, "29-midi-cable-in-hand");
    a.a();
    shot(a, "30-midi-cables");
    a.tap(Button::B);

    a.open_seq(tt::SeqKind::QUADKEY);
    const auto knob = [&](tt::StepKnob k, Button way) {
        a.seq_view().row  = tt::SeqRow::KNOBS;
        a.seq_view().knob = static_cast<int>(k);
        a.chord(Button::A, way);
    };
    for (const int i : {0, 3, 6, 8, 11, 14}) {
        a.seq_view().row = tt::SeqRow::STEPS;
        a.view().step    = i;
        a.a();
        for (int n = 0; n < i % 5; ++n) knob(tt::StepKnob::PITCH, Button::DPAD_RIGHT);
        if (i % 2) knob(tt::StepKnob::VEL, Button::DPAD_DOWN);
        if (i == 3 || i == 11) {
            knob(tt::StepKnob::GATE, Button::DPAD_LEFT);
            for (int n = 0; n < 6; ++n) knob(tt::StepKnob::GATE, Button::DPAD_DOWN);
        }
    }
    a.view().step = 6;
    knob(tt::StepKnob::SHIFT, Button::DPAD_RIGHT);
    knob(tt::StepKnob::CHANCE, Button::DPAD_LEFT);
    a.seq_view().knob = static_cast<int>(tt::StepKnob::GATE);
    a.s.statusMessage.clear();
    shot(a, "31-quadkey");
    a.s.helpFull = true;
    shot(a, "32-quadkey-help");
    a.s.helpFull = false;
    a.chord(Button::R_SHIFT, Button::DPAD_LEFT);   // part 4, with no cable
    shot(a, "33-quadkey-no-cable");
    a.tap(Button::B);

    a.open_seq(tt::SeqKind::MINIKEY);
    a.seq_view().row = tt::SeqRow::KEYS;
    a.view().step    = 0;
    for (const int k : {0, 7, 3, 10}) {
        a.seq_view().key = k;
        a.a();
    }
    a.s.statusMessage.clear();
    shot(a, "34-minikey-seq");
    a.seq_view().row  = tt::SeqRow::KNOBS;
    a.seq_view().knob = 0;
    a.a();
    a.s.tabletop.chord.notes = {36, 39, 43, -1, -1, -1, -1, -1};
    a.s.tabletop.octave      = 2;
    a.seq_view().row         = tt::SeqRow::KEYS;
    a.seq_view().key         = tt::KEY_WRITE;
    a.s.statusMessage.clear();
    shot(a, "35-minikey-arp");
    a.a();
    CHECK(a.s.confirm.is_open());
    shot(a, "36-minikey-overwrite");
    a.a();
    shot(a, "37-minikey-written");
}

// The controls of the tabletop-hands work.
void send_shots() {
    App a;
    a.open();
    beat(a);
    a.tap(Button::B);
    a.chord(Button::R_SHIFT, Button::DPAD_DOWN);
    a.s.tabletop.strip   = 0;
    a.s.tabletop.deskRow = tt::DeskRow::SEND;
    shot(a, "60-desk-post");
    a.a();
    a.s.tabletop.strip = 3;
    shot(a, "61-desk-pre");
    a.s.helpFull = true;
    shot(a, "62-desk-send-help");
    a.s.helpFull = false;
    a.tap(Button::B);
    a.place_mixer(tt::MixerKind::LIVE);
    a.open_live(0, tt::LiveRow::SEND);
    shot(a, "63-live-send");
    a.a();
    a.a();
    songcore::set_track_send_post(a.p(), 3, false);
    a.s.tabletop.channel = 1;
    shot(a, "64-live-send-both");
}

void second_shots() {
    App a;
    a.open_table();
    CHECK(a.place(tt::DeviceKind::CRATE));
    a.a();
    for (int i = 0; i < 16; i += 4) {
        a.view().row  = tt::Row::STEPS;
        a.view().pad  = 0;
        a.view().step = i;
        a.a();
    }
    a.view().pad  = 1;
    a.view().step = 4;
    a.a();
    shot(a, "70-crate-second-pad");
    a.s.helpFull = true;
    shot(a, "71-crate-step-help");
    a.s.helpFull = false;
    a.tap(Button::B);
    a.s.statusMessage.clear();
    shot(a, "72-table-two-pads");
    a.chord(Button::R_SHIFT, Button::DPAD_DOWN);
    a.s.tabletop.strip = 7;
    shot(a, "73-desk-two-pads");
    a.tap(Button::B);
    a.chord(Button::R_SHIFT, Button::DPAD_RIGHT);
    shot(a, "74-cables-two-pads");
}

void macro_shots() {
    App a;
    a.open_table();
    CHECK(a.place(tt::DeviceKind::POLY));
    a.a();
    for (int i = 0; i < 16; i += 4) {
        on(a, tt::Row::STEPS, i);
        a.a();
    }
    open_macro(a, 0);
    a.s.statusMessage.clear();
    shot(a, "80-macro-empty");
    add_to_macro(a, knob_named(tt::DeviceKind::POLY, "CUTOFF"));
    add_to_macro(a, knob_named(tt::DeviceKind::POLY, "RESO"));
    set_end(a, 1, 0xE0);
    set_end(a, 2, 0x20);
    a.s.statusMessage.clear();
    shot(a, "81-macro-screen");
    a.s.helpFull = true;
    shot(a, "82-macro-range-help");
    a.s.helpFull = false;
    a.tap(Button::B);
    for (int i = 0; i < 8; ++i) a.chord(Button::A, Button::DPAD_UP);
    a.s.statusMessage.clear();
    shot(a, "83-poly-macro");
    a.s.helpFull = true;
    shot(a, "84-macro-help");
    a.s.helpFull = false;
    a.tap(Button::B);
    a.s.tabletop.device = 1;
    a.s.tabletop.cell   = 1;
    a.a();
    on(a, tt::Row::MACRO, 0);
    a.s.statusMessage.clear();
    shot(a, "85-acid-macro");
}

void chord_shots() {
    App a;
    a.open_table();
    CHECK(a.place(tt::DeviceKind::POLY));
    a.a();
    for (int i = 0; i < 16; i += 4) {
        on(a, tt::Row::STEPS, i);
        a.a();
    }
    on(a, tt::Row::STEPS, 0);
    a.tap(Button::DPAD_UP);
    for (int i = 0; i < 8; ++i) a.chord(Button::A, Button::DPAD_RIGHT);
    a.s.statusMessage.clear();
    shot(a, "65-poly-chord");
    a.s.helpFull = true;
    shot(a, "66-chord-help");
    a.s.helpFull = false;
    a.tap(Button::B);
    a.place_seq(tt::SeqKind::QUADKEY);
    a.s.tabletop.rig.seq[static_cast<int>(tt::SeqKind::QUADKEY)].part[0] = 3;
    a.open_seq(tt::SeqKind::QUADKEY);
    a.s.statusMessage.clear();
    a.seq_view().row = tt::SeqRow::CHORD;
    shot(a, "67-quadkey-chord");
    a.tap(Button::B);
    a.place_seq(tt::SeqKind::KNOB_ROW);
    a.s.tabletop.rig.seq[static_cast<int>(tt::SeqKind::KNOB_ROW)].part[0] = 3;
    a.open_seq(tt::SeqKind::KNOB_ROW);
    a.s.statusMessage.clear();
    a.seq_view().row = tt::SeqRow::CHORD;
    shot(a, "68-knobrow-chord");
    a.tap(Button::B);
    a.s.tabletop.rig.seq[static_cast<int>(tt::SeqKind::QUADKEY)].part[0] = 1;
    a.open_seq(tt::SeqKind::QUADKEY);
    a.s.statusMessage.clear();
    shot(a, "69-quadkey-acid-no-chord");
    a.tap(Button::B);
    a.s.tabletop.cell = 1;
    a.a();
    a.s.statusMessage.clear();
    shot(a, "69-acid-no-chord");
}

// ─── A device keeps its knobs, and RESET (ticket #77) ────────────────────────────────────────────

// The panel of the table's device of `kind`, the cursor on `row`.
void open_kind(App& a, tt::DeviceKind kind, tt::Row row) {
    while (a.s.tabletop.screen != tt::Screen::TABLE) a.tap(Button::B);
    int at = 0;
    while (at < a.s.tabletop.rig.count && a.s.tabletop.rig.device[at].kind != kind) ++at;
    CHECK(at < a.s.tabletop.rig.count);
    a.s.tabletop.cell = a.s.tabletop.device = at;
    a.a();
    CHECK(a.s.tabletop.panel());
    a.view().row  = row;
    a.view().knob = 0;
}
songcore::Instrument& panel_sound(App& a) {
    const tt::Device& d = a.s.tabletop.rig.device[a.s.tabletop.device];
    CHECK(d.instrument >= 0);
    return a.p().instruments[static_cast<size_t>(d.instrument)];
}
int panel_knob(App& a, int i = 0) {
    return tt::knob_at(panel_sound(a), a.s.tabletop.rig.device[a.s.tabletop.device].kind, i).value;
}

void test_device_memory() {
    using tt::DeviceKind;
    int     turned = 0, plain = 0;
    Project saved;
    {
        App a;
        a.open_table();
        CHECK(a.place(DeviceKind::POLY));
        open_kind(a, DeviceKind::POLY, tt::Row::KNOBS);
        CHECK(a.s.tabletop.rig.device[a.s.tabletop.device].instrument < 0);   // no memory: none made
        a.chord(Button::A, Button::DPAD_UP);
        a.chord(Button::A, Button::DPAD_UP);
        turned = panel_knob(a);
        panel_sound(a).reverbSend = 0x40;   // the mixer's
        // Off the table and back on, in this song.
        const int id = panel_sound(a).id;
        a.tap(Button::B);
        a.chord(Button::A, Button::B);
        CHECK(a.place(DeviceKind::POLY));
        open_kind(a, DeviceKind::POLY, tt::Row::KNOBS);
        CHECK(panel_sound(a).id == id && panel_knob(a) == turned && panel_sound(a).reverbSend == 0x40);
        saved = a.p();
        a.close();
    }
    {   // another song, after a restart: the knobs are back, the mixer's strip is not
        App a(nullptr, /*keep=*/true);
        a.open_table();
        CHECK(a.place(DeviceKind::POLY));
        open_kind(a, DeviceKind::POLY, tt::Row::KNOBS);
        CHECK(panel_knob(a) == turned && panel_sound(a).reverbSend == 0);
        plain = tt::knob_at(songcore::Instrument(), DeviceKind::POLY, 0).def;
        CHECK(turned != plain);
        // RESET: up from the knobs to PATCH, right to RESET; B keeps, A resets.
        a.view().row = tt::Row::PATTERN;
        a.tap(Button::DPAD_UP);
        CHECK(a.view().row == tt::Row::PATCH);
        a.tap(Button::DPAD_RIGHT);
        CHECK(a.view().row == tt::Row::RESET);
        a.a();
        CHECK(a.s.confirm.is_open());
        a.tap(Button::B);
        CHECK(!a.s.confirm.is_open() && panel_knob(a) == turned);
        a.a();
        a.a();
        songcore::Instrument want = panel_sound(a);
        tt::plain_sound(want, *tt::engine_of(DeviceKind::POLY));
        CHECK(!a.s.confirm.is_open() && panel_knob(a) != turned);
        CHECK(songcore::va_value(panel_sound(a), synth::va::poly_engine(), 0) ==
              songcore::va_value(want, synth::va::poly_engine(), 0));
        plain = panel_knob(a);
        a.tap(Button::DPAD_DOWN);
        CHECK(a.view().row == tt::Row::PATTERN);
        a.close();
    }
    {   // the reset is what it keeps
        App a(nullptr, /*keep=*/true);
        a.open_table();
        CHECK(a.place(DeviceKind::POLY));
        open_kind(a, DeviceKind::POLY, tt::Row::KNOBS);
        CHECK(panel_knob(a) == plain);
        a.chord(Button::A, Button::DPAD_DOWN);
        a.close();
    }
    {   // a saved song keeps its sound, whatever the memory holds
        App a(&saved, /*keep=*/true);
        const std::string before = a.blob();
        a.open_table();
        open_kind(a, DeviceKind::POLY, tt::Row::KNOBS);
        CHECK(panel_knob(a) == turned && a.blob() == before);
        a.close();
        CHECK(a.blob() == before);
    }
    // A macro knob and the knob it moves come along; BOOM and ACID of a new table too.
    int drum = 0;
    {
        App a;
        a.open_table();
        open_kind(a, DeviceKind::ACID, tt::Row::MACRO);
        a.a();
        a.tap(Button::DPAD_DOWN);
        a.a();
        a.tap(Button::B);
        a.chord(Button::A, Button::DPAD_UP);
        CHECK(a.s.tabletop.rig.device[a.s.tabletop.device].macro[0].count == 1);
        open_kind(a, DeviceKind::DRUM, tt::Row::KNOBS);
        a.chord(Button::A, Button::DPAD_DOWN);
        drum = panel_sound(a).drum.level[tt::PAD_VOICE[a.view().pad]];
        a.close();
    }
    {
        App a(nullptr, /*keep=*/true);
        a.open_table();
        open_kind(a, DeviceKind::ACID, tt::Row::MACRO);
        const tt::Device& d = a.s.tabletop.rig.device[a.s.tabletop.device];
        CHECK(d.macro[0].count == 1 && d.macro[0].value == 16);
        open_kind(a, DeviceKind::DRUM, tt::Row::KNOBS);
        CHECK(panel_sound(a).drum.level[tt::PAD_VOICE[a.view().pad]] == drum);
        // RESET on BOOM stands on the title line, above the patterns.
        a.view().row = tt::Row::PATTERN;
        a.tap(Button::DPAD_UP);
        CHECK(a.view().row == tt::Row::RESET);
        a.a();
        a.a();
        CHECK(panel_sound(a).drum == synth::drums::Patch{});
        a.close();
    }
    // CRATE: a pad's sample and TUNE.
    install_kit();
    std::string sample;
    {
        App a;
        a.open_table();
        CHECK(a.place(DeviceKind::CRATE));
        open_kind(a, DeviceKind::CRATE, tt::Row::KNOBS);
        a.chord(Button::A, Button::DPAD_RIGHT);   // TUNE
        a.view().knob = static_cast<int>(tt::CrateKnob::SAMPLE);
        a.chord(Button::A, Button::DPAD_RIGHT);
        const int id = a.s.tabletop.rig.device[a.s.tabletop.device].pads[a.view().pad];
        sample = *a.p().instruments[static_cast<size_t>(id)].sampleFilePath;
        a.close();
    }
    {
        App a(nullptr, /*keep=*/true);
        a.open_table();
        CHECK(a.place(DeviceKind::CRATE));
        open_kind(a, DeviceKind::CRATE, tt::Row::KNOBS);
        const int id = a.s.tabletop.rig.device[a.s.tabletop.device].pads[a.view().pad];
        CHECK(id >= 0);
        const songcore::Instrument& pad = a.p().instruments[static_cast<size_t>(id)];
        CHECK(tt::crate_tune(pad) == 1 && pad.sampleFilePath && *pad.sampleFilePath == sample);
        a.view().row = tt::Row::RESET;
        a.a();
        a.a();
        CHECK(tt::crate_tune(pad) == 0 && *pad.sampleFilePath == sample);
        a.close();
    }
    std::printf("ok: a device keeps its knobs in a new song, RESET is the plain sound, a saved song is left\n");
}

// RESET of each kind: the mixer's strip stays, what the synth plays does too.
void test_reset_sound() {
    for (int k = 0; k < tt::KIND_COUNT; ++k) {
        const auto           kind = static_cast<tt::DeviceKind>(k);
        songcore::Instrument ins(3);
        ins.instrumentType = tt::kind_def(kind).type;
        const std::string fresh = songcore::serialize_instrument_preset({1, ins, std::nullopt});
        for (int i = 0; kind != tt::DeviceKind::CRATE && i < tt::knob_count(kind); ++i)
            tt::set_knob(ins, kind, i, 1);
        ins.volume = 0x11; ins.pan = 0x22; ins.reverbSend = 0x33; ins.delaySend = 0x44;
        ins.sampleFilePath = "a.wav";
        ins.drive = 0x55;
        tt::reset_sound(ins, kind);
        CHECK(ins.volume == 0x11 && ins.pan == 0x22 && ins.reverbSend == 0x33 && ins.delaySend == 0x44);
        CHECK(ins.sampleFilePath == "a.wav");
        if (kind == tt::DeviceKind::CRATE) continue;
        CHECK(ins.drive == 0);
        ins.volume = 0xFF; ins.pan = 0x80; ins.reverbSend = 0; ins.delaySend = 0;
        ins.sampleFilePath.reset();
        songcore::Instrument plain(3);
        plain.instrumentType = ins.instrumentType;
        if (const synth::va::Engine* e = tt::engine_of(kind)) tt::plain_sound(plain, *e);
        CHECK(songcore::serialize_instrument_preset({1, ins, std::nullopt}) ==
              songcore::serialize_instrument_preset({1, plain, std::nullopt}));
    }
    std::printf("ok: RESET is plain for every kind and leaves the mixer's strip\n");
}

// ─── SWING and the tempo's place ─────────────────────────────────────────────────────────────────

void swing_slot_on(App& a, bool seq) {
    if (seq) a.seq_view().row = tt::SeqRow::PATTERN;
    else a.view().row = tt::Row::PATTERN;
    a.view().slot = tt::SLOT_SWING;
}

int swing_now(App& a) { return tt::device_swing(a.p(), a.s.tabletop.rig.device[a.s.tabletop.device], a.view().pattern); }

// The blocks the drum's track spends on step `step`.
int blocks_on(App& a, int track, int step) {
    run_to(a, track, step);
    int n = 0;
    while (a.r.host.playheads(track).phraseStep == step && n < 2000) {
        frames(a, 1);
        ++n;
    }
    return n;
}

void test_swing() {
    App a;
    a.open();
    a.hit(PAD_BD, 0);
    const int track = tt::drum_track(a.drum(), tt::PAD_VOICE[PAD_BD]);
    // A second pattern with a hit, before any swing.
    a.view().pattern = 1;
    a.hit(PAD_BD, 0);
    a.view().pattern = 0;
    CHECK(tt::swing_groove_at(a.p(), track, 0) < 0 && swing_now(a) == 0);

    swing_slot_on(a, false);
    a.chord(Button::A, Button::DPAD_LEFT);   // 50 is the least: nothing is written
    CHECK(tt::swing_groove_at(a.p(), track, 0) < 0);
    a.chord(Button::A, Button::DPAD_RIGHT);
    CHECK(tt::SWING_PERCENT[swing_now(a)] == 54);
    for (int i = 0; i < 10; ++i) a.chord(Button::A, Button::DPAD_RIGHT);
    CHECK(tt::SWING_PERCENT[swing_now(a)] == 75);
    const int slot = tt::swing_groove_at(a.p(), track, 0);
    CHECK(slot > 0 && tt::swing_groove_at(a.p(), track, 1) == slot);
    CHECK((songcore::groove_active_steps(a.p().grooves[static_cast<size_t>(slot)]) == std::vector<int>{18, 6}));
    CHECK(tt::swing_groove_at(a.p(), track, 2) < 0);   // an empty pattern stays empty
    shot(a, "80-swing-75");
    a.s.helpFull = true;
    shot(a, "81-swing-help");
    a.s.helpFull = false;

    // A pattern made later swings too.
    a.view().pattern = 4;
    a.hit(PAD_BD, 0);
    CHECK(tt::swing_groove_at(a.p(), track, 4) == slot);
    a.view().pattern = 0;

    // Played: the first 16th lasts three times the second.
    a.tap(Button::START);
    const int odd = blocks_on(a, track, 2), even = blocks_on(a, track, 3);
    CHECK(even > 0 && odd >= 2 * even + even / 2 && odd <= 3 * even + even / 2);
    a.tap(Button::START);

    // A chance on step 1 still has its column.
    PhraseStep st = *tt::find_step(a.p(), track, 0, 0);
    CHECK(tt::set_chance(st, 7) && tt::chance_of(st) == 7 && tt::fx_at(st, songcore::FX_GRV) >= 0);

    swing_slot_on(a, false);
    a.chord(Button::A, Button::B);
    CHECK(swing_now(a) == 0 && tt::swing_groove_at(a.p(), track, 1) >= 0);

    // Step 1 with three commands: nothing changes.
    PhraseStep* full = tt::make_step(a.p(), track, 1, 0);
    for (FxSlot& f : full->fx) f = FxSlot{songcore::FX_CHA, 0xFF, false};
    const std::string before = a.blob();
    a.s.statusMessage.clear();
    a.chord(Button::A, Button::DPAD_RIGHT);
    CHECK(a.blob() == before && a.s.statusMessage == "STEP 1 FULL, NO FREE FX COLUMN");

    // Every kind of device has it, on its own panel.
    for (int k = 0; k < tt::KIND_COUNT; ++k) {
        const tt::DeviceKind kind = static_cast<tt::DeviceKind>(k);
        App b;
        b.open_table();
        if (!tt::is_drum(kind) || kind != tt::DeviceKind::DRUM) {
            bool there = false;
            for (int i = 0; i < b.s.tabletop.rig.count; ++i) there = there || b.s.tabletop.rig.device[i].kind == kind;
            if (!there) CHECK(b.place(kind));
        }
        while (b.s.tabletop.screen != tt::Screen::TABLE) b.tap(Button::B);
        int at = 0;
        while (b.s.tabletop.rig.device[at].kind != kind) ++at;
        b.s.tabletop.cell = b.s.tabletop.device = at;
        b.a();
        swing_slot_on(b, false);
        b.chord(Button::A, Button::DPAD_RIGHT);
        CHECK(swing_now(b) == 1);
        CHECK(tt::swing_groove_at(b.p(), b.s.tabletop.rig.device[at].tracks[0], 0) > 0);
    }

    // And every sequencer, for the device its cable goes to.
    for (const tt::SeqKind kind : {tt::SeqKind::MINIKEY, tt::SeqKind::QUADKEY, tt::SeqKind::ORBIT,
                                   tt::SeqKind::KNOB_ROW}) {
        App b;
        b.open_table();
        CHECK(b.place_seq(kind));
        b.open_seq(kind);
        swing_slot_on(b, true);
        b.chord(Button::A, Button::DPAD_RIGHT);
        CHECK(swing_now(b) == 1);
        b.chord(Button::A, Button::B);
        CHECK(swing_now(b) == 0);
    }

    // The arpeggio writes beside the swing and keeps it.
    App m;
    m.open_table();
    CHECK(m.place_seq(tt::SeqKind::MINIKEY));
    m.open_seq(tt::SeqKind::MINIKEY);
    swing_slot_on(m, true);
    m.chord(Button::A, Button::DPAD_RIGHT);
    const int acid = m.s.tabletop.rig.device[m.s.tabletop.device].tracks[0];
    const int grv  = tt::swing_groove_at(m.p(), acid, 0);
    m.s.tabletop.arp            = true;
    m.s.tabletop.chord.notes[0] = 48;
    m.seq_view().row            = tt::SeqRow::KEYS;
    m.seq_view().key            = tt::KEY_WRITE;
    m.a();
    CHECK(songcore::step_has_note(*tt::find_step(m.p(), acid, 0, 0)));
    CHECK(tt::swing_groove_at(m.p(), acid, 0) == grv);
}

// The tempo is drawn on a sequencer's screen and on no other screen of the table.
void test_tempo_place() {
    App a;
    a.open_table();
    CHECK(a.place_seq(tt::SeqKind::QUADKEY));
    const auto differs = [&] {
        static TrackerLayout layout;
        Canvas one, two;
        a.p().tempo = 111;
        layout.draw(one, a.s);
        a.p().tempo = 188;
        layout.draw(two, a.s);
        return std::memcmp(one.pixels(), two.pixels(), 640 * 480 * sizeof(uint32_t)) != 0;
    };
    // The tracker's right bar has the BPM on every screen.
    for (const tt::Screen screen : {tt::Screen::TABLE, tt::Screen::SHELF, tt::Screen::DEVICE, tt::Screen::DESK,
                                    tt::Screen::CABLES, tt::Screen::RACK, tt::Screen::BOX, tt::Screen::MACRO,
                                    tt::Screen::SEQ}) {
        a.s.tabletop.screen = screen;
        a.s.tabletop.device = screen == tt::Screen::MACRO ? 1 : 0;
        a.s.tabletop.seq    = static_cast<int>(tt::SeqKind::QUADKEY);
        CHECK(differs());
    }
}

// The letters of the map, and R+D-PAD by them: to PROJECT and SETTINGS and back to what was left.
void test_map() {
    App a;
    a.open_table();
    tt::State& t = a.s.tabletop;
    const auto at = [&](const MapLetters& m, int row, int col) { return m.cell[row][col]; };
    const auto here = [&] {
        const MapLetters m = tabletop_map(a.s);
        return at(m, m.row, m.col);
    };
    MapLetters m = tabletop_map(a.s);
    CHECK(here() == "T" && at(m, 0, 2) == "S" && at(m, 1, 2) == "P" && at(m, 3, 2) == "V");
    CHECK(at(m, 2, 1) == "X" && at(m, 2, 3) == "C");

    // The table to PROJECT, to SETTINGS, and back, with the cursor where it was.
    a.tap(Button::DPAD_RIGHT);
    const int cell = t.cell;
    CHECK(cell == 1);
    a.chord(Button::R_SHIFT, Button::DPAD_UP);
    CHECK(!t.open && t.away && a.s.currentScreen == ScreenType::PROJECT);
    CHECK(here() == "P");
    a.chord(Button::R_SHIFT, Button::DPAD_LEFT);   // nothing beside it
    a.chord(Button::R_SHIFT, Button::DPAD_RIGHT);
    CHECK(a.s.currentScreen == ScreenType::PROJECT);
    a.chord(Button::R_SHIFT, Button::DPAD_UP);
    CHECK(a.s.currentScreen == ScreenType::SETTINGS);
    a.chord(Button::R_SHIFT, Button::DPAD_UP);     // the top
    CHECK(a.s.currentScreen == ScreenType::SETTINGS);
    a.chord(Button::R_SHIFT, Button::DPAD_DOWN);
    CHECK(a.s.currentScreen == ScreenType::PROJECT);
    a.chord(Button::R_SHIFT, Button::DPAD_DOWN);
    CHECK(t.open && !t.away && t.screen == tt::Screen::TABLE && t.cell == cell);

    // From the cables and the boxes too.
    for (const Button side : {Button::DPAD_RIGHT, Button::DPAD_LEFT}) {
        a.chord(Button::R_SHIFT, side);
        const tt::Screen was = t.screen;
        CHECK(was != tt::Screen::TABLE && here() == (was == tt::Screen::CABLES ? "C" : "X"));
        a.chord(Button::R_SHIFT, Button::DPAD_UP);
        a.chord(Button::R_SHIFT, Button::DPAD_DOWN);
        CHECK(t.open && t.screen == was);
        a.tap(Button::B);
    }

    // SONG's LIVE mode goes back to what it was, also after the trip.
    a.chord(Button::R_SHIFT, Button::DPAD_UP);
    a.chord(Button::R_SHIFT, Button::DPAD_DOWN);
    a.close();
    CHECK(!t.away && !a.r.host.live_mode());
    a.chord(Button::R_SHIFT, Button::DPAD_UP);   // not from TABLETOP: the tracker's own PROJECT
    CHECK(a.s.currentScreen == ScreenType::PROJECT);

    // A device: its letter among the others, the table above, the mixer below.
    a.open_table();
    CHECK(a.place(tt::DeviceKind::ACID));
    CHECK(a.place(tt::DeviceKind::MONO));
    t.screen = tt::Screen::DEVICE;
    t.device = 1;
    m        = tabletop_map(a.s);
    CHECK(here() == "A" && at(m, 2, 0) == "B" && at(m, 2, 2) == "M" && at(m, 1, 1) == "T" && at(m, 3, 1) == "V");
    a.chord(Button::R_SHIFT, Button::DPAD_RIGHT);
    CHECK(here() == "M");
    a.chord(Button::R_SHIFT, Button::DPAD_DOWN);
    m = tabletop_map(a.s);
    CHECK(here() == "V" && at(m, 1, m.col) == "M");
    a.chord(Button::R_SHIFT, Button::DPAD_UP);
    CHECK(here() == "M");
}

// SETTINGS on the condition of the synths, and each page of the manual.
void manual_and_condition_shots() {
    App a;
    a.s.currentScreen  = ScreenType::SETTINGS;
    a.s.settingsCursor = {static_cast<int>(SettingsRow::AGE_ACID), 1};
    shot(a, "settings-condition");
    a.open();
    shot(a, "table-before-manual");
    // An EQ knob turned on every return and MIX: each strip has a preset of the mixer's shape.
    for (int bus = 2; bus < songcore::BUS_COUNT; ++bus) songcore::init_bus(a.p(), bus, songcore::BUS_COMP);
    for (int slot = 1; slot <= songcore::BUS_COUNT + 1; ++slot) {
        songcore::EqPreset& eq = a.p().eqPresets[static_cast<size_t>(slot)];
        for (int b = 0; b < tt::EQ_BANDS; ++b)
            eq.bands[static_cast<size_t>(b)] = songcore::EqBand{tt::EQ_SHAPE[b], tt::EQ_FREQS[b][0], 150, tt::EQ_Q};
    }
    for (int bus = 0; bus < songcore::BUS_COUNT; ++bus) a.p().fxSlots[static_cast<size_t>(bus)].eqSlot = bus + 1;
    a.p().masterEqSlot = songcore::BUS_COUNT + 1;
    a.s.tabletop.screen  = tt::Screen::DESK;
    a.s.tabletop.strip   = tt::STRIP_RETURN;
    a.s.tabletop.deskRow = tt::DeskRow::FADER;
    shot(a, "eq-all-returns");
    for (int page = 0; page < pt::tabletop::PAGES; ++page) {
        a.s.tabletop.manual = page;
        shot(a, "manual-" + std::to_string(page));
    }
}

}  // namespace


// BOOM's AC column and knobs through the buttons, into the song and back.
void boom_accent_and_knobs() {
    App a;
    a.open();
    tt::DeviceView& v = a.view();
    const auto step4 = [&]() -> const PhraseStep* {
        return tt::find_step(a.p(), a.drum().tracks[0], a.view().pattern, 4);
    };
    // AC first, the drum later, as on the TR-808.
    v.row  = tt::Row::PADS;
    a.tap(Button::DPAD_LEFT);   // from BD to AC
    CHECK(v.ac);
    a.tap(Button::DPAD_DOWN);
    v.step = 4;
    a.a();
    CHECK(step4() && songcore::drum_step_accent(*step4(), a.drum().instrument) && !songcore::step_has_note(*step4()));
    a.tap(Button::DPAD_UP);
    a.tap(Button::DPAD_RIGHT);
    a.tap(Button::DPAD_DOWN);
    a.a();
    CHECK(step4()->volume == songcore::BOOM_ACCENT_VOLUME && songcore::step_has_note(*step4()));
    // UP, UP: the pads, the bottom knob of BD (DECAY). A turn each on it and on ACCENT LEVEL.
    a.tap(Button::DPAD_UP);
    a.tap(Button::DPAD_UP);
    CHECK(v.row == tt::Row::KNOBS && v.knob == 2);
    a.chord(Button::A, Button::DPAD_RIGHT);
    shot(a, "boom-knob");
    a.tap(Button::DPAD_LEFT);
    CHECK(v.ac && v.knob == 0);
    a.chord(Button::A, Button::DPAD_DOWN);
    shot(a, "boom-accent-level");
    a.tap(Button::DPAD_DOWN);
    a.tap(Button::DPAD_DOWN);
    shot(a, "boom-accent-steps");
    // A tom's switch thrown, on a copy of the view: the screen with the second sound's name lit.
    v.row = tt::Row::KNOBS;
    v.ac  = false;
    v.pad = 7;
    v.knob = 2;
    if (!g_shots.empty()) {
        a.chord(Button::A, Button::DPAD_RIGHT);
        shot(a, "boom-switch");
        a.chord(Button::A, Button::DPAD_LEFT);
    }
    v.ac = true;
    v.row = tt::Row::STEPS;
    const int id = a.drum().instrument;
    const drums::Patch patch = a.p().instruments[static_cast<size_t>(id)].drum;
    CHECK(patch.knob[drums::BD][1] == 3 && patch.accent == 0x70);

    Rig back;
    back.load(a.p());
    CHECK(back.host.project().instruments[static_cast<size_t>(id)].drum == patch);
    // A case slider takes a knob (R held), also before the first turn has made the instrument.
    for (const bool ac : {false, true}) {
        App b;
        b.open();
        b.view().row  = tt::Row::KNOBS;
        b.view().ac   = ac;
        b.view().knob = 0;
        b.event(Button::R_SHIFT, true);
        b.d->slider_move(0, 100);
        b.event(Button::R_SHIFT, false);
        const songcore::SliderMap m = b.p().sliders[0];
        CHECK(m.kind == songcore::SliderKind::DRUM && m.a == b.drum().instrument && m.b == (ac ? 0 : 1));
        for (const int pos : {0, 4095}) {   // across the knob: it takes hold, then turns it
            b.d->slider_move(0, pos);
        }
        const drums::Patch& turned = b.p().instruments[static_cast<size_t>(m.a)].drum;
        CHECK((ac ? turned.accent : turned.level[drums::BD]) == 0xFF);
    }
    std::printf("ok: BOOM: the accent track and the knobs, by the buttons, saved in the song\n");
}

// CLK stands after REC on QUADKEY, CRATE and SAMPLER, and nowhere else.
void test_click() {
    App a;
    a.open();
    // BOOM: eleven places on the row, REC the last.
    a.view().row  = tt::Row::PATTERN;
    a.view().slot = tt::SLOT_REC;
    a.tap(Button::DPAD_RIGHT);
    CHECK(!a.s.tabletop.has_click() && a.view().slot == 0);

    a.s.tabletop.rig.seq[static_cast<int>(tt::SeqKind::QUADKEY)] = tt::Seq{true, {0, -1, -1, -1}};
    a.s.tabletop.rig.seq[static_cast<int>(tt::SeqKind::MINIKEY)] = tt::Seq{true, {0, -1, -1, -1}};
    a.open_seq(tt::SeqKind::MINIKEY);
    CHECK(!a.s.tabletop.has_click());
    a.tap(Button::B);
    a.open_seq(tt::SeqKind::QUADKEY);
    CHECK(a.s.tabletop.has_click());
    a.seq_view().row = tt::SeqRow::PATTERN;
    a.view().slot    = tt::SLOT_REC;
    a.tap(Button::DPAD_RIGHT);
    CHECK(a.view().slot == tt::SLOT_CLICK);
    a.a();
    CHECK(a.s.settings.metronomeEnabled);
    CHECK(a.s.statusMessage == "CLICK ON, LEVEL 80");
    // Back on the table, then on a panel with no CLK: the cursor is on REC.
    a.tap(Button::B);
    a.s.tabletop.cell = 0;
    a.a();
    CHECK(a.s.tabletop.panel() && a.view().slot == tt::SLOT_REC);
    CHECK(a.s.settings.metronomeEnabled);
}

void click_shots() {
    for (const tt::DeviceKind kind : {tt::DeviceKind::CRATE, tt::DeviceKind::SAMPLER}) {
        App a;
        a.open_table();
        a.s.tabletop.rig       = tt::Rig{};
        a.s.tabletop.rig.count = 1;
        a.s.tabletop.rig.device[0].kind = kind;
        a.s.tabletop.rig.device[0].tracks[0] = 0;
        a.s.tabletop.rig.device[0].trackCount = 1;
        a.s.tabletop.view[0] = tt::fresh_view(kind, 0);
        a.s.tabletop.cell = 0;
        a.a();
        a.view().row  = tt::Row::PATTERN;
        a.view().slot = tt::SLOT_CLICK;
        a.a();
        shot(a, kind == tt::DeviceKind::CRATE ? "90-crate-click" : "91-sampler-click");
    }
    App a;
    a.open();
    a.s.tabletop.rig.seq[static_cast<int>(tt::SeqKind::QUADKEY)] = tt::Seq{true, {0, -1, -1, -1}};
    a.open_seq(tt::SeqKind::QUADKEY);
    a.seq_view().row = tt::SeqRow::PATTERN;
    a.view().slot    = tt::SLOT_CLICK;
    shot(a, "92-quadkey-click-off");
    a.a();
    a.s.helpFull = true;
    a.s.statusMessage.clear();
    shot(a, "93-click-help");
}

int main(int argc, char** argv) {
    if (argc > 2 && std::strcmp(argv[1], "--time") == 0) g_time = true;
    if (argc > 2 && (g_time || std::strcmp(argv[1], "--shots") == 0)) {
        g_shots = argv[2];
        argv += 2;
        argc -= 2;
    }
    if (argc < 2) {
        std::fprintf(stderr, "usage: tabletop_test <sounds dir> [song.ptp]...\n");
        return 2;
    }
    g_sounds = argv[1];
    g_dir    = (std::filesystem::temp_directory_path() / "pt_tabletop_test").string();
    std::filesystem::remove_all(g_dir);
    std::filesystem::create_directories(g_dir);
    test_checker();
    test_new_song();
    test_new_song_sounds();
    boom_accent_and_knobs();
    test_groups();
    test_refusals();
    test_playing();
    test_length();
    test_queue();
    test_length_live();
    test_wipe_copy();
    test_copy_lanes();
    test_synth();
    test_desk();
    test_strip_sounds();
    test_chords();
    test_strip_guards();
    test_strip_groups();
    test_return_strips();
    test_strip_random();
    test_table();
    test_every_kind();
    test_factory_soundfont();
    test_layout();
    test_live();
    test_crate();
    test_kits();
    test_patches();
    test_device_memory();
    test_reset_sound();
    test_record_step();
    test_record_live();
    test_record_midi();
    test_record_song();
    test_lane_render();
    test_lane_record();
    test_lane_buttons();
    test_lane_step_sound();
    test_boxes();
    test_effects_defeat();
    test_send_switch();
    test_second_sounds();
    test_macros();
    test_orbit();
    test_knob_row();
    test_rests();
    test_sequencers();
    test_minikey();
    test_sequencer_sound();
    test_swing();
    test_click();
    test_tempo_place();
    test_map();
    for (int i = 2; i < argc; ++i) test_sound_unchanged(argv[i]);
    for (int i = 2; i < argc; ++i) report_tracks(argv[i]);
    test_only_shown(std::vector<std::string>(argv + 2, argv + argc));
    if (!g_shots.empty()) {
        manual_and_condition_shots();
        shots();
        synth_shots();
        desk_shots();
        return_shots();
        insert_shots();
        table_shots();
        seq_shots();
        live_shots();
        crate_shots();
        patch_shots();
        record_shots();
        lane_shots();
        defeat_shots();
        box_shots();
        orbit_shots();
        knob_row_shots();
        send_shots();
        chord_shots();
        second_shots();
            macro_shots();
        click_shots();
    }
    std::filesystem::remove_all(g_dir);
    return 0;
}
