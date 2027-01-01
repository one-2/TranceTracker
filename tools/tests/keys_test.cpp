// Every control line of every help entry (ui/help_text.h), pressed on the real button mapper and
// dispatcher, and the effect checked. A new or reworded line fails until it has a check here.
//
//   keys_test            run every check
//   keys_test --list     print each line with the number of entries that use it
//
// Not covered, because it needs a device: the screen's pixels, the app shell's key and pad mapping,
// touch buttons, ONE HAND's latches, and sound from a real MIDI port.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "songcore/arp.h"
#include "songcore/drum_steps.h"
#include "songcore/host.h"
#include "songcore/project_io.h"
#include "songcore/wav_writer.h"
#include "tabletop/pattern_edit.h"
#include "tabletop/swing.h"
#include "tabletop/crate.h"
#include "tabletop/boxes.h"
#include "tabletop/front.h"
#include "tabletop/step_edit.h"
#include "ui/button_mapper.h"
#include "ui/effects_row_layout.h"
#include "ui/engine_feed.h"
#include "tabletop/knob_lanes.h"
#include "ui/help_text.h"
#include "ui/help_topic.h"
#include "ui/input_dispatcher.h"
#include "ui/fx_preset_io.h"
#include "ui/groove_io.h"
#include "ui/guide.h"
#include "ui/instrument_row_layout.h"
#include "ui/modules/arp_editor.h"
#include "ui/mixer_cell_layout.h"
#include "ui/modules/eq_editor.h"
#include "ui/modules/midi_feel_editor.h"
#include "ui/modules/rack.h"
#include "ui/overlays.h"
#include "ui/project_actions.h"
#include "ui/scale_io.h"
#include "ui/std_filesystem.h"
#include "ui/theme_io.h"
#include "ui/value_hint.h"

using namespace pt::ui;
namespace fsys = std::filesystem;

namespace {

AudioEngine* g_engine = nullptr;
std::string  g_dir;
int          g_failures = 0;
int          g_checks   = 0;

struct FakeMidiOut : songcore::IMidiOut {
    bool openNow = false;
    int  sent    = 0;
    int         device_count() override { return 1; }
    std::string device_name(int) override { return "FAKE"; }
    bool        open(int) override { return openNow = true; }
    void        close() override { openNow = false; }
    bool        is_open() const override { return openNow; }
    void        send(const uint8_t*, int) override { ++sent; }
};

// ─── The rig: one fresh app per check ────────────────────────────────────────────────────────────

struct Rig {
    songcore::SongcoreHost host{g_engine, AudioEngine::SAMPLE_RATE};
    AppState               s;
    StdFileSystem          fs{g_dir};
    FakeMidiOut            midi;
    EngineFeed             feed;
    std::unique_ptr<InputDispatcher> d;
    MapperState ms;
    ButtonMods  held;
    uint64_t    now = 100000;

    Rig() {
        // No device memory of the rigs before.
        for (const auto& f : fsys::directory_iterator(g_dir))
            if (f.path().filename().string().rfind("device-", 0) == 0) fsys::remove(f.path());
        host.stop();
        host.stop_preview(true);
        host.new_project();
        host.push_params();
        s.project = &host.edit_project();
        s.caps    = PlatformCaps::android(true);
        s.caps.midi         = true;
        s.caps.appExit      = true;
        s.caps.padAttached  = true;
        s.caps.audioOutputs = true;
        s.caps.audioBuffer  = true;
        s.caps.busBudget    = 1000;
        s.midiOut           = &midi;
        // What a device reports: something to pick on every picker row.
        s.settings.layoutCount = s.settings.skinCount = s.settings.overlayCount = s.settings.audioOutCount = 3;
        s.settings.oneHanded = true;
        s.midiInDeviceNames  = s.midiOutDeviceNames = {"OFF", "AUTO", "FAKE"};
        d = std::make_unique<InputDispatcher>(s, host, fs);
        content();
    }

    songcore::Project& p() { return host.edit_project(); }
    songcore::Instrument& ins() { return p().instruments[static_cast<size_t>(s.currentInstrument)]; }

    // Song row 0 of track 1 plays chain 00, phrase 00, a C-4 on instrument 00 (an ACID synth).
    void content() {
        p().tracks[0].chainRefs = {0};
        p().chains[0].phraseRefs[0] = 0;
        songcore::PhraseStep& st = p().phrases[0].steps[0];
        st.note       = songcore::Note{0, 4};
        st.instrument = 0;
        st.volume     = 0x60;
        synth_instrument(0, songcore::InstrumentType::ACID);
    }

    void synth_instrument(int id, songcore::InstrumentType type) {
        host.set_instrument_type(id, type, false);
        const int va = songcore::va_engine_index(type);
        if (va >= 0) songcore::va_apply_preset(p().instruments[static_cast<size_t>(id)], synth::va::engine(va), 1);
        host.push_instrument(id);
    }

    // What the shell does once a frame, before the frame's buttons.
    void frame() {
        d->set_now(static_cast<long long>(now));
        host.poll();
        feed.poll(*g_engine, host, s, static_cast<long long>(now));
        d->poll_preset_rows();
        d->poll_param_record();
    }

    // ── buttons ──
    void event(Button b, bool down) {
        bool* f = b == Button::A ? &held.a : b == Button::B ? &held.b : b == Button::L_SHIFT ? &held.l
                : b == Button::R_SHIFT ? &held.r : b == Button::SELECT ? &held.select : nullptr;
        if (f) *f = down;
        now += 20;
        frame();
        handle_button(ButtonEvent{b, down ? ButtonAction::PRESSED : ButtonAction::RELEASED, held}, *d, ms, now);
    }
    void down(Button b) { event(b, true); }
    void up(Button b) { event(b, false); }
    void tap(Button b) { down(b); up(b); }
    void chord(Button mod, Button b) { down(mod); tap(b); up(mod); }
    void latch(Button b) { down(Button::R_SHIFT); down(b); up(Button::R_SHIFT); up(b); }
    void wait() { now += 1000; }   // past the double-tap window

    void a() { wait(); tap(Button::A); }
    void b() { tap(Button::B); }
    void start() { tap(Button::START); }
    void aUp() { wait(); chord(Button::A, Button::DPAD_UP); }
    void aDown() { wait(); chord(Button::A, Button::DPAD_DOWN); }
    void aLeft() { wait(); chord(Button::A, Button::DPAD_LEFT); }
    void aRight() { wait(); chord(Button::A, Button::DPAD_RIGHT); }
    void aB() { wait(); chord(Button::A, Button::B); }

    // Run the engine and give the loudest sample.
    float run(int blocks) {
        float out[512];
        float peak = 0;
        for (int i = 0; i < blocks; ++i) {
            if (i % 3 == 0) frame();
            g_engine->processLiveBlock(out, 256, 2, static_cast<float>(AudioEngine::SAMPLE_RATE));
            for (float v : out) peak = std::max(peak, std::fabs(v));
        }
        return peak;
    }
    void quiet() { host.stop(); host.stop_preview(true); run(600); }

    HelpTopic topic() const { return help_topic(s); }
    CursorContext cell() const { return s.cellUnderCursor(); }
};

// ─── Reading the value a cell shows, editors over the screen included ────────────────────────────

struct Value {
    long v = 0, lo = 0, hi = 0;
    bool empty = false;
};

Value from_context(const CursorContext& k) {
    return {k.currentValue, k.minValue, k.maxValue,
            k.capabilities.isEmpty || (k.capabilities.canCreate && k.currentValue == k.emptyValue)};
}

// ARP keeps its values in the app's settings, not in a cell. Signed ones read with +24, as "A+B reset to +0"
// expects, and RHYTHM and OCTAVES from 0: "A+B reset to 2" on OCTAVES reads 1.
Value arp_value(Rig& r) {
    const songcore::ArpSettings& a = r.s.settings.arp;
    const ArpEditorState&        e = r.s.arp;
    const bool jd = static_cast<songcore::ArpModel>(r.s.settings.arpModel) == songcore::ArpModel::JD08;
    const auto note = [&] { return static_cast<size_t>(arp_note_index(e.row, e.column)); };
    const long rates = static_cast<long>(std::size(songcore::ARP_RATES)) - 1;
    switch (e.row) {
        case ArpRow::NOTES1:
        case ArpRow::NOTES2: return {a.notes[note()], 12, 127, a.notes[note()] < 0};
        case ArpRow::VEL1:
        case ArpRow::VEL2:        return {a.velocities[note()], 0, 127, false};
        case ArpRow::INSTRUMENT:  return {a.instrument, 0, songcore::POOL_INSTRUMENTS - 1, false};
        case ArpRow::TYPE:        return {jd ? a.jdMode : a.smType, 0, 99, false};
        case ArpRow::RHYTHM:      return {a.smRhythm - 1, 0, songcore::ARP_RHYTHM_COUNT - 1, false};
        case ArpRow::SHUFFLE:     return jd ? Value{a.jdShuffle, -100, 100, false} : Value{a.smSwing, 20, 80, false};
        case ArpRow::SHUFFLE_RES: return {a.jdShuffle8th, 0, 1, false};
        case ArpRow::OCTAVE:      return jd ? Value{a.jdOct + 24, 21, 27, false} : Value{a.smOctaves - 1, 0, 5, false};
        case ArpRow::TRANSPOSE:   return {a.jdTranspose + 24, -12, 60, false};
        case ArpRow::GATE:        return jd ? Value{a.jdDuration, 0, 100, false} : Value{a.smGate, 0, 127, false};
        case ArpRow::RATE:        return {jd ? a.jdRate : a.smRate, 0, rates, false};
        case ArpRow::VELOCITY:    return jd ? Value{a.jdVelocity, 0, 127, false} : Value{a.smPlayed, 0, 1, false};
        case ArpRow::CHANCE:      return {a.smChance, 0, 100, false};
        case ArpRow::SEED:        return {a.seed, 0, 255, false};
        case ArpRow::START:       return {a.start + 24, -975, 1023, false};
        default:                  return {};
    }
}

Value read(Rig& r) {
    if (r.s.currentScreen == ScreenType::MIDI_FEEL) {
        const MidiFeelState fs{*r.s.project, {}, 0, r.s.feelCursor.row, r.s.feelCursor.column, r.s.feelHeld};
        return from_context(MidiFeelModule{}.cursor_context(fs));
    }
    if (r.s.currentScreen == ScreenType::RACK) {
        const int va = songcore::va_engine_index(r.ins().instrumentType);
        return from_context(rack_context(r.ins(), r.s.rackCursor[va]));
    }
    if (r.s.arp.isOpen) return arp_value(r);
    if (r.s.eq.isOpen) {
        pt::ui::EqModule eq;
        EqState  es{*r.s.project};
        es.slotIndex = r.s.eq.slotIndex;
        es.cursorRow = r.s.eq.cursorRow;
        es.caller    = r.s.eq.caller;
        return from_context(eq.cursor_context(es));
    }
    if (theme_editor_up(r.s)) {
        const int color = theme_color_index(r.s.themeEditor.cursorRow);
        if (color >= 0) {
            const Argb c = r.s.theme.*(theme_color_rows()[static_cast<size_t>(color)].field);
            return {static_cast<long>((c >> (16 - 8 * r.s.themeEditor.cursorChannel)) & 0xFF), 0, 255, false};
        }
        if (r.s.themeEditor.cursorRow == 1)
            return {r.s.themeEditor.cursorChannel == 0 ? static_cast<long>(r.s.themeEditor.scheme)
                                                       : static_cast<long>(r.s.themeEditor.tone), 0, 99, false};
        return {static_cast<long>(std::hash<std::string>{}(r.s.theme.name)), 0, 0, false};
    }
    if (send_editor_up(r.s)) {
        EffectModule effects;
        EffectState  es{*r.s.project};
        es.cursorRow = r.s.sendEditor.cursorRow;
        es.reverb    = r.s.presetRows[static_cast<size_t>(PresetRow::REVERB)];
        es.delay     = r.s.presetRows[static_cast<size_t>(PresetRow::DELAY)];
        return from_context(effects.cursor_context(es));
    }
    if (r.s.currentScreen == ScreenType::SAMPLE_EDITOR && !r.s.sampleEditor.stretchOpen) {
        const SampleEditorState& se = r.s.sampleEditor;
        if (se.cursorRow == SampleRow::SELECTION)
            return {static_cast<long>(se.cursorCol == 1 ? se.selectionEnd : se.selectionStart), 0, se.totalFrames, false};
        if (se.cursorRow == SampleRow::SLICE_AT && se.cursorCol == 1)
            return {static_cast<long>(se.effective_slice_position()), 0, se.totalFrames, false};
    }
    if (stretch_editor_up(r.s)) return from_context(stretch_cursor_context(r.s.sampleEditor, r.p().tempo));
    if (r.s.renderDialog.isOpen) return {r.s.renderDialog.startRow, 0, 255, false};
    Value v = from_context(r.cell());
    if (r.topic() == HelpTopic::PHRASE_FX_TYPE || r.topic() == HelpTopic::TABLE_FX_TYPE) v.empty = v.v == 0;
    return v;
}

// Everything a button could change, as one string: a line that says "change" must change it.
std::string snapshot(Rig& r) {
    std::string out = songcore::serialize_project(r.p());
    const AppState& s = r.s;
    const SampleEditorState& se = s.sampleEditor;
    const Value v = read(r);
    auto add = [&](long long n) { out += ',' + std::to_string(n); };
    add(v.v); add(v.empty);
    add(se.zoomLevel); add(se.selectionStart); add(se.selectionEnd); add(se.sliceMethod); add(se.sliceIndex);
    add(se.rateMode); add(se.bitDepth); add(se.fxType); add(se.stretchBpm); add(se.stretchGrainMs);
    add(s.grooveQuantize); add(s.midiOutDeviceIndex); add(s.midiInDeviceIndex);
    out += serialize_theme(s.theme);
    return out;
}

// ─── Placing the cursor on a topic ───────────────────────────────────────────────────────────────

using Setup = std::function<void(Rig&)>;

// The SoundFont the voice lines need: two presets on one looped sine. The repo holds none.
std::string write_soundfont(const std::string& name) {
    using Bytes = std::vector<uint8_t>;
    const auto u16 = [](Bytes& b, int v) { b.push_back(v & 0xFF); b.push_back((v >> 8) & 0xFF); };
    const auto u32 = [&](Bytes& b, long v) { u16(b, v & 0xFFFF); u16(b, (v >> 16) & 0xFFFF); };
    const auto str = [](Bytes& b, const char* s, int n) {
        for (int i = 0; i < n; ++i) { b.push_back(static_cast<uint8_t>(*s)); if (*s) ++s; }
    };
    const auto chunk = [&](Bytes& into, const char* id, const Bytes& body) {
        str(into, id, 4); u32(into, static_cast<long>(body.size()));
        into.insert(into.end(), body.begin(), body.end());
        if (body.size() & 1) into.push_back(0);
    };
    const auto list = [&](Bytes& into, const char* type, const Bytes& body) {
        Bytes l; str(l, type, 4); l.insert(l.end(), body.begin(), body.end()); chunk(into, "LIST", l);
    };
    const int frames = 4000;
    Bytes info, ifil, isng, inam, sdta, smpl, pdta, phdr, pbag, pmod(10), pgen, inst, ibag, imod(10), igen, shdr;
    u16(ifil, 2); u16(ifil, 1); str(isng, "EMU8000", 8); str(inam, "TEST", 6);
    chunk(info, "ifil", ifil); chunk(info, "isng", isng); chunk(info, "INAM", inam);
    for (int i = 0; i < frames + 46; ++i)
        u16(smpl, i < frames ? static_cast<int>(12000 * std::sin(i * 2 * 3.14159265 / 100)) & 0xFFFF : 0);
    chunk(sdta, "smpl", smpl);
    const int presets = 20;
    for (int i = 0; i <= presets; ++i) {   // and the terminator
        str(phdr, i < presets ? "SINE" : "EOP", 20);
        u16(phdr, i); u16(phdr, 0); u16(phdr, i); u32(phdr, 0); u32(phdr, 0); u32(phdr, 0);
        u16(pbag, i); u16(pbag, 0);
        if (i < presets) { u16(pgen, 41); u16(pgen, 0); }
    }
    u16(pgen, 0); u16(pgen, 0);
    str(inst, "SINE", 20); u16(inst, 0); str(inst, "EOI", 20); u16(inst, 1);
    u16(ibag, 0); u16(ibag, 0); u16(ibag, 2); u16(ibag, 0);
    u16(igen, 54); u16(igen, 1); u16(igen, 53); u16(igen, 0); u16(igen, 0); u16(igen, 0);
    str(shdr, "SINE", 20); u32(shdr, 0); u32(shdr, frames); u32(shdr, 0); u32(shdr, frames);
    u32(shdr, 44100); shdr.push_back(60); shdr.push_back(0); u16(shdr, 0); u16(shdr, 1);
    str(shdr, "EOS", 20); for (int i = 0; i < 26; ++i) shdr.push_back(0);
    const std::pair<const char*, const Bytes*> parts[] = {{"phdr", &phdr}, {"pbag", &pbag}, {"pmod", &pmod},
        {"pgen", &pgen}, {"inst", &inst}, {"ibag", &ibag}, {"imod", &imod}, {"igen", &igen}, {"shdr", &shdr}};
    for (const auto& part : parts) chunk(pdta, part.first, *part.second);
    Bytes body, file;
    str(body, "sfbk", 4); list(body, "INFO", info); list(body, "sdta", sdta); list(body, "pdta", pdta);
    chunk(file, "RIFF", body);
    const std::string path = g_dir + "/" + name;
    FILE* f = std::fopen(path.c_str(), "wb");
    std::fwrite(file.data(), 1, file.size(), f);
    std::fclose(f);
    return path;
}

std::string write_sample(const std::string& name) {
    const std::string path = g_dir + "/Samples/" + name;
    std::vector<float> wave(44100);
    for (size_t i = 0; i < wave.size(); ++i) wave[i] = 0.5f * std::sin(static_cast<float>(i) * 0.02f);
    songcore::write_wav(path, wave, wave, 44100, {}, 2, 16, false);
    return path;
}

void cursor_to_instrument_cell(Rig& r, InstrumentCell want) {
    const songcore::InstrumentType type = r.ins().instrumentType;
    for (int row = 0; row < instrument_row_count(type); ++row)
        for (int col = 0; col < 6; ++col)
            if (instrument_cell_at(type, row, col) == want) { r.s.instrumentCursor = {row, col}; return; }
    std::printf("  (no instrument cell %d)\n", static_cast<int>(want));
}

void open_sample_editor(Rig& r) {
    r.synth_instrument(0, songcore::InstrumentType::SAMPLER);
    r.host.load_sample(0, write_sample("kick.wav"));
    r.s.currentScreen = ScreenType::INSTRUMENT;
    cursor_to_instrument_cell(r, InstrumentCell::SOURCE_EDIT);
    r.a();
}

void add_buses(Rig& r) {
    for (int type = songcore::BUS_FILTER; type <= songcore::BUS_MVERB; ++type) {
        for (int bus = songcore::BUS_EXTRA_FIRST; bus < songcore::BUS_COUNT; ++bus)
            if (!songcore::bus_exists(r.p(), bus)) { songcore::init_bus(r.p(), bus, type); break; }
    }
    r.host.push_params();
}

// TABLETOP, opened from PROJECT: the table.
void open_tabletop(Rig& r) {
    r.s.currentScreen = ScreenType::PROJECT;
    r.s.projectCursor = {static_cast<int>(ProjectRow::TABLETOP), 1};
    r.a();
}

// The table's cursor on a place, and what A there opens: a device's panel, the mixer or the shelf.
void open_place(Rig& r, int cell) {
    open_tabletop(r);
    r.s.tabletop.cell = cell;
    if (cell < r.s.tabletop.rig.count) r.s.tabletop.device = cell;
    r.a();
}
// A new song's table: BOOM, ACID, MONO, the mixer and ADD.
void open_panel(Rig& r, int device) { open_place(r, device); }
void open_desk(Rig& r) { open_place(r, 3); }
void open_shelf(Rig& r) { open_place(r, 4); }
// The mixer's strip of the return `bus`, or (-1) its MIX, on `row`.
void open_strip(Rig& r, int bus, pt::tabletop::DeskRow row) {
    open_desk(r);
    r.s.tabletop.strip   = bus < 0 ? pt::tabletop::STRIP_MIX : pt::tabletop::STRIP_RETURN + bus;
    r.s.tabletop.deskRow = row;
}
// The desk with the cursor on track 1's insert jack; `type` above none: that box is in it.
void open_jack(Rig& r, int type) {
    open_desk(r);
    r.s.tabletop.deskRow = pt::tabletop::DeskRow::INSERT;
    if (type == songcore::INSERT_NONE) return;
    r.a();
    for (int i = songcore::INSERT_COMP; i < type; ++i) r.tap(Button::DPAD_DOWN);
    r.a();
    r.b();
    r.quiet();
}
void open_cables(Rig& r) {
    open_tabletop(r);
    r.chord(Button::R_SHIFT, Button::DPAD_RIGHT);
}
// A sequencer from the shelf onto a new song's table, the cursor left on its place.
void place_seq(Rig& r, pt::tabletop::SeqKind kind) {
    open_shelf(r);
    r.tap(Button::DPAD_RIGHT);
    r.tap(Button::DPAD_RIGHT);
    if (kind == pt::tabletop::SeqKind::QUADKEY) r.tap(Button::DPAD_DOWN);
    r.a();
}
// And its screen, the cursor on a row.
void open_seq(Rig& r, pt::tabletop::SeqKind kind, pt::tabletop::SeqRow row, bool arp = false) {
    place_seq(r, kind);
    r.a();
    r.s.tabletop.arp = arp;
    r.s.tabletop.seqView[static_cast<int>(kind)].row = row;
}
// A sequencer on a part with no cable: QUADKEY's part 3, MINIKEY's with its cable pulled.
void open_no_cable(Rig& r, pt::tabletop::SeqKind kind) {
    place_seq(r, kind);
    if (kind == pt::tabletop::SeqKind::MINIKEY) r.s.tabletop.rig.seq[0].part[0] = -1;
    r.a();
    if (kind == pt::tabletop::SeqKind::QUADKEY)
        for (int i = 0; i < 2; ++i) r.chord(Button::R_SHIFT, Button::DPAD_RIGHT);
}
// POLY from the shelf onto a new song's table: the fourth device, the first that plays chords.
void place_poly(Rig& r) {
    open_shelf(r);
    r.tap(Button::DPAD_RIGHT);
    r.tap(Button::DPAD_DOWN);
    r.tap(Button::DPAD_DOWN);
    r.a();
}
// POLY's panel from the shelf, the cursor on PATCH.
void open_patch(Rig& r) {
    place_poly(r);
    r.a();
    r.s.tabletop.cursor().row = pt::tabletop::Row::PATCH;
    r.quiet();
}
// ACID's panel, a note on the first step, the cursor on macro knob 1.
// POLY's panel, one knob turned, the cursor on RESET.
void open_reset(Rig& r) {
    open_patch(r);
    r.s.tabletop.cursor().row  = pt::tabletop::Row::KNOBS;
    r.s.tabletop.cursor().knob = 0;
    r.chord(Button::A, Button::DPAD_UP);
    r.s.tabletop.cursor().row = pt::tabletop::Row::RESET;
    r.quiet();
}
void open_macro_knob(Rig& r) {
    open_panel(r, 1);
    r.a();
    r.tap(Button::DPAD_UP);   // the length box
    r.tap(Button::DPAD_UP);
    r.quiet();
}
// Its macro screen, CUTOFF in the list and the cursor on it.
void open_macro(Rig& r) {
    open_macro_knob(r);
    r.s.tabletop.cursor().knob = 1;
    r.a();
    r.tap(Button::DPAD_DOWN);
    r.a();
}
// Its panel, a note on the first step, the cursor on CHORD.
void open_chord(Rig& r) {
    place_poly(r);
    r.a();
    r.a();
    r.tap(Button::DPAD_UP);
    r.quiet();
}
// The same from QUADKEY, its first part cabled to POLY.
void open_seq_chord(Rig& r) {
    place_poly(r);
    r.s.tabletop.cell = pt::tabletop::table_count(r.s.tabletop.rig) - 1;
    r.a();
    r.s.tabletop.tab  = 2;
    r.s.tabletop.item = static_cast<int>(pt::tabletop::SeqKind::QUADKEY);
    r.a();
    r.a();
    const int q = static_cast<int>(pt::tabletop::SeqKind::QUADKEY);
    r.s.tabletop.rig.seq[q].part[0]  = 3;
    r.s.tabletop.seqView[q].row      = pt::tabletop::SeqRow::STEPS;
    r.a();
    r.tap(Button::DPAD_UP);
    r.quiet();
}
// LIVE 4 from the shelf's fourth tab, after a kick and a note of ACID (BASS: tracks 4 and 5). The
// cursor is left on the mixer's place.
void place_live(Rig& r) {
    for (const int device : {1, 0}) {
        open_panel(r, device);
        r.a();
        r.b();
        r.b();
    }
    open_shelf(r);
    for (int i = 0; i < pt::tabletop::SHELF_MIXERS; ++i) r.tap(Button::DPAD_RIGHT);
    r.tap(Button::DPAD_DOWN);
    r.a();
}
void open_live(Rig& r) {
    place_live(r);
    r.a();
}
void open_live_row(Rig& r, pt::tabletop::LiveRow row) {
    open_live(r);
    r.s.tabletop.channel = 1;
    r.s.tabletop.liveRow = row;
}
// The first of these sounds gets an EQ that is not the mixer's: its EQ knobs are gone.
void own_eq(Rig& r, const std::vector<int>& ids) {
    if (ids.empty()) return;
    r.p().eqPresets[3].bands[1] = songcore::EqBand{3, 0x60, 180, 0xC0};
    r.p().instruments[static_cast<size_t>(ids.front())].eqSlot = 3;
}
void open_live_mix(Rig& r, pt::tabletop::MixRow row) {
    open_live(r);
    r.s.tabletop.channel = pt::tabletop::LIVE_MIX;
    r.s.tabletop.mixRow  = row;
}
// CRATE from the shelf onto a new song's table, its panel open on the steps.
void open_crate(Rig& r) {
    open_shelf(r);
    r.tap(Button::DPAD_DOWN);
    r.a();
    r.a();
}
void open_crate_row(Rig& r, pt::tabletop::Row row, int knob = 0) {
    open_crate(r);
    r.s.tabletop.cursor().row  = row;
    r.s.tabletop.cursor().knob = knob;
}
// The rack of boxes, its cursor on a bus.
void open_rack(Rig& r, int bus) {
    open_tabletop(r);
    r.chord(Button::R_SHIFT, Button::DPAD_LEFT);
    r.s.tabletop.rack = bus;
}
// A FILTER on AUX 1 and its screen, on a song whose drum machine has a sound to send.
void open_box(Rig& r) {
    open_panel(r, 0);
    r.s.tabletop.cursor().row  = pt::tabletop::Row::STEPS;
    r.s.tabletop.cursor().step = 0;
    r.a();
    r.b();
    r.chord(Button::R_SHIFT, Button::DPAD_LEFT);
    r.s.tabletop.rack = 2;
    r.a();   // the shelf, on BOXES
    r.a();   // FILTER
    r.a();
    r.quiet();
}
// ORBIT from the shelf, third of the sequencers, on its first ring's drum.
void open_orbit(Rig& r, int column = 0) {
    open_shelf(r);
    r.tap(Button::DPAD_RIGHT);
    r.tap(Button::DPAD_RIGHT);
    r.tap(Button::DPAD_DOWN);
    r.tap(Button::DPAD_DOWN);
    r.a();
    r.a();
    for (int i = 0; i < column; ++i) r.tap(Button::DPAD_RIGHT);
}
void open_orbit_no_cable(Rig& r) {
    open_orbit(r);
    r.s.tabletop.rig.seq[static_cast<int>(pt::tabletop::SeqKind::ORBIT)].part[0] = -1;
}
// KNOB ROW from the shelf, fourth of the sequencers, cabled to ACID, on its first step.
void open_knob_row(Rig& r) {
    open_shelf(r);
    r.tap(Button::DPAD_RIGHT);
    r.tap(Button::DPAD_RIGHT);
    for (int i = 0; i < 3; ++i) r.tap(Button::DPAD_DOWN);
    r.a();
    r.a();
}
void open_midi(Rig& r) {
    place_seq(r, pt::tabletop::SeqKind::QUADKEY);
    r.chord(Button::R_SHIFT, Button::DPAD_RIGHT);
    r.tap(Button::DPAD_RIGHT);
}

// Every cursor position the tests know, in order; the first that reads as a topic is its place.
std::vector<Setup> candidates() {
    std::vector<Setup> out;
    for (ScreenType screen : {ScreenType::SONG, ScreenType::CHAIN, ScreenType::PHRASE, ScreenType::TABLE})
        for (int col = 0; col < 10; ++col)
            out.push_back([=](Rig& r) {
                r.s.currentScreen = screen;
                CursorPosition& at = screen == ScreenType::SONG    ? r.s.songCursor
                                     : screen == ScreenType::CHAIN  ? r.s.chainCursor
                                     : screen == ScreenType::PHRASE ? r.s.phraseCursor
                                                                    : r.s.tableCursor;
                at = {0, std::max(1, col)};
                if (screen == ScreenType::PHRASE || screen == ScreenType::TABLE) {
                    songcore::PhraseStep& st = r.p().phrases[0].steps[0];
                    st.fx[0].type = songcore::FX_VOLUME; st.fx[0].value = 0x40;
                    st.fx[1].type = songcore::FX_VOLUME; st.fx[1].value = 0x40;
                    st.fx[2].type = songcore::FX_VOLUME; st.fx[2].value = 0x40;
                    songcore::TableRow& tr = r.p().tables[0].rows[0];
                    tr.fx[0].type = songcore::FX_VOLUME; tr.fx[0].value = 0x40;
                    tr.volume = 0x40;
                }
            });
    for (int row = 0; row < PROJECT_ROW_COUNT; ++row)
        for (int col = 1; col <= 3; ++col)
            out.push_back([=](Rig& r) { r.s.currentScreen = ScreenType::PROJECT; r.s.projectCursor = {row, col}; });
    for (int row = 0; row < SETTINGS_ROW_COUNT; ++row)
        for (int col = 1; col <= 2; ++col)
            out.push_back([=](Rig& r) { r.s.currentScreen = ScreenType::SETTINGS; r.s.settingsCursor = {row, col}; });
    for (int row = 0; row < MIDI_ROW_COUNT; ++row)
        out.push_back([=](Rig& r) { r.s.currentScreen = ScreenType::MIDI; r.s.midiCursor = {row, 1}; });
    for (int row = 0; row < 2; ++row)
        for (int col = 0; col < 8; ++col)
            out.push_back([=](Rig& r) {
                songcore::MidiMapping& m = r.p().midiMappings.emplace_back();
                m.controller = 10;
                m.dest       = static_cast<uint8_t>(songcore::MAP_DESTS[0].id);
                m.rangeMin   = songcore::MAP_DESTS[0].min;
                m.rangeMax   = songcore::MAP_DESTS[0].max;
                r.s.currentScreen = ScreenType::MIDI_MAP;
                r.s.midiMapCursor = {row, col};
            });
    out.push_back([](Rig& r) { r.s.currentScreen = ScreenType::GROOVE; r.s.grooveCursor = {0, 1}; });
    for (int row = 0; row < 6; ++row)
        for (int col = 0; col < 2; ++col)
            out.push_back([=](Rig& r) {
                r.s.currentScreen = ScreenType::GROOVE;
                r.s.grooveCursor  = {0, GROOVE_COL_PANEL};
                r.s.groovePanel   = {row, col};
            });
    for (int row = 0; row < 16; ++row)
        for (int col = 0; col < 4; ++col)
            out.push_back([=](Rig& r) { r.s.currentScreen = ScreenType::SCALE; r.s.scaleCursor = {row, col}; });
    for (auto type : songcore::INSTRUMENT_TYPE_CYCLE)
        for (int row = 0; row < 24; ++row)
            for (int col = 0; col < 6; ++col)
                out.push_back([=](Rig& r) {
                    r.synth_instrument(0, type);
                    if (type == songcore::InstrumentType::SAMPLER) r.host.load_sample(0, write_sample("kick.wav"));
                    r.s.currentScreen    = ScreenType::INSTRUMENT;
                    r.s.instrumentCursor = {row < instrument_row_count(type) ? row : 0, col};
                });
    for (int row = 0; row < DRUM_ROWS; ++row)
        for (int col = 0; col < DRUM_COLS; ++col)
            out.push_back([=](Rig& r) {
                r.synth_instrument(0, songcore::InstrumentType::BOOM);
                r.s.currentScreen = ScreenType::BOOM;
                r.s.drumCursor    = {row, col};
            });
    for (const pt::tabletop::Row row : {pt::tabletop::Row::PADS, pt::tabletop::Row::STEPS})
        out.push_back([=](Rig& r) {
            open_panel(r, 0);
            r.s.tabletop.cursor().row = row;
        });
    // BOOM's AC column and knobs: the accent's pad and steps, then each kind of knob.
    struct BoomPlace {
        pt::tabletop::Row row;
        bool              ac;
        int               pad, knob;
    };
    for (const BoomPlace& at : {BoomPlace{pt::tabletop::Row::PADS, true, 0, 0},
                                BoomPlace{pt::tabletop::Row::STEPS, true, 0, 0},
                                BoomPlace{pt::tabletop::Row::KNOBS, true, 0, 0},
                                BoomPlace{pt::tabletop::Row::KNOBS, false, 0, 0},    // BD LEVEL
                                BoomPlace{pt::tabletop::Row::KNOBS, false, 0, 1},    // BD TONE
                                BoomPlace{pt::tabletop::Row::KNOBS, false, 7, 2}})   // LT's switch
        out.push_back([=](Rig& r) {
            open_panel(r, 0);
            pt::tabletop::DeviceView& v = r.s.tabletop.cursor();
            v.row  = at.row;
            v.ac   = at.ac;
            v.pad  = at.pad;
            v.knob = at.knob;
        });
    for (const int slot : {0, pt::tabletop::SLOT_LENGTH, pt::tabletop::SLOT_REC})
        out.push_back([=](Rig& r) {
            open_panel(r, 0);
            r.s.tabletop.cursor().row  = pt::tabletop::Row::PATTERN;
            r.s.tabletop.cursor().slot = slot;
        });
    // The desk.
    for (const pt::tabletop::DeskRow row : {pt::tabletop::DeskRow::TRIM, pt::tabletop::DeskRow::HI,
                                            pt::tabletop::DeskRow::REV, pt::tabletop::DeskRow::FILTER,
                                            pt::tabletop::DeskRow::MUTE, pt::tabletop::DeskRow::FADER})
        out.push_back([=](Rig& r) {
            open_desk(r);
            r.s.tabletop.deskRow = row;
        });
    // The table's places.
    for (const int cell : {0, 3, 4})
        out.push_back([=](Rig& r) {
            open_tabletop(r);
            r.s.tabletop.cell = cell;
        });
    // The sequencers: a place on the table, then every row.
    out.push_back([](Rig& r) { place_seq(r, pt::tabletop::SeqKind::QUADKEY); });
    for (const pt::tabletop::SeqRow row : {pt::tabletop::SeqRow::PARTS, pt::tabletop::SeqRow::KNOBS,
                                           pt::tabletop::SeqRow::STEPS})
        out.push_back([=](Rig& r) { open_seq(r, pt::tabletop::SeqKind::QUADKEY, row); });
    for (const int slot : {0, pt::tabletop::SLOT_LENGTH, pt::tabletop::SLOT_REC})
        out.push_back([=](Rig& r) {
            open_seq(r, pt::tabletop::SeqKind::QUADKEY, pt::tabletop::SeqRow::PATTERN);
            r.s.tabletop.cursor().slot = slot;
        });
    for (const bool arp : {false, true}) {
        for (const int knob : {0, 2})
            out.push_back([=](Rig& r) {
                open_seq(r, pt::tabletop::SeqKind::MINIKEY, pt::tabletop::SeqRow::KNOBS, arp);
                r.s.tabletop.seqView[0].knob = knob;
            });
        for (const int key : {0, pt::tabletop::KEY_WRITE})
            out.push_back([=](Rig& r) {
                open_seq(r, pt::tabletop::SeqKind::MINIKEY, pt::tabletop::SeqRow::KEYS, arp);
                r.s.tabletop.seqView[0].key = key;
            });
    }
    for (const int column : {0, 1, 2, 3}) out.push_back([=](Rig& r) { open_orbit(r, column); });
    out.push_back([](Rig& r) { open_knob_row(r); });
    // ACID's panel.
    for (const pt::tabletop::Row row : {pt::tabletop::Row::KNOBS, pt::tabletop::Row::STEPS,
                                        pt::tabletop::Row::ACCENT, pt::tabletop::Row::SLIDE})
        out.push_back([=](Rig& r) {
            open_panel(r, 1);
            r.s.tabletop.cursor().row = row;
        });
    for (int col = 0; col < 5; ++col)
        out.push_back([=](Rig& r) { r.s.currentScreen = ScreenType::INST_POOL; r.s.poolCursorColumn = col; });
    for (int type = 0; type < 8; ++type)
        for (int row = 0; row < 8; ++row)
            out.push_back([=](Rig& r) {
                r.ins().modSlots[0].type = static_cast<songcore::ModType>(type);
                r.s.currentScreen = ScreenType::MODS;
                r.s.modCursorRow = row; r.s.modCursorPair = 0; r.s.modCursorSide = 0;
            });
    for (int buses = 0; buses < 2; ++buses)
        for (int row = 0; row < 4; ++row)
            for (int col = 0; col < 9; ++col)
                out.push_back([=](Rig& r) {
                    if (buses) add_buses(r);
                    r.s.currentScreen = ScreenType::MIXER;
                    r.s.mixerMasterRow = row; r.s.mixerCursorColumn = col;
                });
    for (int buses = 0; buses < 2; ++buses)
        for (int line = 0; line < EFFECTS_LINE_LIMIT; ++line)
            for (int col = 0; col < 3; ++col)
                out.push_back([=](Rig& r) {
                    if (buses) add_buses(r);
                    const EffectsLines rows = effects_lines(r.s.project);
                    r.s.currentScreen = ScreenType::EFFECTS;
                    if (line < rows.count && col < rows.line[line].count) r.s.effectsCursorRow = rows.line[line].cell[col];
                });
    // Six buses hold the types up to MVERB: BBD has a state of its own.
    for (int line = 0; line < EFFECTS_LINE_LIMIT; ++line)
        for (int col = 0; col < 3; ++col)
            out.push_back([=](Rig& r) {
                songcore::init_bus(r.p(), songcore::BUS_EXTRA_FIRST, songcore::BUS_BBD);
                r.host.push_params();
                const EffectsLines rows = effects_lines(r.s.project);
                r.s.currentScreen = ScreenType::EFFECTS;
                if (line < rows.count && col < rows.line[line].count) r.s.effectsCursorRow = rows.line[line].cell[col];
            });
    for (int row = 0; row < 12; ++row)
        out.push_back([=](Rig& r) {
            r.s.currentScreen = ScreenType::MIXER;
            r.s.eq.isOpen = true; r.s.eq.slotIndex = 0; r.s.eq.cursorRow = row;
            r.p().eqPresets[0].bands[static_cast<size_t>(row / 4)].type = 1;
            r.s.eq.caller = EqCallerContext::master();
        });
    for (int row = 0; row < 48; ++row)
        for (int ch = 0; ch < 3; ++ch)
            out.push_back([=](Rig& r) {
                r.s.currentScreen = ScreenType::SETTINGS;
                r.s.themeEditor.isOpen = true;
                r.s.themeEditor.cursorRow = row; r.s.themeEditor.cursorChannel = ch;
            });
    for (int row = 0; row < SAMPLE_ROW_COUNT; ++row)
        for (int col = 0; col < 6; ++col)
            for (int method = 0; method < 4; ++method)
                out.push_back([=](Rig& r) {
                    open_sample_editor(r);
                    r.s.sampleEditor.cursorRow = static_cast<SampleRow>(row);
                    r.s.sampleEditor.cursorCol = col;
                    r.s.sampleEditor.sliceMethod = method;
                });
    for (int cell = 0; cell <= static_cast<int>(StretchCell::APPLY); ++cell)
        out.push_back([=](Rig& r) {
            open_sample_editor(r);
            r.s.sampleEditor.stretchOpen = true;
            r.s.sampleEditor.stretchCursor = static_cast<StretchCell>(cell);
        });
    return out;
}

// ARP, opened from PHRASE with a chord in it, the cursor on one row.
bool arp_place(HelpTopic t, Setup& out) {
    using T = HelpTopic;
    static const std::map<T, std::pair<songcore::ArpModel, ArpRow>> ROWS = [] {
        const auto jd = songcore::ArpModel::JD08, sm = songcore::ArpModel::SUMMIT;
        return std::map<T, std::pair<songcore::ArpModel, ArpRow>>{
            {T::SCREEN_ARP, {jd, ArpRow::NOTES1}},      {T::ARP_NOTE, {jd, ArpRow::NOTES1}},
            {T::ARP_VOLUME, {jd, ArpRow::VEL1}},        {T::ARP_INSTRUMENT, {jd, ArpRow::INSTRUMENT}},
            {T::ARP_MODE, {jd, ArpRow::TYPE}},          {T::ARP_TYPE, {sm, ArpRow::TYPE}},
            {T::ARP_RHYTHM, {sm, ArpRow::RHYTHM}},      {T::ARP_SHUFFLE, {jd, ArpRow::SHUFFLE}},
            {T::ARP_SWING, {sm, ArpRow::SHUFFLE}},      {T::ARP_SHUFFLE_RES, {jd, ArpRow::SHUFFLE_RES}},
            {T::ARP_OCT, {jd, ArpRow::OCTAVE}},         {T::ARP_OCTAVES, {sm, ArpRow::OCTAVE}},
            {T::ARP_TRANSPOSE, {jd, ArpRow::TRANSPOSE}}, {T::ARP_DURATION, {jd, ArpRow::GATE}},
            {T::ARP_GATE, {sm, ArpRow::GATE}},          {T::ARP_RATE, {jd, ArpRow::RATE}},
            {T::ARP_SYNC, {sm, ArpRow::RATE}},          {T::ARP_VELOCITY, {jd, ArpRow::VELOCITY}},
            {T::ARP_VEL_MODE, {sm, ArpRow::VELOCITY}},  {T::ARP_CHANCE, {sm, ArpRow::CHANCE}},
            {T::ARP_SEED, {jd, ArpRow::SEED}},          {T::ARP_START, {jd, ArpRow::START}},
            {T::ARP_WRITE, {jd, ArpRow::WRITE}}};
    }();
    const auto it = ROWS.find(t);
    if (it == ROWS.end()) return false;
    const auto [model, row] = it->second;
    out = [model = model, row = row](Rig& r) {
        r.s.settings.arpModel = static_cast<int>(model);
        r.p().phrases[0] = songcore::Phrase{};
        r.s.currentPhrase = 0;
        r.s.currentScreen = ScreenType::PHRASE;
        r.chord(Button::R_SHIFT, Button::A);
        r.s.settings.arp = songcore::ArpSettings{};
        r.s.settings.arp.notes[0] = 60;
        r.s.settings.arp.notes[1] = 64;
        r.s.settings.arp.notes[2] = 67;
        r.s.arp.row = row;
        r.s.arp.column = 0;
    };
    return true;
}

// A synth panel, the cursor on the first control of any engine that shows the topic.
bool rack_place(HelpTopic t, Setup& out) {
    using songcore::InstrumentType;
    for (const InstrumentType type : {InstrumentType::ACID, InstrumentType::POLY, InstrumentType::MONO,
                                      InstrumentType::HOOVER}) {
        const int va = songcore::va_engine_index(type);
        songcore::Instrument ins;
        ins.instrumentType = type;
        for (int i = 0; i < rack_panel(va).controlCount; ++i) {
            if (t != HelpTopic::SCREEN_RACK && rack_topic(ins, i) != t) continue;
            out = [type, va, i](Rig& r) {
                r.synth_instrument(0, type);
                r.s.currentScreen = ScreenType::RACK;
                r.s.rackCursor[va] = i;
            };
            return true;
        }
    }
    return false;
}

// MIDI FEEL with two boxes patched, the cursor on the first cell that shows the topic.
bool feel_place(HelpTopic t, Setup& out) {
    const auto open = [](Rig& r) {
        feel_add_device(r.p(), 0);
        feel_add_device(r.p(), 1);
        r.s.currentScreen = ScreenType::MIDI_FEEL;
    };
    const HelpTopic want = t == HelpTopic::SCREEN_MIDI_FEEL ? HelpTopic::FEEL_CABLE : t;
    Rig probe;
    open(probe);
    const std::vector<FeelRow> rows = feel_rows(probe.p().midiFeel);
    // INSTR steps over the instruments other boxes hold: the last box has room on both counts.
    const int n = static_cast<int>(rows.size());
    for (int i = 0; i < n; ++i)
        for (int row = t == HelpTopic::FEEL_INSTRUMENT ? n - 1 - i : i, column = 1;
             column <= feel_max_column(rows[static_cast<size_t>(row)]); ++column) {
            probe.s.feelCursor = {row, column};
            if (probe.topic() != want) continue;
            out = [open, row, column](Rig& r) {
                open(r);
                r.s.feelCursor = {row, column};
            };
            return true;
        }
    return false;
}

// A screen's own entry is shown where no cell has one; its lines hold anywhere on the screen.
// ACID's panel on the knob automation's controls: OVERDUB, the length box, an AUTO box, a step being set.
void open_lane(Rig& r, HelpTopic t) {
    namespace tt = pt::tabletop;
    open_panel(r, 1);
    tt::DeviceView& v = r.s.tabletop.cursor();
    v.row  = t == HelpTopic::TT_OVERDUB ? tt::Row::PATTERN : t == HelpTopic::TT_LANE_LEN ? tt::Row::LANE : tt::Row::AUTO;
    v.slot = tt::SLOT_OVERDUB;
    v.step = 0;
    if (t == HelpTopic::TT_AUTO_EDIT) {
        r.a();
        r.quiet();
    }
}

// The box screen of AUX 1 as MVERB, its unit I, on DEFEAT.
void open_defeat(Rig& r) {
    namespace tt = pt::tabletop;
    songcore::BusSlot& slot = r.p().fxSlots[songcore::BUS_EXTRA_FIRST];
    slot.type  = songcore::BUS_MVERB;
    slot.fx    = songcore::bus_fx_defaults(songcore::BUS_MVERB);
    slot.fx[0] = 0;
    r.host.push_globals();
    r.s.tabletop.rack    = songcore::BUS_EXTRA_FIRST;
    r.s.tabletop.boxRow  = 0;
    r.s.tabletop.boxKnob = tt::box_defeat(r.p(), songcore::BUS_EXTRA_FIRST);
}

bool screen_place(HelpTopic t, Setup& out) {
    if (arp_place(t, out) || rack_place(t, out) || feel_place(t, out)) return true;
    if (t >= HelpTopic::TT_OVERDUB && t <= HelpTopic::TT_AUTO_EDIT) {
        out = [t](Rig& r) { open_lane(r, t); };
        return true;
    }
    ScreenType screen;
    if (t >= HelpTopic::TT_INS_COMP && t <= HelpTopic::TT_INS_DUST) {   // the box's own screen
        const int type = songcore::INSERT_COMP + static_cast<int>(t) - static_cast<int>(HelpTopic::TT_INS_COMP);
        out = [type](Rig& r) {
            open_jack(r, type);
            r.a();
            r.quiet();
        };
        return true;
    }
    switch (t) {
        case HelpTopic::TT_JACK_EMPTY:
            out = [](Rig& r) { open_jack(r, songcore::INSERT_NONE); };
            return true;
        case HelpTopic::TT_JACK_BOX:
            out = [](Rig& r) { open_jack(r, songcore::INSERT_COMP); };
            return true;
        case HelpTopic::TT_SHELF_INSERT:
            out = [](Rig& r) { open_jack(r, songcore::INSERT_NONE); r.a(); r.quiet(); };
            return true;
        case HelpTopic::TT_BOX_EQ:
            out = [](Rig& r) {
                open_box(r);
                r.s.tabletop.rack    = songcore::BUS_REV;
                r.s.tabletop.boxKnob = pt::tabletop::box_return(r.p(), songcore::BUS_REV) + 2;
            };
            return true;
        case HelpTopic::SCREEN_PARAM:
            out = [](Rig& r) {
                r.s.currentScreen = ScreenType::PARAM;
                r.s.paramCursor   = {0, 1};
            };
            return true;
        case HelpTopic::SCREEN_STEP:
            out = [](Rig& r) {   // the panel on step 0
                r.s.currentScreen = ScreenType::PARAM;
                r.s.paramCursor   = {0, 1};
                r.a();
            };
            return true;
        case HelpTopic::RACK_PLAY:      case HelpTopic::RACK_STOP:      case HelpTopic::RACK_REC:
        case HelpTopic::RACK_LOOP:      case HelpTopic::RACK_UNDO:      case HelpTopic::RACK_REDO:
        case HelpTopic::RACK_UNDO_TAKE: case HelpTopic::RACK_REDO_TAKE:
            out = [t](Rig& r) {
                r.s.currentScreen = ScreenType::RACK;
                r.s.rack.button   = static_cast<int>(t) - static_cast<int>(HelpTopic::RACK_PLAY);
            };
            return true;
        case HelpTopic::FX_ON_PANEL:
            out = [](Rig& r) {   // the FX list held open on a FIN, on an ACID phrase
                r.p().phrases[0].steps[0].fx[0].type = songcore::FX_FIN;
                r.s.currentScreen = ScreenType::PHRASE;
                r.s.phraseCursor  = {0, PHRASE_FX_COLUMN};
                r.wait();
                r.down(Button::A);
                r.tap(Button::DPAD_UP);
            };
            return true;
        case HelpTopic::SET_ARP:
            out = [](Rig& r) {
                r.s.currentScreen = ScreenType::SETTINGS;
                r.s.settingsCursor = {static_cast<int>(SettingsRow::ARP), 1};
            };
            return true;
        case HelpTopic::SCREEN_TT_DRUM:
            out = [](Rig& r) { open_panel(r, 0); };
            return true;
        case HelpTopic::SCREEN_TT_DESK:
            out = [](Rig& r) { open_desk(r); };
            return true;
        case HelpTopic::SCREEN_TT_SYNTH:
            out = [](Rig& r) { open_panel(r, 1); };
            return true;
        case HelpTopic::SCREEN_TT_TABLE:
            out = [](Rig& r) { open_tabletop(r); };
            return true;
        case HelpTopic::SCREEN_TT_SHELF:
            out = [](Rig& r) { open_shelf(r); };
            return true;
        case HelpTopic::TT_SHELF_BOXES:
            out = [](Rig& r) { open_shelf(r); r.s.tabletop.tab = pt::tabletop::SHELF_BOXES; };
            return true;
        case HelpTopic::SCREEN_TT_CABLES:
            out = [](Rig& r) { open_cables(r); };
            return true;
        case HelpTopic::SCREEN_TT_QUADKEY:
            out = [](Rig& r) { open_seq(r, pt::tabletop::SeqKind::QUADKEY, pt::tabletop::SeqRow::STEPS); };
            return true;
        case HelpTopic::SCREEN_TT_MINIKEY:
            out = [](Rig& r) { open_seq(r, pt::tabletop::SeqKind::MINIKEY, pt::tabletop::SeqRow::STEPS); };
            return true;
        case HelpTopic::SCREEN_TT_MIDI:
            out = [](Rig& r) { open_midi(r); };
            return true;
        case HelpTopic::TT_MIDI_HELD:
            out = [](Rig& r) { open_midi(r); r.a(); };
            return true;
        case HelpTopic::TT_MIDI_NONE:
            out = [](Rig& r) { open_cables(r); r.tap(Button::DPAD_RIGHT); };
            return true;
        case HelpTopic::TT_SEQ_NO_CABLE:
            out = [](Rig& r) { open_no_cable(r, pt::tabletop::SeqKind::QUADKEY); };
            return true;
        case HelpTopic::TT_MINI_NO_CABLE:
            out = [](Rig& r) { open_no_cable(r, pt::tabletop::SeqKind::MINIKEY); };
            return true;
        case HelpTopic::TT_CABLE_HELD:
            out = [](Rig& r) { open_cables(r); r.a(); };
            return true;
        case HelpTopic::SCREEN_TT_RACK:
        case HelpTopic::TT_RACK_FIXED:
            out = [](Rig& r) { open_rack(r, 0); };
            return true;
        case HelpTopic::TT_RACK_EMPTY:
            out = [](Rig& r) { open_rack(r, 2); };
            return true;
        case HelpTopic::TT_RACK_BOX:
            out = [](Rig& r) { open_box(r); r.b(); };
            return true;
        case HelpTopic::SCREEN_TT_BOX:
        case HelpTopic::TT_BOX_KNOB:
            out = [](Rig& r) { open_box(r); };
            return true;
        case HelpTopic::TT_BOX_DEFEAT:
            out = [](Rig& r) {
                open_box(r);
                open_defeat(r);
            };
            return true;
        case HelpTopic::TT_BOX_SEND:
            out = [](Rig& r) {
                open_box(r);
                r.tap(Button::DPAD_DOWN);
            };
            return true;
        case HelpTopic::SCREEN_TT_ORBIT:
        case HelpTopic::TT_ORBIT_VOICE:
            out = [](Rig& r) { open_orbit(r); };
            return true;
        case HelpTopic::TT_ORBIT_KNOB:
            out = [](Rig& r) { open_orbit(r, 1); };
            return true;
        case HelpTopic::TT_ORBIT_NO_CABLE:
            out = [](Rig& r) { open_orbit_no_cable(r); };
            return true;
        case HelpTopic::SCREEN_TT_KNOBROW:
        case HelpTopic::TT_KNOBROW_STEP:
            out = [](Rig& r) { open_knob_row(r); };
            return true;
        case HelpTopic::TT_REC:
            out = [](Rig& r) {
                open_panel(r, 0);
                r.s.tabletop.cursor().row  = pt::tabletop::Row::PATTERN;
                r.s.tabletop.cursor().slot = pt::tabletop::SLOT_REC;
            };
            return true;
        case HelpTopic::TT_SWING:
            out = [](Rig& r) {
                open_panel(r, 0);
                r.s.tabletop.cursor().row  = pt::tabletop::Row::PATTERN;
                r.s.tabletop.cursor().slot = pt::tabletop::SLOT_SWING;
            };
            return true;
        case HelpTopic::TT_CLICK:
            out = [](Rig& r) {
                open_crate(r);
                r.s.tabletop.cursor().row  = pt::tabletop::Row::PATTERN;
                r.s.tabletop.cursor().slot = pt::tabletop::SLOT_CLICK;
            };
            return true;
        case HelpTopic::SCREEN_TT_CRATE:
            out = [](Rig& r) { open_crate(r); };
            return true;
        case HelpTopic::TT_CRATE_PAD:
            out = [](Rig& r) { open_crate_row(r, pt::tabletop::Row::PADS); };
            return true;
        case HelpTopic::TT_CRATE_STEP:
            out = [](Rig& r) { open_crate_row(r, pt::tabletop::Row::STEPS); };
            return true;
        case HelpTopic::TT_CRATE_ACCENT:
            out = [](Rig& r) { open_crate_row(r, pt::tabletop::Row::ACCENT); };
            return true;
        case HelpTopic::TT_CRATE_TUNE:
            out = [](Rig& r) { open_crate_row(r, pt::tabletop::Row::KNOBS, 0); };
            return true;
        case HelpTopic::TT_CRATE_KNOB:
            out = [](Rig& r) { open_crate_row(r, pt::tabletop::Row::KNOBS, 1); };
            return true;
        case HelpTopic::TT_CRATE_SAMPLE:
            out = [](Rig& r) { open_crate_row(r, pt::tabletop::Row::KNOBS, 5); };
            return true;
        case HelpTopic::TT_CRATE_KIT:
            out = [](Rig& r) { open_crate_row(r, pt::tabletop::Row::KNOBS, 6); };
            return true;
        case HelpTopic::TT_PATCH:
            out = [](Rig& r) { open_patch(r); };
            return true;
        case HelpTopic::TT_RESET:
            out = [](Rig& r) { open_reset(r); };
            return true;
        case HelpTopic::TT_TABLE_LIVE:
            out = [](Rig& r) { place_live(r); };
            return true;
        case HelpTopic::SCREEN_TT_LIVE:
            out = [](Rig& r) { open_live(r); };
            return true;
        case HelpTopic::TT_LIVE_FILTER:
            out = [](Rig& r) { open_live_row(r, pt::tabletop::LiveRow::FILTER); };
            return true;
        case HelpTopic::TT_LIVE_REV:
            out = [](Rig& r) { open_live_row(r, pt::tabletop::LiveRow::REV); };
            return true;
        case HelpTopic::TT_LIVE_TRIM:
            out = [](Rig& r) { open_live_row(r, pt::tabletop::LiveRow::TRIM); };
            return true;
        case HelpTopic::TT_LIVE_EQ:
            out = [](Rig& r) { open_live_row(r, pt::tabletop::LiveRow::HI); };
            return true;
        case HelpTopic::TT_DESK_TRIM:
            out = [](Rig& r) { open_desk(r); r.s.tabletop.deskRow = pt::tabletop::DeskRow::TRIM; };
            return true;
        case HelpTopic::TT_DESK_EQ:
            out = [](Rig& r) { open_desk(r); r.s.tabletop.deskRow = pt::tabletop::DeskRow::HI; };
            return true;
        case HelpTopic::TT_DESK_FILTER:
            out = [](Rig& r) { open_desk(r); r.s.tabletop.deskRow = pt::tabletop::DeskRow::FILTER; };
            return true;
        case HelpTopic::TT_DESK_NO_KNOB:   // the first strip's EQ made on INSTRUMENT
            out = [](Rig& r) {
                open_desk(r);
                own_eq(r, pt::tabletop::strip_sounds(r.p(), r.s.tabletop.rig, r.s.tabletop.strip_track()));
                r.s.tabletop.deskRow = pt::tabletop::DeskRow::HI;
            };
            return true;
        case HelpTopic::TT_LIVE_NO_KNOB:
            out = [](Rig& r) {
                open_live_row(r, pt::tabletop::LiveRow::HI);
                own_eq(r, pt::tabletop::channel_instruments(r.p(), r.s.tabletop.rig, 1));
            };
            return true;
        case HelpTopic::TT_DESK_SEND:
            out = [](Rig& r) { open_desk(r); r.s.tabletop.deskRow = pt::tabletop::DeskRow::SEND; };
            return true;
        case HelpTopic::TT_LIVE_SEND:
            out = [](Rig& r) { open_live_row(r, pt::tabletop::LiveRow::SEND); };
            return true;
        case HelpTopic::TT_CHORD:
            out = [](Rig& r) { open_chord(r); };
            return true;
        case HelpTopic::TT_MACRO:   // with a knob in it, back on the panel
            out = [](Rig& r) { open_macro(r); r.b(); };
            return true;
        case HelpTopic::TT_MACRO_TURN:
            out = [](Rig& r) { open_macro(r); r.tap(Button::DPAD_UP); };
            return true;
        case HelpTopic::TT_MACRO_KNOB:
            out = [](Rig& r) { open_macro(r); };
            return true;
        case HelpTopic::TT_MACRO_RANGE:
            out = [](Rig& r) { open_macro(r); r.tap(Button::DPAD_RIGHT); };
            return true;
        case HelpTopic::TT_MACRO_ADD:
            out = [](Rig& r) { open_macro(r); r.tap(Button::DPAD_DOWN); };
            return true;
        case HelpTopic::TT_SEQ_CHORD:
            out = [](Rig& r) { open_seq_chord(r); };
            return true;
        case HelpTopic::TT_LIVE_FADER:
            out = [](Rig& r) { open_live_row(r, pt::tabletop::LiveRow::FADER); };
            return true;
        case HelpTopic::TT_LIVE_MUTE:
            out = [](Rig& r) { open_live_row(r, pt::tabletop::LiveRow::MUTE); };
            return true;
        case HelpTopic::TT_DESK_TAPE:
            out = [](Rig& r) {
                open_desk(r);
                r.s.tabletop.strip   = pt::tabletop::STRIP_MIX;
                r.s.tabletop.deskRow = pt::tabletop::DeskRow::MUTE;
            };
            return true;
        case HelpTopic::SCREEN_TT_RETURNS:
            out = [](Rig& r) { open_strip(r, 0, pt::tabletop::DeskRow::FADER); };
            return true;
        case HelpTopic::TT_STRIP_DRIVE:
            out = [](Rig& r) { open_strip(r, 0, pt::tabletop::DeskRow::DRIVE); };
            return true;
        case HelpTopic::TT_STRIP_EQ:
            out = [](Rig& r) { open_strip(r, 0, pt::tabletop::DeskRow::HI); };
            return true;
        case HelpTopic::TT_STRIP_SEND:
            out = [](Rig& r) { open_strip(r, 0, pt::tabletop::DeskRow::DEL); };
            return true;
        case HelpTopic::TT_STRIP_PAN:
            out = [](Rig& r) { open_strip(r, 0, pt::tabletop::DeskRow::PAN); };
            return true;
        case HelpTopic::TT_STRIP_FILTER:
            out = [](Rig& r) { open_strip(r, 0, pt::tabletop::DeskRow::FILTER); };
            return true;
        case HelpTopic::TT_STRIP_FADER:
            out = [](Rig& r) { open_strip(r, 0, pt::tabletop::DeskRow::FADER); };
            return true;
        case HelpTopic::TT_STRIP_POST:
            out = [](Rig& r) { open_strip(r, 0, pt::tabletop::DeskRow::SEND); };
            return true;
        case HelpTopic::TT_STRIP_MUTE:
            out = [](Rig& r) { open_strip(r, 0, pt::tabletop::DeskRow::MUTE); };
            return true;
        case HelpTopic::TT_STRIP_MIX_FADER:
            out = [](Rig& r) { open_strip(r, -1, pt::tabletop::DeskRow::FADER); };
            return true;
        case HelpTopic::TT_STRIP_NONE:
            out = [](Rig& r) { open_strip(r, 0, pt::tabletop::DeskRow::REV); };
            return true;
        case HelpTopic::TT_DESK_DRIVE:
            out = [](Rig& r) { open_desk(r); r.s.tabletop.deskRow = pt::tabletop::DeskRow::DRIVE; };
            return true;
        case HelpTopic::TT_LIVE_DRIVE:
            out = [](Rig& r) { open_live_row(r, pt::tabletop::LiveRow::DRIVE); };
            return true;
        case HelpTopic::TT_DESK_MIX_DRIVE:
            out = [](Rig& r) {
                open_desk(r);
                r.s.tabletop.strip   = pt::tabletop::STRIP_MIX;
                r.s.tabletop.deskRow = pt::tabletop::DeskRow::DRIVE;
            };
            return true;
        case HelpTopic::TT_LIVE_MIX_DRIVE:
            out = [](Rig& r) { open_live_mix(r, pt::tabletop::MixRow::DRIVE); };
            return true;
        case HelpTopic::TT_BOX_DRIVE:
            out = [](Rig& r) {
                open_box(r);
                r.s.tabletop.boxKnob = pt::tabletop::box_return(r.p(), r.s.tabletop.rack) + 1;
            };
            return true;
        case HelpTopic::TT_LIVE_TAPE:
            out = [](Rig& r) { open_live_mix(r, pt::tabletop::MixRow::TAPE); };
            return true;
        case HelpTopic::TT_LIVE_TYPE:
            out = [](Rig& r) { open_live_mix(r, pt::tabletop::MixRow::TYPE); };
            return true;
        case HelpTopic::TT_LIVE_DEPTH:
            out = [](Rig& r) { open_live_mix(r, pt::tabletop::MixRow::DEPTH); };
            return true;
        case HelpTopic::TT_LIVE_ECHO:
            out = [](Rig& r) { open_live_mix(r, pt::tabletop::MixRow::ECHO); };
            return true;
        case HelpTopic::TT_LIVE_MASTER:
            out = [](Rig& r) { open_live_mix(r, pt::tabletop::MixRow::FADER); };
            return true;
        case HelpTopic::SCREEN_TT_LIVE_CABLES:
            out = [](Rig& r) { place_live(r); r.chord(Button::R_SHIFT, Button::DPAD_RIGHT); };
            return true;
        case HelpTopic::TT_LIVE_CABLE_HELD:
            out = [](Rig& r) { place_live(r); r.chord(Button::R_SHIFT, Button::DPAD_RIGHT); r.a(); };
            return true;
        case HelpTopic::SCREEN_SONG:       screen = ScreenType::SONG; break;
        case HelpTopic::SCREEN_CHAIN:      screen = ScreenType::CHAIN; break;
        case HelpTopic::SCREEN_PHRASE:     screen = ScreenType::PHRASE; break;
        case HelpTopic::SCREEN_INSTRUMENT: screen = ScreenType::INSTRUMENT; break;
        case HelpTopic::SCREEN_TABLE:      screen = ScreenType::TABLE; break;
        case HelpTopic::SCREEN_PROJECT:    screen = ScreenType::PROJECT; break;
        case HelpTopic::SCREEN_GROOVE:     screen = ScreenType::GROOVE; break;
        case HelpTopic::SCREEN_SCALE:      screen = ScreenType::SCALE; break;
        case HelpTopic::SCREEN_MODS:       screen = ScreenType::MODS; break;
        case HelpTopic::SCREEN_INST_POOL:  screen = ScreenType::INST_POOL; break;
        case HelpTopic::SCREEN_MIXER:      screen = ScreenType::MIXER; break;
        case HelpTopic::SCREEN_EFFECTS:    screen = ScreenType::EFFECTS; break;
        case HelpTopic::SCREEN_SETTINGS:   screen = ScreenType::SETTINGS; break;
        case HelpTopic::SCREEN_MIDI:       screen = ScreenType::MIDI; break;
        case HelpTopic::SCREEN_MIDI_MAP:   screen = ScreenType::MIDI_MAP; break;
        case HelpTopic::SCREEN_FILE_BROWSER:
            out = [](Rig& r) {
                write_sample("kick.wav"); write_sample("snare.wav");
                fsys::create_directories(g_dir + "/Samples/more");
                r.synth_instrument(0, songcore::InstrumentType::SAMPLER);
                r.s.currentScreen = ScreenType::INSTRUMENT;
                cursor_to_instrument_cell(r, InstrumentCell::SOURCE_LOAD);
                r.a();
            };
            return true;
        case HelpTopic::FILE_GET:
            out = [](Rig& r) {   // the sample LOAD browser, the cursor on GET
                r.synth_instrument(0, songcore::InstrumentType::SAMPLER);
                r.s.currentScreen = ScreenType::INSTRUMENT;
                cursor_to_instrument_cell(r, InstrumentCell::SOURCE_LOAD);
                r.a();
                const auto& items = r.s.fileBrowser.items;
                for (size_t i = 0; i < items.size(); ++i)
                    if (items[i].path == GET_ROW_PATH) r.s.fileBrowser.cursor = static_cast<int>(i);
            };
            return true;
        case HelpTopic::SE_SLICE_POS:
        case HelpTopic::SE_SLICE_INDEX:
            out = [t](Rig& r) {   // four equal slices, the cursor on the second
                open_sample_editor(r);
                SampleEditorState& se = r.s.sampleEditor;
                se.sliceMethod = SampleEditorModule::SLICE_DIVIDE;
                se.sliceDivisions = 4;
                se.sliceIndex = 1;
                se.cursorRow = SampleRow::SLICE_AT;
                se.cursorCol = t == HelpTopic::SE_SLICE_POS ? 1 : 0;
            };
            return true;
        case HelpTopic::SCALE_DEGREE:
            out = [](Rig& r) {   // the root is fixed on: the second degree
                r.s.currentScreen = ScreenType::SCALE;
                for (int row = 0; row < 24; ++row)
                    if (scale_row_degree(row) == 1) r.s.scaleCursor = {row, 0};
            };
            return true;
        case HelpTopic::INST_PATCH:
            out = [](Rig& r) {
                r.synth_instrument(0, songcore::InstrumentType::SOUNDFONT);
                r.host.load_soundfont(0, write_soundfont("two.sf2"));
                r.s.currentScreen = ScreenType::INSTRUMENT;
                cursor_to_instrument_cell(r, InstrumentCell::PATCH);
            };
            return true;
        case HelpTopic::SCREEN_SAMPLE_EDITOR:
            out = [](Rig& r) { open_sample_editor(r); };
            return true;
        case HelpTopic::SCREEN_EQ:
            out = [](Rig& r) {
                r.s.currentScreen = ScreenType::MIXER;
                r.s.eq.isOpen = true; r.s.eq.slotIndex = 1; r.s.eq.cursorRow = 2;
                r.p().eqPresets[1].bands[0].type = 1;
                r.s.eq.caller = EqCallerContext::master();
            };
            return true;
        case HelpTopic::SCREEN_THEME:
            out = [](Rig& r) {
                r.s.currentScreen = ScreenType::SETTINGS;
                r.s.themeEditor.isOpen = true;
                r.s.themeEditor.cursorRow = 2; r.s.themeEditor.cursorChannel = 0;
            };
            return true;
        default: return false;
    }
    out = [screen](Rig& r) {
        r.s.currentScreen = screen;
        r.s.songCursor = {0, 1}; r.s.chainCursor = {0, 1}; r.s.phraseCursor = {0, 1}; r.s.tableCursor = {0, 1};
        r.s.instrumentCursor = {0, 1}; r.s.midiCursor = {0, 1};
        r.s.settingsCursor = {static_cast<int>(SettingsRow::CURSOR), 1};
        // A screen's lines are about a value: the cursor goes on one.
        r.ins().modSlots[0].type = static_cast<songcore::ModType>(1);
        r.s.modCursorRow = 2;
        r.s.effectsCursorRow = EffectModule::ROW_REV_SIZE;
        songcore::MidiMapping& map = r.p().midiMappings.emplace_back();
        map.dest = static_cast<uint8_t>(songcore::MAP_DESTS[0].id);
        map.rangeMin = 10; map.rangeMax = 20;
        r.s.midiMapCursor = {0, static_cast<int>(MapCol::CC)};
    };
    return true;
}

// BOOM plays recordings, and this test has no factory folder: short tones stand in for them.
void load_drums() {
    const std::string dir = g_dir + "/drums";
    fsys::create_directories(dir);
    std::vector<float> wave(4000);
    for (size_t i = 0; i < wave.size(); ++i) wave[i] = 0.5f * std::sin(static_cast<float>(i) * 0.05f);
    for (int i = 0; i < synth::drums::FILES; ++i)
        songcore::write_wav(dir + "/" + synth::drums::file_name(i), wave, wave, 44100, {}, 1, 16, false);
    if (!g_engine->loadDrumBank(dir)) { std::printf("the test drums do not load\n"); std::exit(1); }
}

std::map<int, Setup> g_places;

void find_places() {
    for (const Setup& setup : candidates()) {
        Rig r;
        setup(r);
        const int t = static_cast<int>(r.topic());
        if (g_places.count(t) == 0) g_places[t] = setup;
    }
    for (int t = 0; t < static_cast<int>(HelpTopic::COUNT); ++t) {
        Setup s;
        if (screen_place(static_cast<HelpTopic>(t), s)) g_places[t] = s;
    }
}

// ─── The checks ──────────────────────────────────────────────────────────────────────────────────

struct Line {
    HelpTopic   topic;
    std::string text;
};

#define EXPECT(cond)                                                                                 \
    do {                                                                                             \
        ++g_checks;                                                                                  \
        if (!(cond)) {                                                                               \
            ++g_failures;                                                                            \
            std::printf("FAIL topic %d \"%s\" at line %d: %s\n", static_cast<int>(line.topic),       \
                        line.text.c_str(), __LINE__, #cond);                                         \
        }                                                                                            \
    } while (0)

std::unique_ptr<Rig> at(HelpTopic t) {
    auto r = std::make_unique<Rig>();
    g_places.at(static_cast<int>(t))(*r);
    r->frame();
    return r;
}

// An empty cell is filled first: the step and reset lines are about a value.
void fill_if_empty(Rig& r) {
    if (read(r).empty) r.aRight();
}

// Down to the lowest value, so there is room to go up.
void to_lowest(Rig& r) {
    for (int i = 0; i < 700; ++i) {
        const Value before = read(r);
        if (before.v <= before.lo) return;
        r.aDown();
        if (read(r).v >= before.v) break;   // wrapped or stuck
    }
    for (int i = 0; i < 300; ++i) {
        const Value before = read(r);
        if (before.v <= before.lo) return;
        r.aLeft();
        if (read(r).v >= before.v) return;
    }
}

// "A+←/→ by N, A+↑/↓ by M". N or M of 0: any size, but the vertical step is the larger.
void check_steps(const Line& line, long small, long large) {
    auto r = at(line.topic);
    fill_if_empty(*r);
    to_lowest(*r);
    const Value v0 = read(*r);
    r->aRight();
    const long right = read(*r).v - v0.v;
    r->aLeft();
    if (small > 0) EXPECT(read(*r).v == v0.v);
    else           EXPECT(read(*r).v < v0.v + right);
    while (read(*r).v > v0.v) r->aLeft();
    const long from = read(*r).v;
    r->aUp();
    const long upBy = read(*r).v - from;
    r->aDown();
    if (small > 0) EXPECT(read(*r).v == v0.v);
    else           EXPECT(read(*r).v < from + upBy);
    EXPECT(right > 0);
    if (small > 0) {
        EXPECT(right == std::min(small, v0.hi - v0.v));
        EXPECT(upBy == std::min(large, v0.hi - v0.v));
    } else {
        EXPECT(right > 0);
        EXPECT(upBy > right);
    }
    if (right <= 0 || upBy <= 0 || (small > 0 && upBy != std::min(large, v0.hi - v0.v)))
        std::printf("  value %ld range %ld..%ld right %ld up %ld\n", v0.v, v0.lo, v0.hi, right, upBy);
}

// Both axes of the D-pad change it.
void check_any_dpad(const Line& line) {
    for (int axis = 0; axis < 2; ++axis) {
        auto r = at(line.topic);
        const std::string before = snapshot(*r);
        axis ? r->aUp() : r->aRight();
        if (snapshot(*r) == before) axis ? r->aDown() : r->aLeft();
        EXPECT(snapshot(*r) != before);
    }
}

void check_horizontal(const Line& line) {
    auto r = at(line.topic);
    const std::string before = snapshot(*r);
    r->aRight();
    if (snapshot(*r) == before) r->aLeft();
    EXPECT(snapshot(*r) != before);
}

// Change the value, A+B, and compare with what the line says it goes back to.
void check_reset(const Line& line, long want, bool wantEmpty = false) {
    auto r = at(line.topic);
    fill_if_empty(*r);
    // Away from the value asked for.
    r->aUp();
    if (read(*r).v == want) r->aDown();
    if (read(*r).v == want) r->aRight();
    if (read(*r).v == want) r->aLeft();
    r->aB();
    const Value v = read(*r);
    if (wantEmpty) {
        EXPECT(v.empty);
    } else {
        EXPECT(v.v == want);
        if (v.v != want) std::printf("  reads %ld, want %ld\n", v.v, want);
    }
}

void check_screen(const Line& line, Button mod, Button b, ScreenType want, const Setup& also = {}) {
    auto r = at(line.topic);
    if (also) also(*r);
    r->chord(mod, b);
    EXPECT(r->s.currentScreen == want);
    if (r->s.currentScreen != want)
        std::printf("  on screen %d\n", static_cast<int>(r->s.currentScreen));
}

// ─── One line ────────────────────────────────────────────────────────────────────────────────────

bool starts(const std::string& s, const char* prefix) { return s.rfind(prefix, 0) == 0; }

// ─── Helpers for single lines ────────────────────────────────────────────────────────────────────

bool screen_is(Rig& r, ScreenType t) { return r.s.currentScreen == t; }

std::vector<int64_t> slice_marks(const SampleEditorState& se) {
    std::vector<int64_t> out;
    for (int k = 1; k <= se.slice_index_ceiling(); ++k) {
        int64_t start = 0, end = 0;
        se.slice_bounds(k, start, end);
        out.push_back(start);
    }
    return out;
}

std::vector<float> samples(int id) {
    std::vector<float> v(static_cast<size_t>(g_engine->getSampleLength(id)));
    if (!v.empty()) g_engine->getSampleData(id, v.data());
    return v;
}

// The editor open on the kick, the cursor on a cell.
void se_cursor(Rig& r, SampleRow row, int col) { r.s.sampleEditor.cursorRow = row; r.s.sampleEditor.cursorCol = col; }

void se_select_middle(Rig& r) {
    r.s.sampleEditor.selectionStart = r.s.sampleEditor.totalFrames / 4;
    r.s.sampleEditor.selectionEnd   = r.s.sampleEditor.totalFrames / 2;
}

bool se_find_op(SampleOp op, SampleRow& row, int& col) {
    for (SampleRow rr : {SampleRow::OPS1, SampleRow::OPS2})
        for (int c = 0; c < 8; ++c)
            if (const SampleOpCell* cell = sample_op_at(rr, c); cell && cell->op == op) { row = rr; col = c; return true; }
    return false;
}

// A on an operation, then UNDO brings the audio back.
void check_sample_op(const Line& line, bool undo) {
    auto r = at(line.topic);
    se_select_middle(*r);
    if (line.topic == HelpTopic::SE_OP_PASTE) {
        SampleRow row{}; int col = 0;
        se_find_op(SampleOp::COPY, row, col);
        const auto back = std::make_pair(r->s.sampleEditor.cursorRow, r->s.sampleEditor.cursorCol);
        se_cursor(*r, row, col); r->a();
        se_cursor(*r, back.first, back.second);
    }
    if (line.topic == HelpTopic::SE_OP_UNDO) {
        const auto before = samples(0);
        SampleRow row{}; int col = 0;
        se_find_op(SampleOp::CROP, row, col);
        const auto back = std::make_pair(r->s.sampleEditor.cursorRow, r->s.sampleEditor.cursorCol);
        se_cursor(*r, row, col); r->a();
        EXPECT(samples(0) != before);
        se_cursor(*r, back.first, back.second); r->a();
        EXPECT(samples(0) == before);
        return;
    }
    if (line.topic == HelpTopic::SE_FX_APPLY) r->s.sampleEditor.fxType = 0;
    if (line.topic == HelpTopic::SE_FX_APPLY) r->s.sampleEditor.fxValue = 0x80;
    if (line.topic == HelpTopic::SE_STRETCH_APPLY) {
        r->s.sampleEditor.fxType = SampleEditorModule::FX_SYNC;
        r->s.sampleEditor.syncType = SampleEditorModule::SYNC_TSTRETCH;
        r->s.sampleEditor.stretchBpm = 90;
    }
    const auto before = samples(0);
    r->a();
    EXPECT(samples(0) != before);
    if (!undo) return;
    r->s.sampleEditor.stretchOpen = false;
    SampleRow row{}; int col = 0;
    se_find_op(SampleOp::UNDO, row, col);
    se_cursor(*r, row, col);
    r->a();
    EXPECT(samples(0) == before);
}

// A file browser over a folder of one sub-folder and two samples; the cursor on `name`.
std::unique_ptr<Rig> browser() {
    fsys::remove_all(g_dir + "/Samples");
    fsys::create_directories(g_dir + "/Samples");
    return at(HelpTopic::SCREEN_FILE_BROWSER);
}
bool browse_to(Rig& r, const std::string& name) {
    FileBrowserState& b = r.s.fileBrowser;
    for (int i = 0; i < static_cast<int>(b.items.size()); ++i) {
        const std::string& p = b.items[static_cast<size_t>(i)].path;
        if (p.size() > name.size() && p.compare(p.size() - name.size(), name.size(), name) == 0) { b.cursor = i; return true; }
    }
    return false;
}

void check_browser(const Line& line) {
    const std::string& t = line.text;
    auto r = browser();
    EXPECT(screen_is(*r, ScreenType::FILE_BROWSER));
    FileBrowserState& b = r->s.fileBrowser;
    if (starts(t, "↑/↓ move")) {
        const int c = b.cursor;
        r->tap(Button::DPAD_DOWN); EXPECT(b.cursor == c + 1);
        r->tap(Button::DPAD_UP);   EXPECT(b.cursor == c);
        r->tap(Button::DPAD_RIGHT); EXPECT(b.cursor > c);
        r->tap(Button::DPAD_LEFT);  EXPECT(b.cursor == c);
    } else if (t == "A open folder or pick file") {
        EXPECT(browse_to(*r, "/more"));
        r->a(); EXPECT(b.currentDirectory == g_dir + "/Samples/more");
        r->chord(Button::R_SHIFT, Button::DPAD_LEFT);
        EXPECT(browse_to(*r, "/snare.wav"));
        r->a(); EXPECT(screen_is(*r, ScreenType::INSTRUMENT) && r->ins().sampleFilePath.has_value());
    } else if (t == "START hear a sample") {
        EXPECT(browse_to(*r, "/snare.wav"));
        r->quiet(); r->start(); EXPECT(r->run(100) > 0.01f);
    } else if (starts(t, "R+← folder up")) {
        EXPECT(browse_to(*r, "/more"));
        r->a();
        r->chord(Button::R_SHIFT, Button::DPAD_LEFT); EXPECT(b.currentDirectory == g_dir + "/Samples");
        const FileSortMode m = b.sortMode;
        r->chord(Button::R_SHIFT, Button::DPAD_UP);   EXPECT(b.sortMode != m);
        r->chord(Button::R_SHIFT, Button::DPAD_DOWN); EXPECT(b.sortMode == m);
    } else if (t == "L+B mark files, B copy") {
        EXPECT(browse_to(*r, "/kick.wav"));
        r->chord(Button::L_SHIFT, Button::B); EXPECT(b.selectionMode);
        r->b(); EXPECT(!b.selectionMode && b.fileClipboard.size() == 1 && !b.fileClipboardIsCut);
    } else if (t == "L+A cut, or paste here") {
        EXPECT(browse_to(*r, "/kick.wav"));
        r->chord(Button::L_SHIFT, Button::B);
        r->chord(Button::L_SHIFT, Button::A); EXPECT(b.fileClipboardIsCut && b.fileClipboard.size() == 1);
        EXPECT(browse_to(*r, "/more"));
        r->a();
        r->chord(Button::L_SHIFT, Button::A); EXPECT(fsys::exists(g_dir + "/Samples/more/kick.wav"));
    } else if (t == "SELECT+A rename") {
        EXPECT(browse_to(*r, "/kick.wav"));
        r->chord(Button::SELECT, Button::A); EXPECT(r->s.qwerty.isOpen && r->s.qwerty.text == "kick");
    } else if (t == "SELECT+B delete it or marked") {
        EXPECT(browse_to(*r, "/kick.wav"));
        r->chord(Button::SELECT, Button::B); EXPECT(b.mode == BrowserMode::DELETE);
        r->a(); EXPECT(!fsys::exists(g_dir + "/Samples/kick.wav"));
        EXPECT(browse_to(*r, "/snare.wav"));
        r->chord(Button::L_SHIFT, Button::B);
        r->chord(Button::SELECT, Button::B);
        r->a(); EXPECT(!fsys::exists(g_dir + "/Samples/snare.wav"));
    } else if (t == "SELECT+R new folder") {
        r->chord(Button::SELECT, Button::R_SHIFT); EXPECT(r->s.qwerty.isOpen);
        r->start(); EXPECT(fsys::exists(g_dir + "/Samples/NEW FOLDER"));
    } else {
        EXPECT(!"a browser line with no check");
    }
}

// The GET row: A opens the address and shows it; A or B takes it away.
void check_get(const Line& line) {
    auto r = at(line.topic);
    FileBrowserState& b = r->s.fileBrowser;
    std::vector<std::string> opened;
    r->d->openUrl = [&opened](const std::string& url) { opened.push_back(url); };
    r->a();
    EXPECT(opened == std::vector<std::string>{GET_SAMPLES_URL} && b.mode == BrowserMode::GET_LINK);
    if (line.text == "A open the page") return;
    r->a(); EXPECT(b.mode == BrowserMode::NORMAL && screen_is(*r, ScreenType::FILE_BROWSER));
    r->a(); r->b(); EXPECT(b.mode == BrowserMode::NORMAL && screen_is(*r, ScreenType::FILE_BROWSER));
    EXPECT(opened.size() == 2);
}

// SAVE on a cell raises the keyboard; START writes, SELECT does not.
void check_keyboard(const Line& line, bool save) {
    {
        auto r = at(line.topic);
        r->a(); EXPECT(r->s.qwerty.isOpen);
        r->tap(Button::SELECT); EXPECT(!r->s.qwerty.isOpen);
    }
    auto r = at(line.topic);
    r->a();
    const std::string before = snapshot(*r);
    const auto files = [] {
        std::set<std::string> out;
        for (const auto& e : fsys::recursive_directory_iterator(g_dir)) out.insert(e.path().string());
        return out;
    };
    const auto had = files();
    r->s.qwerty.text = "ZZTEST";
    r->start(); EXPECT(!r->s.qwerty.isOpen);
    if (save) EXPECT(files().size() > had.size());
    else      EXPECT(snapshot(*r) != before || r->s.sampleEditor.sampleName == "ZZTEST");
    for (const std::string& f : files())
        if (had.count(f) == 0) fsys::remove(f);
}

// A opens an editor over the screen; B closes it.
void check_opens(const Line& line, const std::function<bool(Rig&)>& up, bool closes = true) {
    auto r = at(line.topic);
    r->a();
    EXPECT(up(*r));
    if (!closes) return;
    r->b();
    EXPECT(!up(*r));
}

bool sounds_on_a_start(Rig& r) {
    r.quiet();
    r.wait();
    r.down(Button::A); r.down(Button::START);
    const float peak = r.run(200);
    r.up(Button::START); r.up(Button::A);
    return peak > 0.001f;
}

void playing_from(const Line& line, Rig& r, bool song, int songRow, int chainRow) {
    r.run(30);
    const int track = std::max(0, r.s.songCursor.column - 1);
    const auto ph = r.host.playheads(track);
    EXPECT(r.host.is_playing());
    EXPECT(r.host.playing_song() == song);
    if (songRow >= 0) EXPECT(ph.songRow == songRow);
    if (chainRow >= 0) EXPECT(ph.chainRow == chainRow);
}

// Song rows 0..3 and chain rows 0..3 filled, the cursor on row 2 of both.
void long_song(Rig& r) {
    r.p().tracks[0].chainRefs = {0, 0, 0, 0};
    for (int i = 0; i < 4; ++i) r.p().chains[0].phraseRefs[static_cast<size_t>(i)] = 0;
    r.s.songCursor  = {2, 1};
    r.s.chainCursor = {2, 1};
}

void select_two(Rig& r) {
    r.chord(Button::L_SHIFT, Button::B);
    r.tap(Button::DPAD_DOWN);
}

// ─── The lines about A alone, and the double tap ─────────────────────────────────────────────────

bool check_a_line(const Line& line) {
    const std::string& t  = line.text;
    const HelpTopic    tp = line.topic;
    using T = HelpTopic;

    if (t == "Tap A twice: new chain" || t == "Tap A twice: new phrase") {
        auto r = at(tp);
        r->tap(Button::DPAD_DOWN);
        r->wait(); r->tap(Button::A); r->tap(Button::A);
        const int got = t == "Tap A twice: new chain" ? r->p().tracks[0].chainRefs.at(1)
                                                      : r->p().chains[0].phraseRefs[1];
        EXPECT(got > 0);
        return true;
    }
    if (t == "Tap A twice: new instrument") {
        auto r = at(tp);
        r->s.phraseCursor = {4, 1};
        r->wait(); r->tap(Button::A); r->tap(Button::A);
        EXPECT(r->p().phrases[0].steps[4].instrument > 0);
        return true;
    }
    if (t == "A on -- put last chain" || t == "A put last chain") {
        auto r = at(tp);
        r->s.songCursor = {1, 1};
        r->a();
        EXPECT(r->p().tracks[0].chainRefs.size() > 1 && r->p().tracks[0].chainRefs[1] == r->s.lastEditedChain);
        return true;
    }
    if (t == "A on -- put last phrase" || t == "A put last phrase") {
        auto r = at(tp);
        r->s.chainCursor = {1, 1};
        r->a();
        EXPECT(r->p().chains[0].phraseRefs[1] == r->s.lastEditedPhrase);
        return true;
    }
    if (t == "A on --- put last note" || t == "A put last note") {
        auto r = at(tp);
        r->s.phraseCursor = {4, 1};
        r->a();
        EXPECT(!(r->p().phrases[0].steps[4].note == songcore::Note::EMPTY()));
        return true;
    }
    if (t == "A on --- repeat last one" || t == "A put last command") {
        auto r = at(tp);
        fill_if_empty(*r);
        r->aRight();   // the command now remembered
        const long last = read(*r).v;
        r->tap(Button::DPAD_DOWN); r->tap(Button::DPAD_DOWN);
        EXPECT(read(*r).empty);
        r->a();
        EXPECT(!read(*r).empty && read(*r).v == last);
        return true;
    }
    if (t == "A on --: add even step" || t == "A add even step" || t == "A on -- add step of 0C") {
        auto r = at(tp);
        r->s.grooveCursor = {0, 1};
        while (!read(*r).empty && r->s.grooveCursor.row < 15) r->tap(Button::DPAD_DOWN);
        EXPECT(read(*r).empty);
        r->a();
        EXPECT(!read(*r).empty);
        if (t == "A on -- add step of 0C") EXPECT(read(*r).v == 0x0C);
        return true;
    }

    if (t == "Hold A: hear it (NOTE PREV)") {
        auto r = at(tp);
        r->s.settings.notePreviewEnabled = true;
        r->quiet(); r->wait();
        r->down(Button::A);
        const float peak = r->run(100);
        r->up(Button::A);
        EXPECT(peak > 0.001f);
        return true;
    }
    if (t == "Hold A: see its name") {
        auto r = at(tp);
        Canvas canvas;
        r->wait();
        r->down(Button::A);
        EXPECT(!held_value_hint(canvas, r->s).head.empty());
        r->up(Button::A);
        return true;
    }
    if (t == "A pick from the list") {
        check_opens(line, [](Rig& r) { return r.s.instrumentPicker.isOpen; });
        return true;
    }

    if (t == "A open EQ editor" || t == "A on EQ row: open editor") {
        auto r = at(tp);
        if (t == "A on EQ row: open editor") r->s.effectsCursorRow = EffectModule::ROW_REV_EQ;
        r->a(); EXPECT(r->s.eq.isOpen);
        r->b(); EXPECT(!r->s.eq.isOpen);
        return true;
    }
    if (t == "A on EQ slot: open editor") {
        auto r = at(tp);
        r->s.sampleEditor.fxType = SampleEditorModule::FX_EQ;
        r->a(); EXPECT(r->s.eq.isOpen);
        return true;
    }
    if (t == "A on TSTRETCH: open settings") {
        auto r = at(tp);
        r->s.sampleEditor.fxType = SampleEditorModule::FX_SYNC;
        r->s.sampleEditor.syncType = SampleEditorModule::SYNC_TSTRETCH;
        r->a(); EXPECT(r->s.sampleEditor.stretchOpen);
        return true;
    }
    if (t == "A open reverb settings, B close" || t == "A open delay settings, B close" ||
        t == "A open bus settings, B close") {
        check_opens(line, [](Rig& r) { return r.s.sendEditor.isOpen; });
        return true;
    }
    if (t == "A open theme editor") {
        check_opens(line, [](Rig& r) { return r.s.themeEditor.isOpen; });
        return true;
    }
    if (t == "A open sample editor") {
        auto r = at(tp);
        r->synth_instrument(0, songcore::InstrumentType::SAMPLER);
        r->host.load_sample(0, write_sample("kick.wav"));
        r->a(); EXPECT(screen_is(*r, ScreenType::SAMPLE_EDITOR));
        return true;
    }
    if (t == "A open SETTINGS") { auto r = at(tp); r->a(); EXPECT(screen_is(*r, ScreenType::SETTINGS)); return true; }
    if (t == "A open MIDI")     { auto r = at(tp); r->a(); EXPECT(screen_is(*r, ScreenType::MIDI)); return true; }
    if (t == "A open list") {
        auto r = at(tp);
        r->a(); EXPECT(screen_is(*r, ScreenType::MIDI_MAP));
        return true;
    }
    if (t == "A open list, ↑/↓ pick, A add") {
        auto r = at(tp);
        const int bus = r->s.mixerCursorColumn;
        r->a(); EXPECT(r->s.confirm.is_open());
        r->tap(Button::DPAD_DOWN); EXPECT(r->s.confirm.arg == 1);
        r->tap(Button::DPAD_UP);   EXPECT(r->s.confirm.arg == 0);
        r->tap(Button::DPAD_DOWN);
        r->a(); EXPECT(!r->s.confirm.is_open() && songcore::bus_exists(r->p(), bus));
        return true;
    }
    if (t == "A remove, A yes, B no") {
        auto r = at(tp);
        const int bus = effects_row_bus(r->s.effectsCursorRow);
        r->a(); EXPECT(r->s.confirm.is_open());
        r->b(); EXPECT(!r->s.confirm.is_open() && songcore::bus_exists(r->p(), bus));
        r->a(); r->a(); EXPECT(!songcore::bus_exists(r->p(), bus));
        return true;
    }
    if (t == "A open list of models") { check_opens(line, [](Rig& r) { return r.s.macroModelPicker.isOpen; }); return true; }
    if (t == "A open list of voices") {
        auto r = at(tp);
        r->host.load_soundfont(0, write_soundfont("two.sf2"));
        r->d->set_now(static_cast<long long>(r->now));
        r->s.sfPresetCount = static_cast<int>(r->host.sf_preset_names(0).size());
        EXPECT(r->s.sfPresetCount == 20);
        r->a(); EXPECT(r->s.sfPresetPicker.isOpen);
        r->b(); EXPECT(!r->s.sfPresetPicker.isOpen);
        return true;
    }
    if (t == "A open patch browser" || t == "A there: pick, open a folder" || t == "R+← there: back out" ||
        t == "B there: switch to this folder") {
        const std::string root = g_dir + "/Instruments";
        auto r = at(tp);
        r->a(); EXPECT(r->s.folderPicker.isOpen);
        FolderPickerState& p = r->s.folderPicker;
        if (t == "A open patch browser") return true;
        p.cursor = 0;
        for (int i = 0; i < p.count(); ++i)
            if (p.entries[static_cast<size_t>(i)].kind == FolderPickerEntry::Kind::FOLDER) { p.cursor = i; break; }
        const std::string top = p.dir;
        r->a(); EXPECT(p.dir != top);
        if (t == "R+← there: back out") {
            r->chord(Button::R_SHIFT, Button::DPAD_LEFT);
            EXPECT(p.dir == top);
        }
        if (t == "B there: switch to this folder") {
            const std::string dir = p.dir, patch = r->ins().fm.patchFile;
            r->b();
            EXPECT(!p.isOpen && r->ins().fm.patchFile != patch);
        }
        return true;
    }
    if (t == "A on SAVE or LOAD: press" || t == "A on SAVE, LOAD: preset file") {
        const bool scale = t == "A on SAVE or LOAD: press";
        auto r = at(tp);
        if (scale) r->s.scaleCursor = {SCALE_NAME_ROW, SCALE_NAME_COL_SAVE};
        else       r->s.effectsCursorRow = EffectModule::ROW_REV_SAVE;
        r->a(); EXPECT(r->s.qwerty.isOpen);
        r->tap(Button::SELECT);
        if (scale) r->s.scaleCursor = {SCALE_NAME_ROW, SCALE_NAME_COL_LOAD};
        else       r->s.effectsCursorRow = EffectModule::ROW_REV_LOAD;
        r->a(); EXPECT(screen_is(*r, ScreenType::FILE_BROWSER));
        return true;
    }
    if (t == "A on TIME: note sync on/off" || t == "A free time or note sync") {
        auto r = at(tp);
        r->s.effectsCursorRow = EffectModule::ROW_DLY_TIME;
        const bool was = r->p().delay.sync;
        r->a(); EXPECT(r->p().delay.sync != was);
        r->a(); EXPECT(r->p().delay.sync == was);
        return true;
    }

    // ── files ──
    if (t == "A open file browser") {
        auto r = at(tp);
        r->a(); EXPECT(screen_is(*r, ScreenType::FILE_BROWSER));
        r->b(); EXPECT(!screen_is(*r, ScreenType::FILE_BROWSER));
        return true;
    }
    if (t == "A there: load, B: back" || t == "A load this groove") {
        // Save what the cell loads through its own SAVE, or make the file, then load it.
        auto r = at(tp);
        if (t == "A load this groove" && tp != T::GROOVE_LOAD) return false;
        const ScreenType from = r->s.currentScreen;
        r->a(); EXPECT(screen_is(*r, ScreenType::FILE_BROWSER));
        const std::string dir = r->s.fileBrowser.currentDirectory;
        r->b(); EXPECT(screen_is(*r, from));
        std::string file, text;
        switch (tp) {
            case T::INST_SOURCE_LOAD: case T::SE_LOAD: file = dir + "/load.wav"; break;
            case T::INST_PRESET_LOAD: file = dir + "/load.pti"; break;
            case T::PROJECT_LOAD:     file = dir + "/load.ptp"; break;
            case T::SCALE_LOAD:       file = dir + "/load.pts"; break;
            case T::GROOVE_LOAD:      file = dir + "/load.ptg"; break;
            case T::THEME_LOAD:       file = dir + "/load.ptt"; break;
            case T::FX_REVERB_LOAD:   file = dir + "/load.ptr"; break;
            case T::FX_DELAY_LOAD:    file = dir + "/load.ptd"; break;
            default: return false;
        }
        fsys::create_directories(dir);
        auto made = at(tp);
        if (tp == T::INST_SOURCE_LOAD || tp == T::SE_LOAD) {
            std::vector<float> w(2000, 0.25f);
            songcore::write_wav(file, w, w, 44100, {}, 2, 16, false);
        } else if (tp == T::INST_PRESET_LOAD) {
            made->synth_instrument(0, songcore::InstrumentType::POLY);
            save_instrument_preset(made->host, made->fs, 0, file);
        } else if (tp == T::PROJECT_LOAD) {
            made->p().tempo = 99;
            text = songcore::serialize_project(made->p());
        } else if (tp == T::SCALE_LOAD) {
            made->p().scales[0].name = "LOADED";
            save_scale_file(made->fs, file, made->p().scales[0]);
        } else if (tp == T::GROOVE_LOAD) {
            made->p().grooves[0].name = "LOADED";
            save_groove_file(made->fs, file, made->p().grooves[0]);
        } else if (tp == T::THEME_LOAD) {
            Theme theme = made->s.theme;
            theme.name = "LOADED";
            save_theme_file(made->fs, file, theme);
        } else if (tp == T::FX_REVERB_LOAD) {
            made->p().reverb.decay = 0x11;
            save_reverb_file(made->fs, file, reverb_cells_of(made->p()));
        } else {
            made->p().delay.feedback = 0x11;
            save_delay_file(made->fs, file, delay_cells_of(made->p()));
        }
        if (!text.empty()) made->fs.write_file(file, text);
        r->a();
        EXPECT(browse_to(*r, "/" + fsys::path(file).filename().string()));
        const std::string before = snapshot(*r);
        const int length = g_engine->getSampleLength(0);
        r->a();
        EXPECT(!screen_is(*r, ScreenType::FILE_BROWSER));
        if (tp == T::INST_SOURCE_LOAD || tp == T::SE_LOAD) EXPECT(g_engine->getSampleLength(0) != length);
        else EXPECT(snapshot(*r) != before);
        fsys::remove(file);
        return true;
    }
    if (t == "A on empty name: load file" || t == "A on empty slot: load file") {
        auto r = at(tp);
        r->s.currentScreen = ScreenType::INST_POOL;
        r->s.currentInstrument = 7; r->s.poolCursorColumn = 0;
        r->a(); EXPECT(screen_is(*r, ScreenType::FILE_BROWSER));
        return true;
    }
    if (t == "START there: hear a sample") {
        auto r = at(tp);
        write_sample("kick.wav");
        r->a(); EXPECT(screen_is(*r, ScreenType::FILE_BROWSER));
        EXPECT(browse_to(*r, "/kick.wav"));
        r->quiet(); r->start(); EXPECT(r->run(100) > 0.01f);
        return true;
    }

    // ── the sample editor's buttons ──
    if (t == "A apply, UNDO reverts" || t == "A crop, UNDO reverts" || t == "A cut, UNDO reverts" ||
        t == "A delete, UNDO reverts" || t == "A paste, UNDO reverts" || t == "A repeat it, UNDO reverts") {
        check_sample_op(line, true);
        return true;
    }
    if (t == "A undo last edit") { check_sample_op(line, false); return true; }
    if (t == "A copy") {
        auto r = at(tp);
        se_select_middle(*r);
        const auto before = samples(0);
        r->a();
        SampleRow row{}; int col = 0;
        se_find_op(SampleOp::PASTE, row, col);
        se_cursor(*r, row, col);
        r->a();
        EXPECT(samples(0).size() > before.size());
        return true;
    }
    if (t == "A cut at playhead (MANUAL)") {
        auto r = at(tp);
        SampleEditorState& se = r->s.sampleEditor;
        se_cursor(*r, SampleRow::SLICE, 0);
        for (int i = 0; i < 4 && se.sliceMethod != SampleEditorModule::SLICE_MANUAL; ++i) r->aRight();
        se_cursor(*r, SampleRow::SLICE_AT, 0);
        const size_t had = slice_marks(se).size();
        r->start(); r->run(20); r->d->set_now(static_cast<long long>(r->now += 100));
        r->a();
        EXPECT(slice_marks(se).size() == had + 1);
        return true;
    }
    if (t == "A save, asks for a new name") {
        auto r = at(tp);
        r->a(); EXPECT(r->s.qwerty.isOpen);
        return true;
    }
    if (t == "A overwrite, no undo") {
        auto r = at(tp);
        se_select_middle(*r);
        const std::string path = r->s.sampleEditor.sampleFilePath;
        const auto size = fsys::file_size(path);
        SampleRow row{}; int col = 0;
        const auto back = std::make_pair(r->s.sampleEditor.cursorRow, r->s.sampleEditor.cursorCol);
        se_find_op(SampleOp::CROP, row, col);
        se_cursor(*r, row, col); r->a();
        se_cursor(*r, back.first, back.second); r->a();
        EXPECT(fsys::file_size(path) < size);
        return true;
    }
    if (t == "A chop") {
        auto r = at(tp);
        const auto count = [] {
            size_t n = 0;
            for (const auto& e : fsys::recursive_directory_iterator(g_dir)) n += e.is_regular_file();
            return n;
        };
        r->s.sampleEditor.sliceMethod = SampleEditorModule::SLICE_DIVIDE;
        r->s.sampleEditor.sliceDivisions = 4;
        se_cursor(*r, SampleRow::SLICE, 0); r->aRight(); r->aLeft();
        se_cursor(*r, SampleRow::FILE, 3);
        const size_t had = count();
        r->a();
        EXPECT(count() > had);
        return true;
    }
    if (t == "A or START play, again stop") {
        for (Button with : {Button::A, Button::START}) {
            auto r = at(tp);
            r->quiet(); r->wait();
            r->tap(with); EXPECT(r->run(30) > 0.001f);
            r->wait(); r->tap(with); r->run(30); EXPECT(r->run(100) < 0.001f);
        }
        return true;
    }

    // ── PROJECT and SETTINGS buttons ──
    if (t == "A press button") {
        auto r = at(tp);
        if (tp == T::SCREEN_PROJECT) r->s.projectCursor = {static_cast<int>(ProjectRow::PROJECT), 3};
        else se_cursor(*r, SampleRow::NAME, 0);
        if (tp == T::SCREEN_PROJECT) r->s.projectVersion = 1;
        r->a();
        EXPECT(r->s.confirm.is_open() || r->s.qwerty.isOpen);
        return true;
    }
    if (t == "A press THEME or TEMPLATE") {
        auto r = at(tp);
        r->s.settingsCursor = {static_cast<int>(SettingsRow::THEME), 1};
        r->a(); EXPECT(r->s.themeEditor.isOpen);
        r->b();
        r->s.settingsCursor = {static_cast<int>(SettingsRow::TEMPLATE), 1};
        r->s.statusMessage.clear();
        r->a(); EXPECT(!r->s.statusMessage.empty());
        return true;
    }
    if (t == "A save") {
        auto r = at(tp);
        r->p().name = "SAVED";
        r->a(); EXPECT(fsys::exists(r->fs.projects_directory() + "/SAVED.ptp"));
        return true;
    }
    if (t == "A new song") {
        auto r = at(tp);
        r->s.projectVersion = 1;
        r->a(); r->a();
        EXPECT(r->p().tracks[0].chainRefs.empty() || r->p().tracks[0].chainRefs[0] == -1);
        return true;
    }
    if (t == "A clean, asks first") {
        auto r = at(tp);
        r->p().phrases[9].steps[0].note = songcore::Note{0, 4};
        r->synth_instrument(9, songcore::InstrumentType::POLY);
        const std::string before = songcore::serialize_project(r->p());
        r->a(); EXPECT(r->s.confirm.is_open() && songcore::serialize_project(r->p()) == before);
        r->a(); EXPECT(!r->s.confirm.is_open() && songcore::serialize_project(r->p()) != before);
        return true;
    }
    if (t == "A save template" || t == "A clear template") {
        auto r = at(tp);
        r->a(); EXPECT(r->s.statusSuccess && !r->s.statusMessage.empty());
        return true;
    }
    if (t == "A collect song") {
        auto r = at(tp);
        r->s.statusMessage.clear();
        r->a(); EXPECT(r->s.statusSuccess && !r->s.statusMessage.empty());
        return true;
    }
    if (t == "A quit app") {
        auto r = at(tp);
        r->s.projectVersion = r->s.savedProjectVersion = 0;
        r->a(); EXPECT(r->s.shouldQuit);
        return true;
    }
    if (t == "A tap, at least twice") {
        auto r = at(tp);
        r->p().tempo = 90;
        r->a();
        r->now += 460 - 1000;   // half a second after the first, as the beat of 120 BPM
        r->a();
        EXPECT(r->p().tempo == 120);
        if (r->p().tempo != 120) std::printf("  tempo %d\n", r->p().tempo);
        return true;
    }
    if (t == "A open, A on RENDER: start") {
        auto r = at(tp);
        r->a(); EXPECT(r->s.renderDialog.isOpen);
        for (int i = 0; i < 4; ++i) r->tap(Button::DPAD_DOWN);
        r->s.statusMessage.clear();
        r->a(); EXPECT(!r->s.renderDialog.isOpen && r->s.statusSuccess && !r->s.statusMessage.empty());
        return true;
    }

    // ── MIDI ──
    if (t == "A send" || t == "A send test note" || t == "A on PANIC or TEST: send") {
        for (MidiRow row : {MidiRow::PANIC, MidiRow::TEST}) {
            if (t == "A send" && row != MidiRow::PANIC) continue;
            if (t == "A send test note" && row != MidiRow::TEST) continue;
            auto r = at(tp);
            r->midi.openNow = true;
            r->s.midiCursor = {static_cast<int>(row), 1};
            r->a();
            EXPECT(r->s.midiStatusText == (row == MidiRow::PANIC ? "PANIC SENT" : "TEST SENT"));
            if (row == MidiRow::TEST) EXPECT(r->midi.sent == 2);
        }
        return true;
    }
    if (t == "A add line" || t == "A on last line: add one") {
        auto r = at(tp);
        r->s.midiMapCursor.row = static_cast<int>(r->p().midiMappings.size());
        const size_t had = r->p().midiMappings.size();
        r->a(); EXPECT(r->p().midiMappings.size() == had + 1);
        return true;
    }
    if (t == "A roll new palette") {
        auto r = at(tp);
        const std::string before = serialize_theme(r->s.theme);
        for (int i = 0; i < 4 && serialize_theme(r->s.theme) == before; ++i) r->a();
        EXPECT(serialize_theme(r->s.theme) != before);
        return true;
    }
    return false;
}

// ─── The check for each line ─────────────────────────────────────────────────────────────────────

// False: no check knows this line.
// The lines of the ARP screen that the general rules do not cover. False: a general rule checks it.
bool check_arp(const Line& line) {
    const std::string& t = line.text;
    static const std::map<std::string, long> RESETS = {
        {"A+B reset to UP", 0},    {"A+B reset to 50", 50},   {"A+B reset to 16TH", 0}, {"A+B reset to 63", 63},
        {"A+B reset to +1", 25},   {"A+B reset to REAL", 0},  {"A+B reset to RHYTHM", 0}, {"A+B reset to 01", 1},
        {"A+B reset to 100", 100}};
    if (const auto it = RESETS.find(t); it != RESETS.end()) { check_reset(line, it->second); return true; }
    auto r = at(line.topic);
    ArpEditorState& e = r->s.arp;
    songcore::ArpSettings& a = r->s.settings.arp;
    EXPECT(e.isOpen);
    if (line.topic == HelpTopic::ARP_RHYTHM && t == "A+B reset to 16") {
        check_reset(line, 15);   // pattern 16, read from 0
    } else if (line.topic == HelpTopic::ARP_OCTAVES && t == "A+B reset to 2") {
        check_reset(line, 1);    // two octaves, read from 0
    } else if (t == "A+B reset to 16") {
        long want = -1;
        for (size_t i = 0; i < std::size(songcore::ARP_RATES); ++i)
            if (std::string(songcore::ARP_RATES[i].name) == "16") want = static_cast<long>(i);
        check_reset(line, want);
    } else if (t == "A+B clear note") {
        r->aB();
        EXPECT(a.notes[0] < 0);
    } else if (t == "A on --- put note") {
        e.column = 3;
        r->a();
        EXPECT(a.notes[3] >= 0);
    } else if (t == "\u2190/\u2192 next note") {
        r->tap(Button::DPAD_RIGHT);
        EXPECT(e.column == 1);
        r->tap(Button::DPAD_LEFT);
        EXPECT(e.column == 0);
    } else if (t == "START hear it, again: stop" || t == "START hear it first") {
        r->tap(Button::START);
        EXPECT(r->host.is_playing() && e.previewing);
        r->wait();
        r->tap(Button::START);
        EXPECT(!r->host.is_playing());
    } else if (t == "L+\u2190/\u2192 start a note back or on" || t == "L+\u2190/\u2192 a note back or on") {
        r->chord(Button::L_SHIFT, Button::DPAD_RIGHT);
        EXPECT(a.start == 1);
        r->chord(Button::L_SHIFT, Button::DPAD_LEFT);
        EXPECT(a.start == 0);
    } else if (t == "A+\u2190/\u2192 a note back or on") {
        r->aRight();
        EXPECT(a.start == 1);
        r->aLeft();
        EXPECT(a.start == 0);
    } else if (t == "A+\u2191/\u2193 a phrase of notes") {
        r->aUp();
        EXPECT(a.start > 1);
        r->aDown();
        EXPECT(a.start == 0);
    } else if (t == "R+\u2192 carry on in next phrase" || t == "R+\u2190 go back a phrase") {
        r->chord(Button::R_SHIFT, Button::DPAD_RIGHT);
        EXPECT(r->s.currentPhrase == 1 && a.start > 0 && e.isOpen);
        if (t == "R+\u2190 go back a phrase") {
            r->chord(Button::R_SHIFT, Button::DPAD_LEFT);
            EXPECT(r->s.currentPhrase == 0 && a.start == 0 && e.isOpen);
        }
    } else if (t == "B+D-PAD switch phrase" || t == "B+\u2190/\u2192 switch phrase") {
        r->chord(Button::B, Button::DPAD_RIGHT);
        EXPECT(r->s.currentPhrase == 1 && e.isOpen);
    } else if (t == "L+A take notes of phrase") {
        r->p().phrases[0].steps[0].note = songcore::Note{2, 4};
        r->chord(Button::L_SHIFT, Button::A);
        EXPECT(a.notes[0] >= 0 && a.notes[0] != 60);
    } else if (t == "B close") {
        r->tap(Button::B);
        EXPECT(!e.isOpen);
    } else if (t == "A draw a new number") {
        const int was = a.seed;
        r->a();
        EXPECT(a.seed != was);
    } else if (t == "A write") {
        r->a();
        EXPECT(r->p().phrases[0].steps[0].note != songcore::Phrase{}.steps[0].note);
    } else {
        return false;
    }
    return true;
}

// PARAM, the panel on one step, the panel's transport and the grey FX command.
bool check_record(const Line& line) {
    const std::string& t = line.text;
    using T = HelpTopic;
    const std::string cutoff = songcore::lock_key(synth::va::engine(0), 0, songcore::ParamPart{});
    const auto        with_change = [&](HelpTopic topic) {   // a change on step 0 of the phrase
        auto r = at(topic);
        r->p().phrases[0].steps[0].locks[cutoff] = 0x21;
        return r;
    };
    const auto locks = [](Rig& r, int step) -> std::map<std::string, int>& {
        return r.p().phrases[0].steps[static_cast<size_t>(step)].locks;
    };

    if (t == "\u2192 past FX3: knobs per step") {
        auto r = at(line.topic);
        r->s.currentScreen       = ScreenType::PHRASE;
        r->s.phraseCursor.column = 9;
        r->tap(Button::DPAD_RIGHT);
        EXPECT(r->s.currentScreen == ScreenType::PARAM);
    } else if (line.topic == T::SCREEN_PARAM) {
        if (t == "A open the panel") {
            auto r = at(line.topic);
            r->a();
            EXPECT(r->s.currentScreen == ScreenType::RACK && r->s.rack.step == 0);
        } else if (t == "A+B empty the slot") {
            auto r = with_change(line.topic);
            r->aB();
            EXPECT(locks(*r, 0).empty());
        } else if (t == "L+B select, B copy") {
            auto r = with_change(line.topic);
            r->chord(Button::L_SHIFT, Button::B);
            EXPECT(r->s.selection.active);
            r->b();
            EXPECT(!r->s.selection.active && r->s.currentScreen == ScreenType::PARAM);
            r->s.paramCursor.row = 5;
            r->chord(Button::L_SHIFT, Button::A);
            EXPECT(locks(*r, 5) == locks(*r, 0) && !locks(*r, 5).empty());
        } else if (t == "L+A cut, or paste here") {
            auto r = with_change(line.topic);
            r->chord(Button::L_SHIFT, Button::B);
            r->chord(Button::L_SHIFT, Button::A);
            EXPECT(locks(*r, 0).empty());
            r->s.paramCursor.row = 3;
            r->wait();
            r->chord(Button::L_SHIFT, Button::A);
            EXPECT(locks(*r, 3).size() == 1);
        } else if (t == "SELECT+B undo" || t == "SELECT+A redo") {
            auto r = with_change(line.topic);
            r->aB();
            r->wait();
            r->chord(Button::SELECT, Button::B);
            EXPECT(locks(*r, 0).size() == 1);
            if (t == "SELECT+A redo") {
                r->wait();
                r->chord(Button::SELECT, Button::A);
                EXPECT(locks(*r, 0).empty());
            }
        } else if (t == "START play phrase") {
            auto r = at(line.topic);
            r->start();
            EXPECT(r->host.is_playing());
        } else if (t == "A+START play this step") {
            auto r = at(line.topic);
            r->quiet();
            r->wait();
            r->down(Button::A);
            r->down(Button::START);
            const float peak = r->run(200);
            r->up(Button::START);
            r->up(Button::A);
            EXPECT(peak > 0.001f);
            EXPECT(!r->host.is_playing() && r->s.currentScreen == ScreenType::PARAM);
        } else if (t == "\u2190 or B back to PHRASE") {
            for (Button way : {Button::DPAD_LEFT, Button::B}) {
                auto r = at(line.topic);
                r->tap(way);
                EXPECT(r->s.currentScreen == ScreenType::PHRASE);
            }
        } else {
            return false;
        }
    } else if (line.topic == T::SCREEN_STEP) {
        if (t == "D-PAD move") {
            auto r = at(line.topic);
            const int was = r->s.rackCursor[0];
            r->tap(Button::DPAD_RIGHT);
            EXPECT(r->s.rackCursor[0] != was);
        } else if (t == "A+D-PAD change" || t == "A+B drop the change") {
            auto r = at(line.topic);
            const auto patch = r->ins().va;
            r->aRight();
            EXPECT(locks(*r, 0).size() == 1 && r->ins().va == patch);
            if (t == "A+B drop the change") {
                r->aB();
                EXPECT(locks(*r, 0).empty() && r->ins().va == patch);
            }
        } else if (t == "START play note, or stop") {
            auto r = at(line.topic);
            r->quiet();
            r->wait();
            r->down(Button::START);
            const float peak = r->run(200);
            r->up(Button::START);
            EXPECT(peak > 0.001f);
            r->chord(Button::R_SHIFT, Button::START);
            EXPECT(r->host.is_playing());
            r->wait();
            r->tap(Button::START);
            EXPECT(!r->host.is_playing());
        } else if (t == "R+START play song") {
            auto r = at(line.topic);
            r->chord(Button::R_SHIFT, Button::START);
            EXPECT(r->host.is_playing());
        } else if (t == "B back to PARAM") {
            auto r = at(line.topic);
            r->tap(Button::B);
            EXPECT(r->s.currentScreen == ScreenType::PARAM && r->s.rack.step < 0);
        } else {
            return false;
        }
    } else if (line.topic >= T::RACK_PLAY && line.topic <= T::RACK_REDO_TAKE) {
        if (t == "A press") {
            auto r = at(line.topic);
            const auto press = [&r](RackButton b) {
                r->s.rack.button = static_cast<int>(b);
                r->a();
            };
            const RackButton own = static_cast<RackButton>(r->s.rack.button);
            const bool       history = own >= RackButton::UNDO;
            if (history) {   // one change made on step 0, for the button to act on
                r->s.currentScreen = ScreenType::PARAM;
                r->s.paramCursor   = {0, 1};
                r->a();
                r->aRight();
                r->b();
                r->s.currentScreen = ScreenType::RACK;
                r->s.rack          = {};
                EXPECT(locks(*r, 0).size() == 1);
            }
            switch (own) {
                case RackButton::PLAY:
                    press(own);
                    EXPECT(r->host.is_playing());
                    break;
                case RackButton::STOP:
                    press(RackButton::PLAY);
                    press(own);
                    EXPECT(!r->host.is_playing());
                    break;
                case RackButton::REC:
                    press(own);
                    EXPECT(r->s.rack.armed);
                    break;
                case RackButton::LOOP: {
                    const int was = r->s.settings.recordLoop;
                    press(own);
                    EXPECT(r->s.settings.recordLoop != was);
                    break;
                }
                case RackButton::UNDO:
                case RackButton::UNDO_TAKE:
                    press(own);
                    EXPECT(locks(*r, 0).empty());
                    break;
                case RackButton::REDO:
                case RackButton::REDO_TAKE:
                    press(RackButton::UNDO);
                    EXPECT(locks(*r, 0).empty());
                    press(own);
                    EXPECT(locks(*r, 0).size() == 1);
                    break;
                case RackButton::COUNT: break;
            }
        } else if (t == "\u2190/\u2192 next button") {
            auto r = at(line.topic);
            const int was = r->s.rack.button;
            r->tap(was > 0 ? Button::DPAD_LEFT : Button::DPAD_RIGHT);
            EXPECT(r->s.rack.button >= 0 && r->s.rack.button != was);
        } else if (t == "\u2191/\u2193 to the panel") {
            for (Button way : {Button::DPAD_UP, Button::DPAD_DOWN}) {
                auto r = at(line.topic);
                r->tap(way);
                EXPECT(r->s.rack.button < 0 && r->s.currentScreen == ScreenType::RACK);
            }
        } else if (t == "B back to INSTRUMENT") {
            auto r = at(line.topic);
            r->tap(Button::B);
            EXPECT(r->s.currentScreen == ScreenType::INSTRUMENT);
        } else {
            return false;
        }
    } else if (line.topic == T::FX_ON_PANEL) {
        if (t == "A+SELECT why it is grey") {
            auto r = at(line.topic);
            r->tap(Button::SELECT);
            EXPECT(r->s.helpFull);
        } else if (t == "A+D-PAD pick another") {
            auto r = at(line.topic);
            r->tap(Button::DPAD_RIGHT);
            r->up(Button::A);
            EXPECT(!r->s.fxHelper.isOpen && r->p().phrases[0].steps[0].fx[0].type != songcore::FX_FIN);
        } else {
            return false;
        }
    } else {
        return false;
    }
    return true;
}

// The lines of the synth panels and their way in that the general rules do not cover.
bool check_rack(const Line& line) {
    const std::string& t = line.text;
    Setup panel;
    const bool onPanel = rack_place(line.topic, panel);
    if (t == "A open the panel") {
        auto r = at(line.topic);
        r->a();
        EXPECT(r->s.currentScreen == ScreenType::RACK);
    } else if (t == "\u2190 leave the drawing") {
        auto r = at(line.topic);
        r->tap(Button::DPAD_LEFT);
        EXPECT(r->topic() != line.topic);
    } else if (onPanel && t == "START play note, or stop") {
        auto r = at(line.topic);
        r->quiet();
        r->wait();
        r->down(Button::START);
        const float peak = r->run(200);
        r->up(Button::START);
        EXPECT(peak > 0.001f);
        r->chord(Button::R_SHIFT, Button::START);
        EXPECT(r->host.is_playing());
        r->wait();
        r->tap(Button::START);
        EXPECT(!r->host.is_playing());
    } else if (onPanel && t == "R+START play song") {
        auto r = at(line.topic);
        r->chord(Button::R_SHIFT, Button::START);
        EXPECT(r->host.is_playing());
    } else if (onPanel && (t == "B back to INSTRUMENT" || t == "B back")) {
        auto r = at(line.topic);
        r->tap(Button::B);
        EXPECT(r->s.currentScreen == ScreenType::INSTRUMENT);
    } else if (onPanel && t == "D-PAD move") {
        auto r = at(line.topic);
        const int va = songcore::va_engine_index(r->ins().instrumentType);
        const int was = r->s.rackCursor[va];
        r->tap(Button::DPAD_RIGHT);
        EXPECT(r->s.rackCursor[va] != was);
    } else {
        return false;
    }
    return true;
}

// The lines of MIDI FEEL and its way in that the general rules do not cover.
bool check_feel(const Line& line) {
    const std::string& t = line.text;
    Setup place;
    if (t == "A open MIDI FEEL") {
        auto r = at(line.topic);
        r->a();
        EXPECT(r->s.currentScreen == ScreenType::MIDI_FEEL);
        return true;
    }
    if (!feel_place(line.topic, place)) return false;
    auto r = at(line.topic);
    const auto order = [&] {
        std::vector<int> v;
        for (const songcore::FeelDevice& d : r->p().midiFeel.devices) v.push_back(d.output * 100 + d.instrument);
        return v;
    };
    if (t == "A take the plug, again drop" || t == "A on a plug: take or drop it") {
        r->a();
        EXPECT(r->s.feelHeld >= 0);
        r->wait();
        r->a();
        EXPECT(r->s.feelHeld < 0);
    } else if (t == "\u2191/\u2193 move it" || t == "B put it back") {
        const auto was = order();
        r->a();
        r->tap(Button::DPAD_DOWN);
        EXPECT(order() != was);
        if (t == "B put it back") {
            r->tap(Button::B);
            EXPECT(order() == was && r->s.feelHeld < 0);
        }
    } else if (t == "A+B remove the box" || t == "A+B on INSTR: remove the box") {
        r->s.feelCursor.column = FEEL_COL_INST;
        r->aB();
        EXPECT(r->p().midiFeel.devices.size() == 1);
    } else if (t == "A add a box") {
        r->a();
        EXPECT(r->p().midiFeel.devices.size() == 3);
    } else if (t == "A+D-PAD change value") {
        r->s.feelCursor.column = FEEL_COL_RESPONSE;
        const long was = read(*r).v;
        r->aRight();
        EXPECT(read(*r).v != was);
    } else if (t == "A+\u2190/\u2192 SERIES or PARALLEL") {
        check_horizontal(line);
    } else if (t == "A+\u2190/\u2192 by 0.1, A+\u2191/\u2193 by 1.0") {
        check_steps(line, 1, 10);
    } else if (t == "A+\u2190/\u2192 by 0.001" || t == "A+\u2191/\u2193 by 0.100") {
        const long was = read(*r).v;
        const bool fine = t == "A+\u2190/\u2192 by 0.001";
        fine ? r->aRight() : r->aUp();
        EXPECT(read(*r).v - was == (fine ? 1 : 100));
    } else if (t == "START play song") {
        r->tap(Button::START);
        EXPECT(r->host.is_playing());
    } else if (t == "B back") {
        r->tap(Button::B);
        EXPECT(r->s.currentScreen == ScreenType::PROJECT);
    } else {
        return false;
    }
    return true;
}

// ─── BOOM and its panel ──────────────────────────────────────────────────────────────────────────

// Rows of the panel: the accent, then one per drum (ui/modules/drum_panel.h).
constexpr int BD_ROW = 1;

void check_boom(const Line& line) {
    const std::string& t  = line.text;
    const HelpTopic    tp = line.topic;
    using T = HelpTopic;

    if (t == "A open drum panel") {
        auto r = at(tp);
        r->a();
        EXPECT(r->s.currentScreen == ScreenType::BOOM);
        return;
    }
    const auto patch = [](Rig& r) -> synth::drums::Patch& { return r.ins().drum; };
    const auto step  = [](Rig& r, int i) -> songcore::PhraseStep& {
        return r.p().phrases[0].steps[static_cast<size_t>(i)];
    };

    if (t == "A add or remove a hit") {
        auto r = at(tp);
        r->s.drumCursor = {BD_ROW, DRUM_COL_STEP + 4};
        r->a();
        EXPECT(songcore::drum_step_mask(step(*r, 4), 0) == 1);
        r->a();
        EXPECT(songcore::drum_step_mask(step(*r, 4), 0) == 0);
    } else if (t == "A on a name, mute the drum" || t == "A mute or unmute") {
        auto r = at(tp);
        r->s.drumCursor = {BD_ROW, DRUM_COL_NAME};
        r->a();
        EXPECT(patch(*r).mute == 1);
        r->a();
        EXPECT(patch(*r).mute == 0);
    } else if (t == "A accent on or off") {
        auto r = at(tp);
        r->a();
        EXPECT(step(*r, 0).volume == songcore::BOOM_ACCENT_VOLUME);
        r->a();
        EXPECT(step(*r, 0).volume == songcore::BOOM_PLAIN_VOLUME);
    } else if (t == "B+←/→ other phrase") {
        auto r = at(tp);
        r->chord(Button::B, Button::DPAD_RIGHT);
        EXPECT(r->s.currentScreen == ScreenType::BOOM && r->s.currentPhrase == 1);
        r->chord(Button::B, Button::DPAD_LEFT);
        EXPECT(r->s.currentScreen == ScreenType::BOOM && r->s.currentPhrase == 0);
    } else if (t == "B back") {
        auto r = at(tp);
        r->b();
        EXPECT(r->s.currentScreen == ScreenType::INSTRUMENT);
    } else if (t == "A+START play drum") {
        // From a step and from a name: it is heard, and neither a hit nor a mute changes.
        for (int column : {DRUM_COL_STEP, DRUM_COL_STEP + 4, DRUM_COL_NAME}) {
            auto r = at(tp);
            r->s.drumCursor = {BD_ROW, column};
            const std::string before = songcore::serialize_project(r->p());
            EXPECT(sounds_on_a_start(*r));
            EXPECT(songcore::serialize_project(r->p()) == before);
        }
    } else if (t == "START play phrase, again stop") {
        auto r = at(tp);
        r->start(); r->run(30);
        EXPECT(r->host.is_playing() && !r->host.playing_song() && r->s.currentScreen == ScreenType::BOOM);
        r->start(); r->run(30);
        EXPECT(!r->host.is_playing());
    } else if (t == "A+←/→ turn a knob") {
        auto r = at(tp);
        r->s.drumCursor = {BD_ROW, DRUM_COL_KNOB};
        const int before = patch(*r).knob[0][0];
        r->aRight();
        EXPECT(patch(*r).knob[0][0] == before + 1);
        r->aLeft();
        EXPECT(patch(*r).knob[0][0] == before);
    } else if (t == "A+←/→ turn by 01" || t == "A+↑/↓ turn by 10" || t == "A+B reset to C0" ||
               t == "A+B reset to 80") {
        auto r = at(tp);
        const auto value = [&] { return tp == T::BOOM_ACCENT ? patch(*r).accent : patch(*r).level[0]; };
        const int before = value();
        if (t == "A+←/→ turn by 01") {
            r->aRight(); EXPECT(value() == before + 0x01);
            r->aLeft();  EXPECT(value() == before);
        } else if (t == "A+↑/↓ turn by 10") {
            r->aUp();    EXPECT(value() == before + 0x10);
            r->aDown();  EXPECT(value() == before);
        } else {
            r->aDown();
            r->aB();
            EXPECT(value() == (t == "A+B reset to C0" ? 0xC0 : 0x80));
        }
    } else if (t == "A+←/→ turn one step" || t == "A+B reset to 3") {
        auto r = at(tp);
        const int before = patch(*r).knob[0][0];
        r->aRight();
        EXPECT(patch(*r).knob[0][0] == before + 1);
        if (t == "A+B reset to 3") {
            r->aB();
            EXPECT(patch(*r).knob[0][0] + 1 == 3);   // the panel counts from 1
        } else {
            r->aLeft();
            EXPECT(patch(*r).knob[0][0] == before);
        }
    } else if (t == "A+←/→ flip the switch" || t == "A+B reset to the first sound") {
        auto r = at(tp);
        r->aRight();
        EXPECT(patch(*r).other != 0);
        if (t == "A+B reset to the first sound") r->aB();
        else r->aLeft();
        EXPECT(patch(*r).other == 0);
    } else {
        std::printf("NO CHECK topic %d \"%s\"\n", static_cast<int>(tp), t.c_str());
        ++g_failures;
    }
}

// ─── TABLETOP ────────────────────────────────────────────────────────────────────────────────────

namespace tt = pt::tabletop;

// The drums on step `i` of the pattern on the panel, on any of the machine's tracks.
int tt_drums(Rig& r, int i) {
    const tt::Device& d = r.s.tabletop.rig.device[0];
    int mask = 0;
    for (int t = 0; t < d.trackCount; ++t)
        if (const songcore::PhraseStep* st = tt::find_step(r.p(), d.tracks[t], r.s.tabletop.cursor().pattern, i))
            mask |= songcore::drum_step_mask(*st, d.instrument);
    return mask;
}

int muted_tracks(Rig& r) {
    int mask = 0;
    for (int t = 0; t < 8; ++t)
        if (r.p().tracks[static_cast<size_t>(t)].mute) mask |= 1 << t;
    return mask;
}

// The insert jacks, the boxes in them, and the input EQ of REV and DEL.
void check_insert(const Line& line) {
    const std::string& t  = line.text;
    const HelpTopic    tp = line.topic;
    using T = HelpTopic;
    auto       r = at(tp);
    tt::State& d = r->s.tabletop;
    EXPECT(r->topic() == tp);
    const auto jack = [&] { return tt::insert_at(r->p(), d.rig, d.insert_here()).type; };
    const bool rows = tp == T::TT_JACK_EMPTY || tp == T::TT_JACK_BOX;
    if (t == "\u2190/\u2192 pick a strip") {
        r->tap(Button::DPAD_RIGHT);
        EXPECT(d.strip == 1 && d.desk_row() == tt::DeskRow::INSERT);
        r->tap(Button::DPAD_LEFT);
        EXPECT(d.strip == 0);
    } else if (t == "\u2191/\u2193 pick a row") {
        r->tap(Button::DPAD_DOWN);
        EXPECT(d.deskRow == tt::DeskRow::TRIM);
        r->tap(Button::DPAD_UP);
        EXPECT(d.deskRow == tt::DeskRow::INSERT);
    } else if (t == "A pick a box") {
        r->a();
        EXPECT(d.screen == tt::Screen::SHELF && d.insertFor == 0 && jack() == songcore::INSERT_NONE);
    } else if (t == "A open the box") {
        r->a();
        EXPECT(d.screen == tt::Screen::INSERT && jack() == songcore::INSERT_COMP);
    } else if (t == "A+B take the box out") {
        r->aB();
        EXPECT(jack() == songcore::INSERT_NONE && d.desk() && r->p().tracks[0].insert.type == 0);
    } else if (t == "\u2191/\u2193 pick a box") {
        r->tap(Button::DPAD_DOWN);
        EXPECT(d.item == 1);
        r->tap(Button::DPAD_UP);
        EXPECT(d.item == 0);
    } else if (t == "A put it in") {
        r->tap(Button::DPAD_DOWN);
        r->a();
        EXPECT(d.screen == tt::Screen::INSERT && r->p().tracks[0].insert.type == songcore::INSERT_LIMIT);
    } else if (t == "B back to the mixer") {
        r->b();
        EXPECT(d.desk() && d.open && r->p().tracks[0].insert.type == 0);
    } else if (t == "B or R+\u2191 go back") {
        if (rows) {
            r->b();
            EXPECT(d.open && !d.desk());
            return;
        }
        r->b();
        EXPECT(d.desk() && d.open);
        r->a();
        r->chord(Button::R_SHIFT, Button::DPAD_UP);
        EXPECT(d.desk() && d.open);
    } else if (t == "START play, again stop") {
        const tt::Screen screen = d.screen;
        r->start(); r->run(30);
        EXPECT(r->host.playing_song() && d.screen == screen);
        r->start(); r->run(30);
        EXPECT(!r->host.is_playing());
    } else if (tp == T::TT_BOX_EQ) {
        const auto gain = [&] { return tt::box_value(std::as_const(r->p()), d.rack, d.boxKnob); };
        if (t == "A+\u2190/\u2192 1 dB, A+\u2191/\u2193 4 dB" || t == "A+B back to 0") {
            EXPECT(gain() == tt::EQ_FLAT);
            r->chord(Button::A, Button::DPAD_RIGHT);
            EXPECT(gain() == tt::EQ_FLAT + 10 && r->p().reverbInputEq >= 0);
            if (t == "A+B back to 0") r->aB();
            else {
                r->chord(Button::A, Button::DPAD_UP);
                EXPECT(gain() == tt::EQ_FLAT + 50);
                r->chord(Button::A, Button::DPAD_DOWN);
                r->chord(Button::A, Button::DPAD_LEFT);
            }
            EXPECT(gain() == tt::EQ_FLAT && r->p().reverbInputEq == -1 && d.screen == tt::Screen::BOX);
        } else if (t == "A move the band") {
            r->a();
            const int slot = r->p().reverbInputEq;
            EXPECT(slot >= 0 && tt::eq_slot_freq(r->p(), slot, 2) == tt::EQ_FREQS[2][1]);
        } else if (t == "\u2190/\u2192 pick a knob") {
            r->tap(Button::DPAD_RIGHT);
            EXPECT(tt::box_eq_band(r->p(), d.rack, d.boxKnob) == 1);
            r->tap(Button::DPAD_LEFT);
            r->tap(Button::DPAD_LEFT);
            EXPECT(tt::box_is_return(r->p(), d.rack, d.boxKnob));
        } else if (t == "\u2191/\u2193 knobs or sends") {
            r->tap(Button::DPAD_DOWN);
            EXPECT(d.boxRow == 1);
            r->tap(Button::DPAD_UP);
            EXPECT(d.boxRow == 0);
        } else if (t == "R+\u2190/\u2192 next or last box") {
            r->chord(Button::R_SHIFT, Button::DPAD_RIGHT);
            EXPECT(d.rack == songcore::BUS_DEL && tt::box_eq_band(r->p(), d.rack, d.boxKnob) == 2);
            r->chord(Button::R_SHIFT, Button::DPAD_LEFT);
            EXPECT(d.rack == songcore::BUS_REV);
        } else if (t == "R+\u2193 mixer") {
            r->chord(Button::R_SHIFT, Button::DPAD_DOWN);
            EXPECT(d.desk());
        } else if (t == "B or R+\u2191 back to boxes") {
            r->b();
            EXPECT(d.screen == tt::Screen::RACK);
            r->a();
            r->chord(Button::R_SHIFT, Button::DPAD_UP);
            EXPECT(d.screen == tt::Screen::RACK);
        } else {
            EXPECT(!"an input EQ line with no check");
        }
    } else {   // a box's knobs
        const int                   type = d.screen == tt::Screen::INSERT ? tt::insert_at(r->p(), d.rig, d.insertAt).type : 0;
        const songcore::InsertType* box  = songcore::insert_type(type);
        EXPECT(box != nullptr);
        if (!box) return;
        const auto value = [&] { return tt::insert_value(r->p(), d.rig, d.insertAt, d.insertKnob); };
        const int  def = box->knob[0].def, top = box->knob[0].count - 1;
        const int  big = def + 1 + 16 > top ? top : def + 17;
        if (t == "A+\u2190/\u2192 by 1, A+\u2191/\u2193 by 16" || t == "A+\u2190/\u2192 by 1, A+\u2191/\u2193 to the end" ||
            t == "A+B reset to default") {
            EXPECT(value() == def);
            r->chord(Button::A, Button::DPAD_RIGHT);
            EXPECT(value() == def + 1);
            r->chord(Button::A, Button::DPAD_UP);
            EXPECT(value() == (t == "A+\u2190/\u2192 by 1, A+\u2191/\u2193 to the end" ? top : big));
            if (t == "A+B reset to default") {
                r->aB();
                EXPECT(value() == def);
            } else {
                r->chord(Button::A, Button::DPAD_DOWN);
                const int low = std::max(0, (t == "A+\u2190/\u2192 by 1, A+\u2191/\u2193 to the end" ? top : big) - 16);
                EXPECT(value() == low);
                r->chord(Button::A, Button::DPAD_LEFT);
                EXPECT(value() == std::max(0, low - 1));
            }
            EXPECT(d.screen == tt::Screen::INSERT);
        } else if (t == "\u2190/\u2192 pick a knob") {
            r->tap(Button::DPAD_RIGHT);
            EXPECT(d.insertKnob == 1 && box->knobs > 1);
            r->tap(Button::DPAD_LEFT);
            r->tap(Button::DPAD_LEFT);
            EXPECT(d.insertKnob == box->knobs - 1);
        } else {
            std::printf("NO CHECK topic %d \"%s\"\n", static_cast<int>(tp), t.c_str());
            ++g_failures;
        }
    }
}

// The desk's help lines.
void check_desk(const Line& line) {
    const std::string& t  = line.text;
    const HelpTopic    tp = line.topic;
    auto               r  = at(tp);
    tt::State&         d  = r->s.tabletop;
    const auto ins = [&]() -> songcore::Instrument& {
        return r->p().instruments[static_cast<size_t>(tt::strip_instrument(r->p(), d.rig, d.strip))];
    };
    if (t == "\u2190/\u2192 pick a track") {
        r->tap(Button::DPAD_RIGHT);
        EXPECT(d.strip == 1);
        r->tap(Button::DPAD_LEFT);
        r->tap(Button::DPAD_LEFT);
        EXPECT(tt::is_mix_strip(d.strip));
    } else if (t == "\u2191/\u2193 pick a row") {
        const tt::DeskRow row = d.deskRow;
        const bool        top = row == tt::DeskRow::TRIM;
        r->tap(top ? Button::DPAD_DOWN : Button::DPAD_UP);
        EXPECT(d.deskRow != row);
        r->tap(top ? Button::DPAD_UP : Button::DPAD_DOWN);
        EXPECT(d.deskRow == row);
    } else if (t == "A+\u2190/\u2192 by 1, A+\u2191/\u2193 by 16" || t == "A+B reset to default") {
        // Track 1 plays the song's ACID: the knobs of the topic, else a send and the fader.
        using Row = tt::DeskRow;
        const std::vector<Row> rows = tp == HelpTopic::TT_DESK_TRIM     ? std::vector<Row>{Row::TRIM}
                                      : tp == HelpTopic::TT_DESK_FILTER ? std::vector<Row>{Row::FILTER}
                                      : tp == HelpTopic::TT_DESK_KNOB
                                          ? std::vector<Row>{Row::REV, Row::DEL, Row::PAN}
                                          : std::vector<Row>{Row::REV, Row::FADER};
        for (const Row row : rows) {
            d.strip   = 0;
            d.deskRow = row;
            const auto value = [&]() -> int {
                if (row == Row::TRIM) return ins().volume;
                if (row == Row::REV) return ins().reverbSend;
                if (row == Row::DEL) return ins().delaySend;
                if (row == Row::PAN) return ins().pan;
                if (row == Row::FILTER) return tt::filter_knob(r->p(), d.rig, ins().id);
                return r->p().tracks[0].volume;
            };
            const int def = value();
            const int way = def == 0xFF ? -1 : 1;
            r->chord(Button::A, way > 0 ? Button::DPAD_RIGHT : Button::DPAD_LEFT);
            EXPECT(value() == def + way);
            if (t == "A+B reset to default") {
                r->aB();
                EXPECT(value() == def && d.open && d.desk());
            } else {
                r->chord(Button::A, way > 0 ? Button::DPAD_UP : Button::DPAD_DOWN);
                EXPECT(value() == def + 17 * way);
                if (row == Row::FILTER) EXPECT(ins().filterType == "hp" && ins().filterCut == 34);
            }
        }
    } else if (t == "A+\u2190/\u2192/\u2191/\u2193 say why") {
        for (const Button way : {Button::DPAD_LEFT, Button::DPAD_RIGHT, Button::DPAD_UP, Button::DPAD_DOWN}) {
            const std::string before = songcore::serialize_project(r->p());
            r->s.statusMessage.clear();
            r->chord(Button::A, way);
            EXPECT(r->s.statusMessage == "EQ 03 IS YOUR OWN" && songcore::serialize_project(r->p()) == before);
        }
    } else if (t == "A+B back to OFF") {
        const std::string own = ins().filterType;
        r->chord(Button::A, Button::DPAD_DOWN);
        EXPECT(ins().filterType == "lp" && d.rig.kept.size() == 1);
        r->aB();
        EXPECT(ins().filterType == own && d.rig.kept.empty() && d.open && d.desk());
    } else if (t == "A+\u2190/\u2192 1 dB, A+\u2191/\u2193 4 dB" || t == "A+B back to 0") {
        for (const tt::DeskRow row : {tt::DeskRow::HI, tt::DeskRow::MID, tt::DeskRow::LOW}) {
            d.strip   = 0;
            d.deskRow = row;
            const int  band = tt::eq_band_of(tt::desk_knob(row));
            const auto gain = [&] { return tt::eq_gain(r->p(), ins().id, band); };
            EXPECT(gain() == tt::EQ_FLAT);
            r->chord(Button::A, Button::DPAD_RIGHT);
            EXPECT(gain() == tt::EQ_FLAT + 10 && ins().eqSlot >= 0);
            if (t == "A+B back to 0") {
                r->aB();
                EXPECT(gain() == tt::EQ_FLAT && ins().eqSlot == -1 && d.open && d.desk());
            } else {
                r->chord(Button::A, Button::DPAD_UP);
                EXPECT(gain() == tt::EQ_FLAT + 50);
                r->chord(Button::A, Button::DPAD_LEFT);
                EXPECT(gain() == tt::EQ_FLAT + 40);
                r->chord(Button::A, Button::DPAD_DOWN);
                EXPECT(gain() == tt::EQ_FLAT && ins().eqSlot == -1);
            }
        }
    } else if (t == "A+\u2190/\u2192 a little, A+\u2191/\u2193 more") {
        for (const tt::DeskRow row : {tt::DeskRow::FADER, tt::DeskRow::TRIM, tt::DeskRow::HI}) {
            d.strip   = 0;
            d.deskRow = row;
            const auto value = [&] {
                return row == tt::DeskRow::FADER  ? r->p().tracks[0].volume
                       : row == tt::DeskRow::TRIM ? ins().volume
                                                  : tt::eq_gain(r->p(), ins().id, 2);
            };
            const bool down = value() == 0xFF;
            const int  was  = value();
            r->chord(Button::A, down ? Button::DPAD_LEFT : Button::DPAD_RIGHT);
            const int little = std::abs(value() - was);
            r->chord(Button::A, down ? Button::DPAD_DOWN : Button::DPAD_UP);
            EXPECT(little > 0 && std::abs(value() - was) - little > little);
        }
    } else if (t == "A mute on or off") {
        d.strip   = 0;
        d.deskRow = tt::DeskRow::MUTE;
        r->a();
        EXPECT(muted_tracks(*r) == 1);
        r->a();
        EXPECT(muted_tracks(*r) == 0);
    } else if (t == "R+B mute, R+A solo track") {
        d.strip = 1;
        r->latch(Button::B);
        EXPECT(muted_tracks(*r) == 2);
        r->latch(Button::B);
        r->latch(Button::A);
        EXPECT(muted_tracks(*r) == (0xFF & ~2) && d.open && d.desk());
    } else if (t == "L+R unmute all") {
        r->latch(Button::A);
        EXPECT(muted_tracks(*r) != 0);
        r->chord(Button::L_SHIFT, Button::R_SHIFT);
        EXPECT(muted_tracks(*r) == 0);
    } else if (t == "START play, again stop") {
        r->start(); r->run(30);
        EXPECT(r->host.playing_song() && d.open && d.desk());
        r->start(); r->run(30);
        EXPECT(!r->host.is_playing());
    } else if (t == "L+START all tracks play it") {
        r->chord(Button::L_SHIFT, Button::START);
        r->run(30);
        EXPECT(r->host.playing_song() && r->host.live_mode() && d.desk());
    } else if (t == "B or R+\u2191 go back") {
        // From the table to the table, from a panel to that panel.
        for (const bool byB : {true, false}) {
            const auto back = [&] {
                if (byB) r->b();
                else r->chord(Button::R_SHIFT, Button::DPAD_UP);
            };
            if (!d.desk()) r->chord(Button::R_SHIFT, Button::DPAD_DOWN);
            back();
            EXPECT(d.open && d.screen == d.deskFrom && !d.desk());
            r->b();   // out, and in again by a panel
            open_panel(*r, 1);
            r->chord(Button::R_SHIFT, Button::DPAD_DOWN);
            back();
            EXPECT(d.open && d.panel() && d.device == 1);
            r->b();
            r->b();
            open_desk(*r);
        }
    } else {
        std::printf("NO CHECK topic %d \"%s\"\n", static_cast<int>(tp), t.c_str());
        ++g_failures;
    }
}

void check_table(const Line& line) {
    const std::string& t  = line.text;
    const HelpTopic    tp = line.topic;
    auto               r  = at(tp);
    tt::State&         d  = r->s.tabletop;
    const auto song = [&] { return songcore::serialize_project(r->p()); };
    const auto music = [&] {   // the song without the table
        songcore::Project p = r->p();
        p.tabletop = {};
        return songcore::serialize_project(p);
    };
    if (t == "A open a device or the mixer" || t == "A open this device") {
        r->a();
        EXPECT(d.panel() && d.device == 0);
        if (t == "A open this device") return;
        r->b();
        d.cell = d.rig.count;
        r->a();
        EXPECT(d.desk() && d.open);
    } else if (t == "A open the mixer") {
        r->a();
        EXPECT(d.desk() && d.open);
    } else if (t == "A open the shelf") {
        r->a();
        EXPECT(d.screen == tt::Screen::SHELF && d.open);
    } else if (t == "A+B take a device off") {
        d.cell = 0;
        r->a();   // a kick, then back: taking the machine off leaves it in the song
        d.cursor().step = 0;
        r->a();
        r->b();
        const std::string before = music();
        const int         count  = d.rig.count;
        r->aB();
        EXPECT(d.open && d.rig.count == count - 1 && d.rig.device[0].kind == tt::DeviceKind::ACID);
        EXPECT(music() == before && r->p().tabletop.present);
        d.cell = d.rig.count;   // the mixer stays
        r->aB();
        EXPECT(d.rig.count == count - 1);
    } else if (t == "\u2190/\u2192/\u2191/\u2193 pick a place") {
        const int n = tt::table_count(d.rig);
        d.cell = 0;
        r->tap(Button::DPAD_RIGHT);
        EXPECT(d.cell == 1);
        r->tap(Button::DPAD_LEFT);
        r->tap(Button::DPAD_LEFT);
        EXPECT(d.cell == n - 1);
        d.cell = 0;
        r->tap(Button::DPAD_DOWN);
        EXPECT(d.cell == tt::TABLE_COLUMNS);
        r->tap(Button::DPAD_UP);
        EXPECT(d.cell == 0);
    } else if (t == "R+B mute, R+A solo device") {
        d.cell = 0;   // BOOM: its track
        int mine = 0;
        for (int i = 0; i < d.rig.device[0].trackCount; ++i) mine |= 1 << d.rig.device[0].tracks[i];
        EXPECT(d.rig.device[0].trackCount == 1);
        r->latch(Button::B);
        EXPECT(muted_tracks(*r) == mine);
        r->latch(Button::B);
        EXPECT(muted_tracks(*r) == 0);
        r->latch(Button::A);
        EXPECT(muted_tracks(*r) == (0xFF & ~mine));
        r->latch(Button::A);
        EXPECT(muted_tracks(*r) == 0 && d.open);
    } else if (t == "L+R unmute all") {
        d.cell = 0;
        r->latch(Button::B);
        r->chord(Button::L_SHIFT, Button::R_SHIFT);
        EXPECT(muted_tracks(*r) == 0 && d.open);
    } else if (t == "R+\u2190 boxes, R+\u2193 mixer, R+\u2192 cables") {
            r->chord(Button::R_SHIFT, Button::DPAD_LEFT);
            EXPECT(d.screen == tt::Screen::RACK && d.open);
            r->b();
        r->chord(Button::R_SHIFT, Button::DPAD_DOWN);
        EXPECT(d.desk() && d.open);
        r->b();
        r->chord(Button::R_SHIFT, Button::DPAD_RIGHT);
        EXPECT(d.screen == tt::Screen::CABLES && d.open);
    } else if (t == "A take up this cable") {
        const std::string before = song();
        r->a();
        EXPECT(d.held == 0 && d.screen == tt::Screen::CABLES && song() == before);
    } else if (t == "A plug it in here") {
        r->tap(Button::DPAD_DOWN);
        r->a();
        EXPECT(d.held == -1 && d.rig.input[0] == 1 && d.rig.input[1] == 0);
        EXPECT(r->p().tabletop.present && r->p().tabletop.inputs.size() == 8u);
    } else if (t == "\u2191/\u2193 pick an input") {
        const int was = d.jack;
        r->tap(Button::DPAD_DOWN);
        EXPECT(d.jack == was + 1);
        r->tap(Button::DPAD_UP);
        r->tap(Button::DPAD_UP);
        EXPECT(d.jack == tt::INPUTS - 1);
    } else if (t == "A+B back to its own input") {
        if (d.held < 0) r->a();
        r->tap(Button::DPAD_DOWN);
        r->a();
        EXPECT(d.rig.input[1] == 0);
        if (tp == HelpTopic::TT_CABLE_HELD) r->a();   // in the hand again
        r->aB();
        EXPECT(d.rig.input[0] == 0 && d.rig.input[1] == 1 && d.held == -1 && d.screen == tt::Screen::CABLES);
    } else if (t == "R+\u2190 table, R+\u2193 mixer") {
        r->chord(Button::R_SHIFT, Button::DPAD_LEFT);
        EXPECT(d.screen == tt::Screen::TABLE && d.open && d.held == -1);
        r->chord(Button::R_SHIFT, Button::DPAD_RIGHT);
        r->chord(Button::R_SHIFT, Button::DPAD_DOWN);
        EXPECT(d.desk() && d.open);
    } else if (t == "B put it back") {
        r->tap(Button::DPAD_DOWN);
        r->b();
        EXPECT(d.held == -1 && d.screen == tt::Screen::CABLES && d.rig.input[0] == 0 && d.rig.input[1] == 1);
    } else if (t == "START play, again stop") {
        r->start(); r->run(30);
        EXPECT(r->host.playing_song() && r->host.live_mode() && d.open);
        r->start(); r->run(30);
        EXPECT(!r->host.is_playing());
    } else if (t == "L+START all tracks play it") {
        r->chord(Button::L_SHIFT, Button::START);
        r->run(30);
        EXPECT(r->host.playing_song() && r->host.live_mode() && d.open);
    } else if (t == "A put it on the table") {
        const std::string before = music();
        const int         count  = d.rig.count;
        r->tap(Button::DPAD_RIGHT);
        r->a();   // ACID
        EXPECT(d.screen == tt::Screen::TABLE && d.rig.count == count + 1 && d.cell == count);
        EXPECT(d.rig.device[count].kind == tt::DeviceKind::ACID && d.rig.device[count].trackCount == 1);
        EXPECT(music() == before && r->p().tabletop.present);
    } else if (t == "\u2191/\u2193 pick a device") {
        r->tap(Button::DPAD_RIGHT);
        r->tap(Button::DPAD_DOWN);
        EXPECT(d.item == 1);
        r->tap(Button::DPAD_UP);
        r->tap(Button::DPAD_UP);
        EXPECT(d.item > 1);
    } else if (t == "\u2190/\u2192 pick a kind of device") {
        r->tap(Button::DPAD_RIGHT);
        EXPECT(d.tab == 1);
        r->tap(Button::DPAD_RIGHT);
        EXPECT(d.tab == tt::SHELF_SEQS);
        r->a();
        EXPECT(tt::seq_count(d.rig) == 1 && d.screen == tt::Screen::TABLE);
        d.cell = tt::table_count(d.rig) - 1;   // back on ADD
        r->a();
        EXPECT(d.screen == tt::Screen::SHELF);
        r->tap(Button::DPAD_RIGHT);
        EXPECT(d.tab == tt::SHELF_MIXERS);
        r->tap(Button::DPAD_DOWN);
        r->a();   // LIVE 4 takes the desk's place
        EXPECT(d.live() && d.screen == tt::Screen::TABLE && r->p().tabletop.mixer == "LIVE 4");
        d.cell = tt::table_count(d.rig) - 1;
        r->a();
        r->tap(Button::DPAD_RIGHT);
        EXPECT(d.tab == tt::SHELF_BOXES);
        r->tap(Button::DPAD_RIGHT);
        EXPECT(d.tab == 0);
    } else if (t == "\u2190/\u2192 MIDI cables") {
        r->tap(Button::DPAD_RIGHT);
        EXPECT(d.screen == tt::Screen::CABLES && d.cablePage == 1);
        r->tap(Button::DPAD_LEFT);
        EXPECT(d.cablePage == 0);
    } else if (t == "B back to the table") {
        r->b();
        EXPECT(d.open && d.screen == tt::Screen::TABLE);
    } else {
        std::printf("NO CHECK topic %d \"%s\"\n", static_cast<int>(tp), t.c_str());
        ++g_failures;
    }
}

// The help lines of the sequencers: their place on the table, their screens and their MIDI cables.
void check_seq(const Line& line) {
    const std::string& t  = line.text;
    const HelpTopic    tp = line.topic;
    auto               r  = at(tp);
    tt::State&         d  = r->s.tabletop;
    const bool mini = d.seq == static_cast<int>(tt::SeqKind::MINIKEY);
    const auto sv   = [&]() -> tt::SeqView& { return d.seqView[d.seq]; };
    const auto song = [&] { return songcore::serialize_project(r->p()); };
    // The device part 1 is cabled to (ACID), and its track.
    const auto track = [&] { return d.rig.device[d.rig.seq[d.seq].part[sv().part]].tracks[0]; };
    // A part with no cable lists only what it can still do.
    if ((tp == HelpTopic::TT_SEQ_NO_CABLE || tp == HelpTopic::TT_MINI_NO_CABLE) && t == "R+\u2193 mixer") {
        r->chord(Button::R_SHIFT, Button::DPAD_DOWN);
        EXPECT(d.desk() && d.open);
        r->b();
        EXPECT(d.screen == tt::Screen::SEQ);
        return;
    }
    const auto step  = [&](int i) { return tt::find_step(r->p(), track(), d.cursor().pattern, i); };
    const auto midi  = [&](int i) {
        const songcore::PhraseStep* s = step(i);
        return s && songcore::step_has_note(*s) ? songcore::note_to_midi(s->note) : -1;
    };
    // A note on the step under the mark, put there by the buttons, the cursor left where it was.
    const auto noted = [&] {
        const tt::SeqRow row = sv().row;
        sv().row          = tt::SeqRow::STEPS;
        d.cursor().step   = 4;
        r->a();
        sv().row = row;
        r->quiet();
    };

    // ── The table and the MIDI cables ────────────────────────────────────────────────────────────
    if (tp == HelpTopic::TT_TABLE_SEQ) {
        const int  device = d.rig.seq[1].part[0];
        if (t == "A open this sequencer") {
            r->a();
            EXPECT(d.screen == tt::Screen::SEQ && d.open);
        } else if (t == "A+B take it off") {
            r->aB();
            EXPECT(tt::seq_count(d.rig) == 0 && d.open && r->p().tabletop.seqs.empty());
        } else if (t == "\u2190/\u2192/\u2191/\u2193 pick a place") {
            const int cell = d.cell;
            r->tap(Button::DPAD_RIGHT);
            EXPECT(d.cell == cell + 1);
            r->tap(Button::DPAD_LEFT);
            EXPECT(d.cell == cell);
        } else if (t == "R+B mute, R+A solo its devices") {
            int mine = 0;
            for (const int to : d.rig.seq[1].part)
                if (to >= 0) mine |= 1 << d.rig.device[to].tracks[0];
            EXPECT(mine != 0 && device >= 0);
            r->latch(Button::B);
            EXPECT(muted_tracks(*r) == mine);
            r->latch(Button::B);
            r->latch(Button::A);
            EXPECT(muted_tracks(*r) == (0xFF & ~mine) && d.open);
        } else if (t == "L+R unmute all") {
            r->latch(Button::B);
            EXPECT(muted_tracks(*r) != 0);
            r->chord(Button::L_SHIFT, Button::R_SHIFT);
            EXPECT(muted_tracks(*r) == 0);
        } else if (t == "R+\u2190 boxes, R+\u2193 mixer, R+\u2192 cables") {
            r->chord(Button::R_SHIFT, Button::DPAD_LEFT);
            EXPECT(d.screen == tt::Screen::RACK && d.open);
            r->b();
            r->chord(Button::R_SHIFT, Button::DPAD_DOWN);
            EXPECT(d.desk() && d.open);
            r->b();
            r->chord(Button::R_SHIFT, Button::DPAD_RIGHT);
            EXPECT(d.screen == tt::Screen::CABLES && d.open);
        } else if (t == "START play, again stop") {
            r->start(); r->run(30);
            EXPECT(r->host.playing_song() && d.open);
            r->start(); r->run(30);
            EXPECT(!r->host.is_playing());
        } else if (t == "L+START all tracks play it") {
            r->chord(Button::L_SHIFT, Button::START);
            r->run(30);
            EXPECT(r->host.playing_song() && r->host.live_mode() && d.open);
        } else {
            std::printf("NO CHECK topic %d \"%s\"\n", static_cast<int>(tp), t.c_str());
            ++g_failures;
        }
        return;
    }
    if (tp == HelpTopic::SCREEN_TT_MIDI || tp == HelpTopic::TT_MIDI_HELD || tp == HelpTopic::TT_MIDI_NONE) {
        const tt::Seq& quad = d.rig.seq[1];
        const int      was  = quad.part[0];
        if (t == "A take up this cable") {
            const std::string before = song();
            r->a();
            EXPECT(d.midiHeld == 0 && song() == before);
        } else if (t == "\u2191/\u2193 pick a part") {
            r->tap(Button::DPAD_DOWN);
            EXPECT(d.plug == 1);
            r->tap(Button::DPAD_UP);
            r->tap(Button::DPAD_UP);
            EXPECT(d.plug == 3);
        } else if (t == "\u2190/\u2192 mixer cables") {
            r->tap(Button::DPAD_RIGHT);
            EXPECT(d.cablePage == 0 && d.screen == tt::Screen::CABLES);
        } else if (t == "A+B pull it out") {
            r->aB();
            EXPECT(quad.part[0] == -1 && d.midiHeld == -1 && d.screen == tt::Screen::CABLES);
            EXPECT(r->p().tabletop.seqs[0].parts[0] == -1);
        } else if (t == "\u2191/\u2193 pick a device") {
            const int target = d.target;
            r->tap(Button::DPAD_DOWN);
            EXPECT(d.target == target + 1);
            r->tap(Button::DPAD_UP);
            EXPECT(d.target == target);
        } else if (t == "A plug it in here") {
            r->tap(Button::DPAD_DOWN);
            r->a();
            EXPECT(d.midiHeld == -1 && quad.part[0] != was && quad.part[0] >= 0);
        } else if (t == "R+\u2190 table, R+\u2193 mixer") {
            r->chord(Button::R_SHIFT, Button::DPAD_LEFT);
            EXPECT(d.screen == tt::Screen::TABLE && d.open && d.midiHeld == -1);
            r->chord(Button::R_SHIFT, Button::DPAD_RIGHT);
            r->chord(Button::R_SHIFT, Button::DPAD_DOWN);
            EXPECT(d.desk() && d.open);
        } else if (t == "START play, again stop") {
            r->start(); r->run(30);
            EXPECT(r->host.playing_song() && d.open);
            r->start(); r->run(30);
            EXPECT(!r->host.is_playing());
        } else if (t == "B back to the table") {
            r->b();
            EXPECT(d.open && d.screen == tt::Screen::TABLE);
        } else if (t == "B put it back") {
            r->tap(Button::DPAD_DOWN);
            r->b();
            EXPECT(d.midiHeld == -1 && d.screen == tt::Screen::CABLES && quad.part[0] == was);
        } else {
            std::printf("NO CHECK topic %d \"%s\"\n", static_cast<int>(tp), t.c_str());
            ++g_failures;
        }
        return;
    }

    // ── The sequencers' screens ──────────────────────────────────────────────────────────────────
    if (t == "A on a step: note on or off" || t == "A note on or off") {
        sv().row = tt::SeqRow::STEPS;
        d.cursor().step = 4;
        r->a();
        EXPECT(midi(4) >= 0);
        r->a();
        EXPECT(midi(4) < 0);
    } else if (t == "A+\u2190/\u2192 note down or up" || t == "A+\u2190/\u2192 1 semitone" || t == "A+\u2191/\u2193 1 octave") {
        noted();
        sv().row = tt::SeqRow::STEPS;
        const int  note   = midi(4);
        const bool octave = t == "A+\u2191/\u2193 1 octave";
        r->chord(Button::A, octave ? Button::DPAD_UP : Button::DPAD_RIGHT);
        EXPECT(midi(4) == note + (octave ? 12 : 1));
        r->chord(Button::A, octave ? Button::DPAD_DOWN : Button::DPAD_LEFT);
        EXPECT(midi(4) == note);
    } else if (t == "A+B delete, empty: note OFF") {
        sv().row = tt::SeqRow::STEPS;
        d.cursor().step = 4;
        r->aB();
        EXPECT(step(4) && songcore::note_is_off(step(4)->note));
        r->aB();
        EXPECT(step(4)->note == songcore::Note::EMPTY());
        r->a();
        r->aB();
        EXPECT(midi(4) < 0);
    } else if (t == "A+START play instrument") {
        noted();
        const std::string before = song();
        EXPECT(sounds_on_a_start(*r));
        EXPECT(song() == before);
    } else if (t == "R+\u2190/\u2192 next or last part") {
        const int was = sv().part;
        r->chord(Button::R_SHIFT, Button::DPAD_RIGHT);
        EXPECT(sv().part == (was + 1) % 4);
        r->chord(Button::R_SHIFT, Button::DPAD_LEFT);
        r->chord(Button::R_SHIFT, Button::DPAD_LEFT);
        EXPECT(sv().part == (was + 3) % 4 && d.screen == tt::Screen::SEQ);
    } else if (t == "\u2190/\u2192 pick a part") {
        const int was = sv().part;
        r->tap(Button::DPAD_RIGHT);
        EXPECT(sv().part == was + 1);
        r->tap(Button::DPAD_LEFT);
        EXPECT(sv().part == was);
    } else if (t == "B+\u2191/\u2193 next or last pattern") {
        r->chord(Button::B, Button::DPAD_UP);
        EXPECT(d.cursor().pattern == 1 && d.screen == tt::Screen::SEQ);
        r->chord(Button::B, Button::DPAD_DOWN);
        EXPECT(d.cursor().pattern == 0);
    } else if (t == "B+\u2190/\u2192 next or last 16 steps") {
        const tt::SeqRow row = sv().row;
        sv().row = tt::SeqRow::PATTERN;
        d.cursor().slot = tt::SLOT_LENGTH;
        r->chord(Button::A, Button::DPAD_UP);
        sv().row = row;
        r->chord(Button::B, Button::DPAD_RIGHT);
        EXPECT(d.cursor().page == 1 && d.screen == tt::Screen::SEQ);
        r->chord(Button::B, Button::DPAD_LEFT);
        EXPECT(d.cursor().page == 0);
    } else if (t == "START play, again stop") {
        r->start(); r->run(30);
        EXPECT(r->host.playing_song() && r->host.live_mode() && d.screen == tt::Screen::SEQ);
        r->start(); r->run(30);
        EXPECT(!r->host.is_playing());
    } else if (t == "L+START all tracks play it") {
        r->chord(Button::L_SHIFT, Button::START);
        r->run(30);
        EXPECT(r->host.playing_song() && r->host.live_mode() && d.screen == tt::Screen::SEQ);
    } else if (t == "R+B mute, R+A solo track") {
        const int mine = 1 << track();
        r->latch(Button::B);
        EXPECT(muted_tracks(*r) == mine);
        r->latch(Button::B);
        EXPECT(muted_tracks(*r) == 0);
        r->latch(Button::A);
        EXPECT(muted_tracks(*r) == (0xFF & ~mine) && d.screen == tt::Screen::SEQ);
    } else if (t == "L+R unmute all") {
        r->latch(Button::B);
        EXPECT(muted_tracks(*r) != 0);
        r->chord(Button::L_SHIFT, Button::R_SHIFT);
        EXPECT(muted_tracks(*r) == 0);
    } else if (t == "R+\u2193 mixer") {
        r->chord(Button::R_SHIFT, Button::DPAD_DOWN);
        EXPECT(d.desk() && d.open);
        r->b();
        EXPECT(d.screen == tt::Screen::SEQ);
    } else if (t == "B or R+\u2191 back to table") {
        for (const bool byB : {true, false}) {
            if (byB) r->b();
            else r->chord(Button::R_SHIFT, Button::DPAD_UP);
            EXPECT(d.screen == tt::Screen::TABLE && d.open);
            EXPECT(d.cell == tt::seq_cell(d.rig, static_cast<tt::SeqKind>(d.seq)));
            r->a();
        }
    } else if (t == "A show it, playing: queue it" || t == "A again: start it next bar") {
        d.cursor().slot = 2;
        r->a();
        EXPECT(d.cursor().pattern == 2);
        r->start(); r->run(30);
        d.cursor().slot = 3;
        r->a();
        EXPECT(r->host.live_queue(track()).armed() && r->host.live_queue(track()).targetRow == 3);
        if (t == "A again: start it next bar") {
            r->a();
            EXPECT(r->host.live_queue(track()).immediate);
        }
    } else if (t == "\u2190/\u2192 pick a pattern") {
        r->tap(Button::DPAD_RIGHT);
        EXPECT(d.cursor().slot == 1);
        r->tap(Button::DPAD_LEFT);
        EXPECT(d.cursor().slot == 0);
    } else if (t == "\u2190 patterns, \u2192 SWING") {
        r->tap(Button::DPAD_RIGHT);
        EXPECT(d.cursor().slot == tt::SLOT_SWING);
        r->tap(Button::DPAD_LEFT);
        r->tap(Button::DPAD_LEFT);
        EXPECT(d.cursor().slot == tt::PATTERNS - 1);
    } else if (t == "A+\u2190/\u2192 1 step less or more" || t == "A+\u2191/\u2193 8 steps more or less" ||
               t == "A+B back to 16 steps") {
        const auto len = [&] { return tt::cell_length(r->p(), track(), 0); };
        if (t[2] == '\xe2' && t.find("1 step") != std::string::npos) {
            r->chord(Button::A, Button::DPAD_LEFT);
            EXPECT(len() == 15);
            r->chord(Button::A, Button::DPAD_RIGHT);
            EXPECT(len() == 16);
        } else {
            r->chord(Button::A, Button::DPAD_UP);
            EXPECT(len() == 24);
            if (t == "A+B back to 16 steps") r->aB();
            else r->chord(Button::A, Button::DPAD_DOWN);
            EXPECT(len() == 16);
        }
    } else if (t == "\u2191/\u2193 pick a row") {
        const tt::SeqRow row  = sv().row;
        const bool       top  = row == tt::SeqRow::PATTERN;
        r->tap(top ? Button::DPAD_DOWN : Button::DPAD_UP);
        EXPECT(sv().row != row && d.screen == tt::Screen::SEQ);
        r->tap(top ? Button::DPAD_UP : Button::DPAD_DOWN);
        EXPECT(sv().row == row);
    } else if (t == "A+\u2190/\u2192 by 1, A+\u2191/\u2193 more") {
        noted();
        sv().knob = static_cast<int>(tt::StepKnob::VEL);
        d.cursor().step = 4;
        const int was = step(4)->volume;
        r->chord(Button::A, Button::DPAD_RIGHT);
        EXPECT(step(4)->volume == was + 1);
        r->chord(Button::A, Button::DPAD_UP);
        EXPECT(step(4)->volume == was + 17);
    } else if (t == "A+B reset to default") {
        if (mini) {   // the arpeggio's knob
            sv().knob = static_cast<int>(tt::MiniKnob::OCT);
            r->chord(Button::A, Button::DPAD_RIGHT);
            EXPECT(d.chord.smOctaves == 2);
            r->aB();
            EXPECT(d.chord.smOctaves == 1);
        } else {
            noted();
            sv().knob = static_cast<int>(tt::StepKnob::SHIFT);
            d.cursor().step = 4;
            r->chord(Button::A, Button::DPAD_RIGHT);
            EXPECT(tt::shift_of(*step(4)) == 1);
            r->aB();
            EXPECT(tt::shift_of(*step(4)) == 0);
        }
    } else if (t == "\u2190/\u2192 pick a knob") {
        const int was = sv().knob;
        r->tap(Button::DPAD_RIGHT);
        EXPECT(sv().knob == was + 1);
        r->tap(Button::DPAD_LEFT);
        EXPECT(sv().knob == was);
    } else if (t == "A switch SEQ or ARP" || t == "A+\u2190/\u2192 switch SEQ or ARP") {
        const bool byA = t[1] == ' ';
        for (const bool want : {true, false}) {
            if (byA) r->a();
            else r->chord(Button::A, want ? Button::DPAD_RIGHT : Button::DPAD_LEFT);
            EXPECT(d.arp == want);
        }
    } else if (t == "A+\u2190/\u2192 by 1, A+\u2191/\u2193 by 16") {
        sv().knob = static_cast<int>(tt::MiniKnob::GATE);
        const int was = d.chord.smGate;
        r->chord(Button::A, Button::DPAD_RIGHT);
        EXPECT(d.chord.smGate == was + 1);
        r->chord(Button::A, Button::DPAD_UP);
        EXPECT(d.chord.smGate == was + 17);
    } else if (t == "A note on this step, go on") {
        d.cursor().step = 4;
        r->a();
        EXPECT(midi(4) == 48 && d.cursor().step == 5);
    } else if (t == "A+\u2191/\u2193 octave up or down") {
        const std::string before = song();
        r->chord(Button::A, Button::DPAD_UP);
        EXPECT(d.octave == 4);
        r->chord(Button::A, Button::DPAD_DOWN);
        EXPECT(d.octave == 3 && song() == before);
    } else if (t == "\u2190/\u2192 pick a key") {
        const int was = sv().key;
        r->tap(Button::DPAD_LEFT);
        EXPECT(sv().key != was);
        r->tap(Button::DPAD_RIGHT);
        EXPECT(sv().key == was);
    } else if (t == "A key on or off") {
        r->a();
        EXPECT(d.chord.notes[0] == 48);
        r->a();
        EXPECT(!songcore::arp_has_notes(d.chord));
    } else if (t == "A+B lift all keys") {
        r->a();
        r->tap(Button::DPAD_RIGHT);
        r->a();
        EXPECT(d.chord.notes[1] == 49);
        r->aB();
        EXPECT(!songcore::arp_has_notes(d.chord) && d.screen == tt::Screen::SEQ);
    } else if (t == "A write the steps") {
        sv().key = 0;
        r->a();
        sv().key = tt::KEY_WRITE;
        r->a();
        if (r->s.confirm.is_open()) r->a();   // the steps hold notes of the synth: it asks
        EXPECT(midi(0) == 48 && midi(15) == 48 && d.screen == tt::Screen::SEQ);
    } else {
        std::printf("NO CHECK topic %d \"%s\"\n", static_cast<int>(tp), t.c_str());
        ++g_failures;
    }
}

// DRIVE's own lines: the knob of a channel, of MIX or of a box. The rest is the screen's.
bool check_drive(const Line& line) {
    const std::string& t  = line.text;
    const HelpTopic    tp = line.topic;
    auto               r  = at(tp);
    tt::State&         d  = r->s.tabletop;
    EXPECT(help_topic(r->s) == tp);
    const auto value = [&]() -> int {
        if (tp == HelpTopic::TT_BOX_DRIVE) return r->p().fxSlots[static_cast<size_t>(d.rack)].drive;
        if (tp == HelpTopic::TT_DESK_MIX_DRIVE || tp == HelpTopic::TT_LIVE_MIX_DRIVE) return r->p().masterDrive;
        if (tp == HelpTopic::TT_DESK_DRIVE) return r->p().tracks[static_cast<size_t>(d.strip_track())].drive;
        return d.rig.drive[d.channel];
    };
    if (t == "A+\u2190/\u2192 by 1, A+\u2191/\u2193 by 16" || t == "A+B drive off") {
        EXPECT(value() == 0);
        r->chord(Button::A, Button::DPAD_RIGHT);
        EXPECT(value() == 1);
        r->chord(Button::A, Button::DPAD_UP);
        EXPECT(value() == 17);
        if (tp == HelpTopic::TT_LIVE_DRIVE)   // one channel: every track of it, as one stage
            EXPECT(r->p().tracks[3].drive == 17 && r->p().tracks[4].drive == 17 &&
                   r->p().tracks[3].driveGroup == 2 && r->p().tracks[4].driveGroup == 2);
        if (t == "A+B drive off") {
            r->aB();
            EXPECT(value() == 0);
        } else {
            r->chord(Button::A, Button::DPAD_DOWN);
            r->chord(Button::A, Button::DPAD_LEFT);
            EXPECT(value() == 0);
        }
        return true;
    }
    if (t == "\u2193 go to the MIX tone") {
        r->tap(Button::DPAD_DOWN);
        EXPECT(d.desk_row() == tt::DeskRow::HI && d.strip == tt::STRIP_MIX);
        return true;
    }
    if (tp == HelpTopic::TT_DESK_MIX_DRIVE && t == "\u2190/\u2192 pick a track") {
        r->tap(Button::DPAD_RIGHT);   // past MIX: the returns
        EXPECT(d.strip == tt::STRIP_RETURN);
        r->tap(Button::DPAD_LEFT);
        EXPECT(d.strip == tt::STRIP_MIX);
        return true;
    }
    if (tp == HelpTopic::TT_BOX_DRIVE && t == "\u2190/\u2192 pick a knob") {
        r->tap(Button::DPAD_RIGHT);   // DRIVE stands before RET
        EXPECT(tt::box_is_return(r->p(), d.rack, d.boxKnob));
        r->tap(Button::DPAD_LEFT);
        EXPECT(tt::box_is_drive(r->p(), d.rack, d.boxKnob));
        return true;
    }
    return false;
}

// The help lines of LIVE 4.
void check_live(const Line& line) {
    const std::string& t  = line.text;
    const HelpTopic    tp = line.topic;
    auto               r  = at(tp);
    tt::State&         d  = r->s.tabletop;
    constexpr int BASS = 1, TRACKS = 0x18;   // ACID and MONO
    const auto acid  = [&]() -> songcore::Instrument& {
        return r->p().instruments[static_cast<size_t>(d.rig.device[1].instrument)];
    };
    const auto level = [&] { return tt::group_level(r->p(), tt::channel_tracks(r->p(), d.rig, BASS)); };
    // The value under the cursor, and its default. The screen's lines and A+B on FILTER use BASS.
    if (tp == HelpTopic::SCREEN_TT_LIVE) d.channel = BASS;
    const auto value = [&]() -> int {
        if (d.channel == tt::LIVE_MIX) {
            if (d.mixRow == tt::MixRow::TYPE) return r->p().masterBusFx;
            if (d.mixRow == tt::MixRow::DEPTH) return r->p().masterBusFx ? r->p().dustDepth : r->p().ottDepth;
            return d.mixRow == tt::MixRow::ECHO ? r->p().delay.feedback : r->p().masterVolume;
        }
        if (d.liveRow == tt::LiveRow::FILTER) return d.rig.filter[BASS];
        if (d.liveRow == tt::LiveRow::TRIM) return acid().volume;
        if (d.liveRow == tt::LiveRow::DEL) return acid().delaySend;
        if (tt::is_eq_knob(tt::live_knob(d.liveRow)))
            return tt::eq_gain(r->p(), acid().id, tt::eq_band_of(tt::live_knob(d.liveRow)));
        return d.liveRow == tt::LiveRow::REV ? acid().reverbSend : level();
    };

    if (tp == HelpTopic::TT_TABLE_LIVE) {
        check_table(line);
        return;
    }
    if (t == "A take up this cable") {
        const std::string before = songcore::serialize_project(r->p());
        r->a();
        EXPECT(d.held == 0 && d.screen == tt::Screen::CABLES && songcore::serialize_project(r->p()) == before);
    } else if (t == "A plug it in here") {
        r->tap(Button::DPAD_DOWN);   // the kick's track, from DRUMS to BASS
        r->a();
        EXPECT(d.held == -1 && d.rig.channel[0] == BASS && r->p().tabletop.channels.size() == 8u);
        EXPECT(tt::channel_tracks(r->p(), d.rig, BASS) == (TRACKS | 1u));
    } else if (t == "A+B back to its own group") {
        if (d.held < 0) r->a();
        r->tap(Button::DPAD_DOWN);
        r->a();
        EXPECT(d.rig.channel[0] == BASS);
        if (tp == HelpTopic::TT_LIVE_CABLE_HELD) r->a();
        r->aB();
        EXPECT(d.rig.channel[0] == -1 && d.held == -1 && d.screen == tt::Screen::CABLES);
    } else if (t == "B put it back") {
        r->tap(Button::DPAD_DOWN);
        r->b();
        EXPECT(d.held == -1 && d.screen == tt::Screen::CABLES && d.rig.channel[0] == -1);
    } else if (t == "\u2191/\u2193 pick a track") {
        r->tap(Button::DPAD_DOWN);
        EXPECT(d.jack == 1);
        r->tap(Button::DPAD_UP);
        r->tap(Button::DPAD_UP);
        EXPECT(d.jack == 2);   // the three tracks of the devices
    } else if (t == "\u2191/\u2193 pick a group") {
        const int was = d.target;
        r->tap(Button::DPAD_DOWN);
        EXPECT(d.target == (was + 1) % tt::CHANNELS);
        r->tap(Button::DPAD_UP);
        EXPECT(d.target == was);
    } else if (t == "\u2190/\u2192 MIDI cables" || t == "B back to the table" || t == "R+\u2190 table, R+\u2193 mixer" ||
               t == "START play, again stop" || t == "L+START all tracks play it") {
        check_table(line);
    } else if (t == "\u2190/\u2192 pick a group") {
        const int was = d.channel;
        r->tap(Button::DPAD_RIGHT);
        if (was == tt::LIVE_MIX) EXPECT(d.strip == tt::STRIP_RETURN);   // past MIX: the returns
        else EXPECT(d.channel == was + 1);
        r->tap(Button::DPAD_LEFT);
        EXPECT(d.channel == was && !tt::on_returns_page(d.strip));
        r->tap(Button::DPAD_LEFT);
        if (was == 0) EXPECT(d.strip == tt::STRIP_MIX_RETURNS);
        else EXPECT(d.channel == was - 1);
    } else if (t == "\u2191/\u2193 pick a row") {
        const bool mix = d.channel == tt::LIVE_MIX;
        const auto row = [&] { return mix ? static_cast<int>(d.mixRow) : static_cast<int>(d.liveRow); };
        const int  was = row();
        const bool top = was == 0;
        r->tap(top ? Button::DPAD_DOWN : Button::DPAD_UP);
        EXPECT(row() != was);
        r->tap(top ? Button::DPAD_UP : Button::DPAD_DOWN);
        EXPECT(row() == was);
    } else if (t == "A+\u2190/\u2192 by 1, A+\u2191/\u2193 by 16") {
        const int  was  = value();
        const bool down = was == 0xFF;   // the faders start at the top
        const int  way  = down ? -1 : 1;
        r->chord(Button::A, down ? Button::DPAD_LEFT : Button::DPAD_RIGHT);
        EXPECT(value() == was + way);
        r->chord(Button::A, down ? Button::DPAD_DOWN : Button::DPAD_UP);
        EXPECT(value() == was + 17 * way);
        if (d.channel == BASS && d.liveRow == tt::LiveRow::FILTER)
            EXPECT(acid().filterType == "hp" && acid().filterCut == 34);
        if (tp == HelpTopic::TT_LIVE_REV) {   // and DEL, its other knob
            d.liveRow     = tt::LiveRow::DEL;
            const int del = value();
            r->chord(Button::A, Button::DPAD_RIGHT);
            r->chord(Button::A, Button::DPAD_UP);
            EXPECT(value() == del + 17);
        }
    } else if (t == "A+B back to OFF" || t == "A+B reset to default" || t == "A+B all the way up" ||
               t == "A+B back to 00" || t == "A+B back to OTT") {
        if (tp == HelpTopic::TT_LIVE_REV) {   // DEL, then REV below
            d.liveRow = tt::LiveRow::DEL;
            r->chord(Button::A, Button::DPAD_UP);
            EXPECT(value() == 16);
            r->aB();
            EXPECT(value() == 0);
            d.liveRow = tt::LiveRow::REV;
        }
        const std::string own  = d.rig.device[1].instrument >= 0 ? acid().filterType : std::string();
        const int         was  = value();
        if (t == "A+B back to OTT") r->a();
        else r->chord(Button::A, was == 0xFF ? Button::DPAD_DOWN : Button::DPAD_UP);
        EXPECT(value() != was);
        r->aB();
        EXPECT(value() == was && d.open && d.desk());
        if (t == "A+B back to OFF") EXPECT(acid().filterType == own && d.rig.kept.empty());
    } else if (t == "A+\u2190/\u2192 1 dB, A+\u2191/\u2193 4 dB" || t == "A+B back to 0") {
        for (const tt::LiveRow row : {tt::LiveRow::HI, tt::LiveRow::MID, tt::LiveRow::LOW}) {
            d.liveRow = row;
            const std::vector<int> ids = tt::channel_instruments(r->p(), d.rig, BASS);
            const int              band = tt::eq_band_of(tt::live_knob(row));
            const auto all = [&](int gain) {   // every sound of the group
                for (const int id : ids)
                    if (tt::eq_gain(r->p(), id, band) != gain) return false;
                return !ids.empty();
            };
            r->chord(Button::A, Button::DPAD_RIGHT);
            EXPECT(all(tt::EQ_FLAT + 10));
            if (t == "A+B back to 0") {
                r->aB();
                EXPECT(all(tt::EQ_FLAT) && acid().eqSlot == -1 && d.open && d.desk());
            } else {
                r->chord(Button::A, Button::DPAD_UP);
                EXPECT(all(tt::EQ_FLAT + 50));
                r->chord(Button::A, Button::DPAD_LEFT);
                EXPECT(all(tt::EQ_FLAT + 40));
                r->chord(Button::A, Button::DPAD_DOWN);
                EXPECT(all(tt::EQ_FLAT) && acid().eqSlot == -1);
            }
        }
    } else if (t == "A+\u2190/\u2192 a little, A+\u2191/\u2193 more") {
        for (const tt::LiveRow row : {tt::LiveRow::FILTER, tt::LiveRow::HI}) {
            d.liveRow = row;
            const int was = value();
            r->chord(Button::A, Button::DPAD_RIGHT);
            const int little = std::abs(value() - was);
            r->chord(Button::A, Button::DPAD_UP);
            EXPECT(little > 0 && std::abs(value() - was) - little > little);
        }
    } else if (t == "A+\u2190/\u2192/\u2191/\u2193 say why") {
        for (const Button way : {Button::DPAD_LEFT, Button::DPAD_RIGHT, Button::DPAD_UP, Button::DPAD_DOWN}) {
            const std::string before = songcore::serialize_project(r->p());
            r->s.statusMessage.clear();
            r->chord(Button::A, way);
            EXPECT(r->s.statusMessage == "EQ 03 IS YOUR OWN" && songcore::serialize_project(r->p()) == before);
        }
    } else if (t == "A OTT or DUST") {
        r->a();
        EXPECT(r->p().masterBusFx == 1);
        r->a();
        EXPECT(r->p().masterBusFx == 0);
    } else if (t == "A mute on or off") {
        r->a();
        EXPECT(muted_tracks(*r) == TRACKS);
        r->a();
        EXPECT(muted_tracks(*r) == 0);
    } else if (t == "R+B mute, R+A solo group") {
        d.channel = BASS;
        r->latch(Button::B);
        EXPECT(muted_tracks(*r) == TRACKS);
        r->latch(Button::B);
        EXPECT(muted_tracks(*r) == 0);
        r->latch(Button::A);
        EXPECT(muted_tracks(*r) == (0xFF & ~TRACKS) && d.open && d.desk());
    } else if (t == "L+R unmute all") {
        d.channel = BASS;
        r->latch(Button::A);
        EXPECT(muted_tracks(*r) != 0);
        r->chord(Button::L_SHIFT, Button::R_SHIFT);
        EXPECT(muted_tracks(*r) == 0);
    } else if (t == "B or R+\u2191 go back") {
        for (const bool byB : {true, false}) {
            if (!d.desk()) r->chord(Button::R_SHIFT, Button::DPAD_DOWN);
            if (byB) r->b();
            else r->chord(Button::R_SHIFT, Button::DPAD_UP);
            EXPECT(d.open && !d.desk() && d.screen == d.deskFrom);
        }
    } else if (t == "A open the mixer") {
        r->a();
        EXPECT(d.desk() && d.live() && d.open);
    } else {
        std::printf("NO CHECK topic %d \"%s\"\n", static_cast<int>(tp), t.c_str());
        ++g_failures;
    }
}

// The help lines of CRATE's KIT and of POLY's PATCH.
void check_kit(const Line& line) {
    const std::string& t = line.text;
    auto               r = at(line.topic);
    tt::State&         d = r->s.tabletop;
    const std::string factory = g_dir + "/Samples/Factory";
    for (const tt::CrateKit& kit : tt::CRATE_KITS)
        for (const char* file : kit.file) {
            fsys::create_directories(fsys::path(factory + "/" + file).parent_path());
            fsys::copy_file(PT_SOUNDS_DIR "/Samples/Factory/" + std::string(file), factory + "/" + file,
                            fsys::copy_options::overwrite_existing);
        }
    const auto pad_file = [&](int pad) {
        const int id = d.rig.device[d.device].pads[pad];
        return id < 0 ? std::string() : r->p().instruments[static_cast<size_t>(id)].sampleFilePath.value_or("");
    };
    const auto on_kit = [&](int kit) {
        for (int pad = 0; pad < tt::CRATE_PADS; ++pad)
            if (pad_file(pad) != factory + "/" + tt::CRATE_KITS[kit].file[pad]) return false;
        return true;
    };
    if (t == "A+\u2190/\u2192 last or next kit") {
        r->chord(Button::A, Button::DPAD_RIGHT);
        EXPECT(on_kit(1));
        r->chord(Button::A, Button::DPAD_LEFT);
        EXPECT(on_kit(0));
    } else if (t == "A+B back to the first kit") {
        r->chord(Button::A, Button::DPAD_RIGHT);
        r->aB();
        EXPECT(on_kit(0) && d.open && d.panel());
    } else if (t == "\u2190/\u2192 pick a knob") {
        r->tap(Button::DPAD_LEFT);
        EXPECT(d.cursor().knob == tt::CRATE_KNOBS - 2);
        r->tap(Button::DPAD_RIGHT);
        EXPECT(d.cursor().knob == tt::CRATE_KNOBS - 1);
    } else if (t == "A+START play pad") {
        r->chord(Button::A, Button::DPAD_RIGHT);
        r->quiet();
        EXPECT(sounds_on_a_start(*r));
    } else if (t == "START play, again stop") {
        r->start(); r->run(30);
        EXPECT(r->host.is_playing() && d.open);
        r->start(); r->run(30);
        EXPECT(!r->host.is_playing());
    } else if (t == "B or R+\u2191 back to table") {
        r->b();
        EXPECT(d.open && !d.panel());
    } else {
        EXPECT(!"a KIT line with no check");
    }
    fsys::remove_all(factory);
}

void check_patch(const Line& line) {
    const std::string& t = line.text;
    auto               r = at(line.topic);
    tt::State&         d = r->s.tabletop;
    const synth::va::Engine& poly = synth::va::poly_engine();
    const auto ins = [&]() -> const songcore::Instrument& {
        return r->p().instruments[static_cast<size_t>(d.rig.device[d.device].instrument)];
    };
    if (t == "A+\u2190/\u2192 last or next patch") {
        r->chord(Button::A, Button::DPAD_RIGHT);
        r->chord(Button::A, Button::DPAD_RIGHT);
        EXPECT(songcore::va_preset(ins(), poly) == 2);
        r->chord(Button::A, Button::DPAD_LEFT);
        EXPECT(songcore::va_preset(ins(), poly) == 1);
    } else if (t == "A+B this patch again") {
        r->chord(Button::A, Button::DPAD_RIGHT);
        const int was = songcore::va_value(ins(), poly, 4);
        songcore::va_set(r->p().instruments[static_cast<size_t>(ins().id)], poly, 4, was ^ 0x11);
        r->aB();
        EXPECT(songcore::va_value(ins(), poly, 4) == was && d.open && d.panel());
    } else if (t == "A+START play instrument") {
        r->chord(Button::A, Button::DPAD_RIGHT);
        r->quiet();
        EXPECT(sounds_on_a_start(*r));
    } else if (t == "\u2192 go to RESET") {
        r->tap(Button::DPAD_RIGHT);
        EXPECT(d.cursor().row == tt::Row::RESET && d.panel());
    } else if (t == "A reset the sound") {
        const int id  = d.rig.device[d.device].instrument;
        const auto value = [&] { return tt::knob_at(r->p().instruments[static_cast<size_t>(id)], tt::DeviceKind::POLY, 0).value; };
        const int turned = value();
        r->a();
        EXPECT(r->s.confirm.is_open() && value() == turned);
        r->a();
        EXPECT(!r->s.confirm.is_open() && value() != turned && d.panel());
    } else if (t == "\u2193 go to the patterns") {
        r->tap(Button::DPAD_DOWN);
        EXPECT(d.cursor().row == tt::Row::PATTERN);
    } else if (t == "START play, again stop") {
        r->start(); r->run(30);
        EXPECT(r->host.is_playing() && d.open);
        r->start(); r->run(30);
        EXPECT(!r->host.is_playing());
    } else if (t == "B or R+\u2191 back to table") {
        r->b();
        EXPECT(d.open && !d.panel());
    } else {
        EXPECT(!"a PATCH line with no check");
    }
}

// The help lines of CRATE that are its own. False: a line every panel has.
bool check_crate(const Line& line) {
    const std::string& t  = line.text;
    const HelpTopic    tp = line.topic;
    auto               r  = at(tp);
    tt::State&         d  = r->s.tabletop;
    const auto view = [&]() -> tt::DeviceView& { return d.cursor(); };
    const auto dev  = [&]() -> const tt::Device& { return d.rig.device[d.device]; };
    const auto pad  = [&]() -> songcore::Instrument& {
        return r->p().instruments[static_cast<size_t>(dev().pads[view().pad])];
    };
    const auto step = [&](int i) {
        return tt::find_step(r->p(), tt::crate_track(dev(), view().pad), view().pattern, i);
    };
    const auto hit_on = [&](int i) {
        const songcore::PhraseStep* s = step(i);
        return s && songcore::step_has_note(*s) && s->instrument == dev().pads[view().pad];
    };
    // A pad with a sound: its instrument made, then a file loaded into it.
    const auto loaded = [&] {
        const tt::Row row = view().row;
        view().row = tt::Row::PADS;
        r->a();
        r->host.load_sample(dev().pads[view().pad], write_sample("kick.wav"));
        view().row = row;
        r->quiet();
    };
    const auto put = [&] {
        const tt::Row row = view().row;
        view().row = tt::Row::STEPS;
        r->a();
        view().row = row;
    };
    const auto value = [&] {
        return tt::crate_value(pad(), static_cast<tt::CrateKnob>(view().knob));
    };

    if (t == "A on a pad: play it" || t == "A play pad" || t == "A+START play pad") {
        loaded();
        if (t != "A+START play pad") view().row = tt::Row::PADS;
        const std::string before = songcore::serialize_project(r->p());
        if (t == "A+START play pad") {
            EXPECT(sounds_on_a_start(*r));
        } else {
            r->a();
            EXPECT(r->run(200) > 0.001f);
        }
        EXPECT(songcore::serialize_project(r->p()) == before);
    } else if (t == "A on a step: hit on or off" || t == "A hit on or off") {
        view().row  = tt::Row::STEPS;
        view().step = 4;
        r->a();
        EXPECT(hit_on(4));
        r->a();
        EXPECT(!songcore::step_has_note(*step(4)));
    } else if (t == "A+B take the hit off") {
        view().step = 4;
        const std::string before = songcore::serialize_project(r->p());
        r->aB();   // nothing there: nothing happens
        EXPECT(songcore::serialize_project(r->p()) == before);
        r->a();
        r->aB();
        EXPECT(!songcore::step_has_note(*step(4)));
    } else if (t == "A accent on or off") {
        put();
        r->a();
        EXPECT(step(0)->volume == 0x7F);
        r->a();
        EXPECT(step(0)->volume == 0x60);
    } else if (t == "START play, again stop") {
        put();
        r->quiet();
        r->start(); r->run(30);
        EXPECT(r->host.playing_song() && r->host.live_mode() && d.open && d.panel());
        r->start(); r->run(30);
        EXPECT(!r->host.is_playing());
    } else if (t == "\u2190/\u2192 pick a pad") {
        r->tap(Button::DPAD_RIGHT);
        EXPECT(view().pad == 1);
        r->tap(Button::DPAD_LEFT);
        r->tap(Button::DPAD_LEFT);
        EXPECT(view().pad == tt::CRATE_PADS - 1);
    } else if (t == "\u2193 go to its knobs") {
        r->tap(Button::DPAD_DOWN);
        EXPECT(view().row == tt::Row::KNOBS);
    } else if (t == "\u2190/\u2192 pick a knob") {
        const int was = view().knob;
        r->tap(Button::DPAD_RIGHT);
        EXPECT(view().knob == (was + 1) % tt::CRATE_KNOBS);
        r->tap(Button::DPAD_LEFT);
        EXPECT(view().knob == was);
    } else if (t == "A+\u2190/\u2192 1 note, A+\u2191/\u2193 12") {
        loaded();
        r->chord(Button::A, Button::DPAD_RIGHT);
        EXPECT(value() == 1);
        r->chord(Button::A, Button::DPAD_UP);
        EXPECT(value() == 13);
        r->chord(Button::A, Button::DPAD_DOWN);
        r->chord(Button::A, Button::DPAD_LEFT);
        EXPECT(value() == 0);
    } else if (t == "A+\u2190/\u2192 by 1, A+\u2191/\u2193 by 16") {
        loaded();
        r->chord(Button::A, Button::DPAD_RIGHT);
        EXPECT(value() == 1);
        r->chord(Button::A, Button::DPAD_UP);
        EXPECT(value() == 17);
    } else if (t == "A+B reset to default") {
        loaded();
        const int def = value();
        r->chord(Button::A, Button::DPAD_UP);
        EXPECT(value() != def);
        r->aB();
        EXPECT(value() == def && d.open && d.panel());
    } else if (t == "A+\u2190/\u2192 last or next file" || t == "A+\u2191/\u2193 next or last folder") {
        // Two folders of two files.
        for (const char* name : {"A/1.wav", "A/2.wav", "B/3.wav"}) {
            fsys::create_directories(g_dir + "/Samples/kit/" + std::string(name).substr(0, 1));
            write_sample((std::string("kit/") + name).c_str());
        }
        loaded();
        r->host.load_sample(dev().pads[0], g_dir + "/Samples/kit/A/1.wav");
        const auto file = [&] { return pad().sampleFilePath->substr(g_dir.size() + 13); };
        if (t == "A+\u2190/\u2192 last or next file") {
            r->chord(Button::A, Button::DPAD_RIGHT);
            EXPECT(file() == "A/2.wav");
            r->chord(Button::A, Button::DPAD_LEFT);
            EXPECT(file() == "A/1.wav");
        } else {
            r->chord(Button::A, Button::DPAD_UP);
            EXPECT(file() == "B/3.wav");
            r->chord(Button::A, Button::DPAD_DOWN);
            EXPECT(file() == "A/1.wav");
        }
        fsys::remove_all(g_dir + "/Samples/kit");
    } else if (t == "A+B back to the first sample") {
        const std::string kit = g_dir + "/Samples/Factory/" + tt::CRATE_KIT[0].file;
        fsys::create_directories(fsys::path(kit).parent_path());
        fsys::copy_file(PT_SOUNDS_DIR "/Samples/Factory/" + std::string(tt::CRATE_KIT[0].file), kit,
                        fsys::copy_options::overwrite_existing);
        loaded();
        EXPECT(pad().sampleFilePath->find("kick.wav") != std::string::npos);
        r->aB();
        EXPECT(*pad().sampleFilePath == kit);
        fsys::remove_all(g_dir + "/Samples/Factory");
    } else {
        return false;
    }
    return true;
}

// The REC button's own lines, and REC's button from any device panel. False: a line every panel has.
bool check_rec(const Line& line) {
    const std::string& t = line.text;
    if (line.topic != HelpTopic::TT_REC && t != "R+START record on or off") return false;
    auto           r = at(line.topic);
    tt::State&     d = r->s.tabletop;
    tt::Recorder&  rec = d.rec;
    if (line.topic == HelpTopic::TT_REC) EXPECT(help_topic(r->s) == HelpTopic::TT_REC);   // SELECT shows it here
    if (t == "R+START record on or off") {
        r->chord(Button::R_SHIFT, Button::START);
        EXPECT(rec.armed && d.open && !r->host.is_playing());
        r->chord(Button::R_SHIFT, Button::START);
        EXPECT(!rec.armed);
    } else if (t == "A record on or off") {
        r->a();
        EXPECT(rec.armed);
        r->a();
        EXPECT(!rec.armed);
    } else if (t == "A+\u2190/\u2192 notes or song rows") {
        r->chord(Button::A, Button::DPAD_RIGHT);
        EXPECT(rec.song && !rec.armed);
        r->chord(Button::A, Button::DPAD_LEFT);
        EXPECT(!rec.song);
    } else if (t == "A+\u2191/\u2193 one loop or no end") {
        r->chord(Button::A, Button::DPAD_UP);
        EXPECT(rec.loop);
        r->chord(Button::A, Button::DPAD_DOWN);
        EXPECT(!rec.loop);
    } else if (t == "A+B undo last take" || t == "L+B undo last take") {
        r->a();
        d.cursor().row = tt::Row::PADS;
        const auto music = [&] {
            songcore::Project copy = r->p();
            copy.tabletop = {};
            return songcore::serialize_project(copy);
        };
        r->a();   // step record: a hit on the step, and on
        const std::string one = music();
        EXPECT(tt_drums(*r, 0) != 0 && d.cursor().step == 1);
        d.cursor().row  = tt::Row::PATTERN;
        d.cursor().slot = tt::SLOT_REC;
        if (t[0] == 'A') r->aB();
        else r->chord(Button::L_SHIFT, Button::B);
        EXPECT(tt_drums(*r, 0) == 0 && !rec.armed && d.open && music() != one);
    } else if (t == "\u2190 SWING") {
        r->tap(Button::DPAD_LEFT);
        EXPECT(d.cursor().slot == tt::SLOT_SWING);
    } else {
        return false;
    }
    return true;
}

// The rack's and a box's lines.
bool check_box(const Line& line) {
    const std::string& t  = line.text;
    const HelpTopic    tp = line.topic;
    auto               r  = at(tp);
    tt::State&         d  = r->s.tabletop;
    const bool         rack = d.screen == tt::Screen::RACK;
    const auto type = [&](int bus) { return r->p().fxSlots[static_cast<size_t>(bus)].type; };
    const auto send = [&] { return tt::device_send(r->p(), d.rig.device[0], d.rack); };
    const auto knob = [&]() -> int { return tt::box_value(std::as_const(r->p()), d.rack, d.boxKnob); };

    if (tp == HelpTopic::TT_RACK_BOX || tp == HelpTopic::TT_RACK_FIXED || tp == HelpTopic::TT_RACK_EMPTY ||
        tp == HelpTopic::TT_BOX_KNOB || tp == HelpTopic::TT_BOX_SEND)
        EXPECT(help_topic(r->s) == tp);   // SELECT shows it here

    if (t == "A open a box, or add one") {
        r->a();
        EXPECT(d.screen == tt::Screen::BOX && d.rack == 0);
        r->b();
        d.rack = 3;
        r->a();
        EXPECT(d.screen == tt::Screen::SHELF && d.tab == tt::SHELF_BOXES);
        r->b();
        EXPECT(d.screen == tt::Screen::RACK && type(3) == songcore::BUS_EMPTY);
    } else if (t == "A open this box") {
        r->a();
        EXPECT(d.screen == tt::Screen::BOX);
    } else if (t == "A add a box here") {
        d.rack = 4;
        r->a();
        r->tap(Button::DPAD_DOWN);
        r->a();
        EXPECT(d.screen == tt::Screen::RACK && d.rack == 4 && type(4) == songcore::BUS_COMP);
    } else if (t == "A+B take a box off, it asks") {
        if (d.rig.count && !songcore::bus_exists(r->p(), 2)) {
            d.rack = 2;
            r->a(); r->a();
        }
        d.rack = 2;
        r->aB();
        EXPECT(r->s.confirm.is_open() && type(2) != songcore::BUS_EMPTY);
        r->a();
        EXPECT(!r->s.confirm.is_open() && type(2) == songcore::BUS_EMPTY && d.screen == tt::Screen::RACK);
    } else if (t == "\u2190/\u2192/\u2191/\u2193 pick a box") {
        d.rack = 1;
        r->tap(Button::DPAD_RIGHT);
        EXPECT(d.rack == 2);
        r->tap(Button::DPAD_DOWN);
        EXPECT(d.rack == 6);
        r->tap(Button::DPAD_UP);
        r->tap(Button::DPAD_LEFT);
        EXPECT(d.rack == 1);
    } else if (t == "START play, again stop") {
        r->start(); r->run(30);
        EXPECT(r->host.playing_song() && d.open);
        r->start(); r->run(30);
        EXPECT(!r->host.is_playing());
    } else if (t == "L+START all tracks play it") {
        r->chord(Button::L_SHIFT, Button::START);
        r->run(30);
        EXPECT(r->host.playing_song() && r->host.live_mode() && d.open);
    } else if (t == "R+\u2193 mixer") {
        const tt::Screen from = d.screen;
        r->chord(Button::R_SHIFT, Button::DPAD_DOWN);
        EXPECT(d.desk() && d.open);
        r->b();
        EXPECT(d.screen == from);
    } else if (t == "B or R+\u2192 back to table") {
        r->b();
        EXPECT(d.screen == tt::Screen::TABLE && d.open);
        r->chord(Button::R_SHIFT, Button::DPAD_LEFT);
        r->chord(Button::R_SHIFT, Button::DPAD_RIGHT);
        EXPECT(rack && d.screen == tt::Screen::TABLE);
    } else if (t == "A+\u2190/\u2192 by 1, A+\u2191/\u2193 by 16") {
        if (tp != HelpTopic::TT_BOX_SEND) d.boxKnob = 1;   // CUT
        const auto value = [&] { return d.boxRow == 0 ? knob() : send(); };
        const int  was   = value();
        r->chord(Button::A, Button::DPAD_RIGHT);
        EXPECT(value() == was + 1);
        r->chord(Button::A, Button::DPAD_UP);
        EXPECT(value() == was + 17);
        r->chord(Button::A, Button::DPAD_DOWN);
        r->chord(Button::A, Button::DPAD_LEFT);
        EXPECT(value() == was);
    } else if (t == "A+B reset to default") {
        if (tp != HelpTopic::TT_BOX_SEND) d.boxKnob = 1;
        const int def = knob();
        r->chord(Button::A, Button::DPAD_UP);
        r->aB();
        EXPECT(knob() == def && d.screen == tt::Screen::BOX);
    } else if (t == "A+B no send") {
        r->chord(Button::A, Button::DPAD_UP);
        EXPECT(send() == 16);
        r->aB();
        EXPECT(send() == 0);
    } else if (t == "\u2190/\u2192 pick a knob") {
        r->tap(Button::DPAD_RIGHT);
        EXPECT(d.boxKnob == 1);
        r->tap(Button::DPAD_LEFT);
        EXPECT(d.boxKnob == 0);
    } else if (t == "\u2190/\u2192 pick a device") {
        r->tap(Button::DPAD_RIGHT);
        EXPECT(d.sendKnob == 1);
        r->tap(Button::DPAD_LEFT);
        EXPECT(d.sendKnob == 0);
    } else if (t == "\u2191/\u2193 knobs or sends") {
        const int row = d.boxRow;
        r->tap(row ? Button::DPAD_UP : Button::DPAD_DOWN);
        EXPECT(d.boxRow == 1 - row);
        r->tap(row ? Button::DPAD_DOWN : Button::DPAD_UP);
        EXPECT(d.boxRow == row);
    } else if (t == "R+\u2190/\u2192 next or last box") {
        r->chord(Button::R_SHIFT, Button::DPAD_RIGHT);
        EXPECT(d.rack == 0 && d.screen == tt::Screen::BOX);
        r->chord(Button::R_SHIFT, Button::DPAD_LEFT);
        EXPECT(d.rack == 2);
    } else if (t == "B or R+\u2191 back to boxes") {
        r->b();
        EXPECT(d.screen == tt::Screen::RACK && d.open);
        r->a();
        r->chord(Button::R_SHIFT, Button::DPAD_UP);
        EXPECT(d.screen == tt::Screen::RACK);
    } else {
        return false;
    }
    return true;
}

// ORBIT: the drum machine's hits, read back from the song.
bool check_orbit(const Line& line) {
    const std::string& t  = line.text;
    const HelpTopic    tp = line.topic;
    auto               r  = at(tp);
    tt::State&         d  = r->s.tabletop;
    constexpr int      KIND = static_cast<int>(tt::SeqKind::ORBIT);
    const auto sv     = [&]() -> tt::SeqView& { return d.seqView[KIND]; };
    const auto device = [&]() -> const tt::Device& { return d.rig.device[0]; };
    const auto song   = [&] { return songcore::serialize_project(r->p()); };
    // The steps a lane's drum plays in pattern 1, a bit each.
    const auto hits = [&](int pad) {
        unsigned mask = 0;
        for (int s = 0; s < tt::BLOCK; ++s)
            if (tt::orbit_hit(r->p(), device(), tt::PAD_VOICE[pad], 0, s)) mask |= 1u << s;
        return mask;
    };
    const auto four = [&] {   // four pulses on the first ring
        const int column = sv().knob;
        sv().knob = 1;
        r->chord(Button::A, Button::DPAD_UP);
        sv().knob = column;
    };
    if (tp == HelpTopic::TT_ORBIT_VOICE || tp == HelpTopic::TT_ORBIT_KNOB || tp == HelpTopic::TT_ORBIT_NO_CABLE)
        EXPECT(help_topic(r->s) == tp);   // SELECT shows it here

    if (t == "A on a drum: play it" || t == "A play drum") {
        r->a();   // the first press may make the instrument
        const std::string before = song();
        r->quiet();
        r->a();
        EXPECT(r->run(200) > 0.001f && song() == before);
    } else if (t == "B+\u2191/\u2193 next or last pattern") {
        r->chord(Button::B, Button::DPAD_UP);
        EXPECT(d.cursor().pattern == 1);
        r->chord(Button::B, Button::DPAD_DOWN);
        EXPECT(d.cursor().pattern == 0);
    } else if (t == "START play, again stop") {
        r->start(); r->run(30);
        EXPECT(r->host.playing_song() && d.open);
        r->start(); r->run(30);
        EXPECT(!r->host.is_playing());
    } else if (t == "R+B mute, R+A solo track") {
        sv().key = 1;   // CHH: its own track
        const int mine = 1 << tt::drum_track(device(), tt::PAD_VOICE[4]);
        r->latch(Button::B);
        EXPECT(muted_tracks(*r) == mine);
        r->latch(Button::B);
        r->latch(Button::A);
        EXPECT(muted_tracks(*r) == (0xFF & ~mine) && d.open);
    } else if (t == "L+R unmute all") {
        r->latch(Button::B);
        EXPECT(muted_tracks(*r) != 0);
        r->chord(Button::L_SHIFT, Button::R_SHIFT);
        EXPECT(muted_tracks(*r) == 0);
    } else if (t == "R+\u2193 mixer") {
        r->chord(Button::R_SHIFT, Button::DPAD_DOWN);
        EXPECT(d.desk() && d.open);
        r->b();
        EXPECT(d.screen == tt::Screen::SEQ);
    } else if (t == "B or R+\u2191 back to table") {
        r->b();
        EXPECT(d.screen == tt::Screen::TABLE && d.open);
        r->a();
        r->chord(Button::R_SHIFT, Button::DPAD_UP);
        EXPECT(d.screen == tt::Screen::TABLE && d.open);
    } else if (t == "A+\u2190/\u2192 next or last drum") {
        four();
        const std::string steps = std::to_string(hits(0));
        r->chord(Button::A, Button::DPAD_RIGHT);
        EXPECT(d.rig.seq[KIND].voice[0] == 1 && std::to_string(hits(0)) == steps);   // the old hits stay
        r->chord(Button::A, Button::DPAD_LEFT);
        EXPECT(d.rig.seq[KIND].voice[0] == 0);
    } else if (t == "A+B take its hits off") {
        four();
        EXPECT(hits(0) == 0x1111);
        r->aB();
        EXPECT(hits(0) == 0 && d.screen == tt::Screen::SEQ);
    } else if (t == "\u2190/\u2192 pick drum or knob") {
        const int was = sv().knob;
        r->tap(Button::DPAD_RIGHT);
        EXPECT(sv().knob == was + 1);
        r->tap(Button::DPAD_LEFT);
        EXPECT(sv().knob == was);
    } else if (t == "\u2191/\u2193 pick a ring") {
        r->tap(Button::DPAD_DOWN);
        EXPECT(sv().key == 1 && sv().row == tt::SeqRow::KNOBS);
        r->tap(Button::DPAD_UP);
        EXPECT(sv().key == 0 && sv().row == tt::SeqRow::KNOBS);
    } else if (t == "A+\u2190/\u2192 1 less or more") {
        r->chord(Button::A, Button::DPAD_RIGHT);
        EXPECT(hits(0) == 1u);
        r->chord(Button::A, Button::DPAD_RIGHT);
        EXPECT(hits(0) == 0x0101);
        r->chord(Button::A, Button::DPAD_LEFT);
        EXPECT(hits(0) == 1u);
    } else if (t == "A+\u2191/\u2193 4 more or less") {
        r->chord(Button::A, Button::DPAD_UP);
        EXPECT(hits(0) == 0x1111);
        r->chord(Button::A, Button::DPAD_DOWN);
        EXPECT(hits(0) == 0);
    } else if (t == "A+B reset to default") {
        r->chord(Button::A, Button::DPAD_UP);
        sv().knob = 2;   // ROTATE
        r->chord(Button::A, Button::DPAD_RIGHT);
        EXPECT(hits(0) == 0x2222);
        r->aB();
        EXPECT(hits(0) == 0x1111);
        sv().knob = 1;
        r->aB();
        EXPECT(hits(0) == 0 && d.screen == tt::Screen::SEQ);
    } else {
        std::printf("NO CHECK topic %d \"%s\"\n", static_cast<int>(tp), t.c_str());
        ++g_failures;
    }
    return true;
}

// KNOB ROW: a knob and a step are one place.
bool check_knob_row(const Line& line) {
    const std::string& t  = line.text;
    const HelpTopic    tp = line.topic;
    auto               r  = at(tp);
    tt::State&         d  = r->s.tabletop;
    constexpr int      KIND = static_cast<int>(tt::SeqKind::KNOB_ROW);
    const auto sv    = [&]() -> tt::SeqView& { return d.seqView[KIND]; };
    const auto song  = [&] { return songcore::serialize_project(r->p()); };
    const auto track = [&] { return d.rig.device[d.rig.seq[KIND].part[0]].tracks[0]; };
    const auto midi  = [&](int i) {
        const songcore::PhraseStep* s = tt::find_step(r->p(), track(), d.cursor().pattern, i);
        return s && songcore::step_has_note(*s) ? songcore::note_to_midi(s->note) : -1;
    };
    if (tp == HelpTopic::TT_KNOBROW_STEP) EXPECT(help_topic(r->s) == tp);   // SELECT shows it here
    d.cursor().step = 4;   // the song has notes elsewhere

    if (t == "A on a step: note on or off" || t == "A step on or off") {
        r->a();
        EXPECT(midi(4) >= 0);
        r->a();
        EXPECT(midi(4) < 0);
    } else if (t == "A+\u2190/\u2192 1 semitone" || t == "A+\u2191/\u2193 1 octave") {
        const bool octave = t == "A+\u2191/\u2193 1 octave";
        const Button up = octave ? Button::DPAD_UP : Button::DPAD_RIGHT;
        const Button down = octave ? Button::DPAD_DOWN : Button::DPAD_LEFT;
        r->a();
        const int note = midi(4);
        r->chord(Button::A, up);
        EXPECT(midi(4) == note + (octave ? 12 : 1));
        r->chord(Button::A, down);
        EXPECT(midi(4) == note);
        // Off, the knob turns and the song stays.
        r->a();
        const std::string before = song();
        r->chord(Button::A, up);
        EXPECT(song() == before);
        r->a();
        EXPECT(midi(4) == note + (octave ? 12 : 1));
    } else if (t == "A+B reset to default") {
        r->a();
        const int note = midi(4);
        r->chord(Button::A, Button::DPAD_UP);
        r->aB();
        EXPECT(midi(4) == note && d.screen == tt::Screen::SEQ);
    } else if (t == "\u2190/\u2192 pick a step") {
        r->tap(Button::DPAD_RIGHT);
        EXPECT(d.cursor().step == 5);
        r->tap(Button::DPAD_LEFT);
        EXPECT(d.cursor().step == 4);
    } else if (t == "\u2191/\u2193 pick a row") {
        r->tap(Button::DPAD_DOWN);
        EXPECT(d.cursor().step == 12 && sv().row == tt::SeqRow::STEPS);
        r->tap(Button::DPAD_UP);
        EXPECT(d.cursor().step == 4 && sv().row == tt::SeqRow::STEPS);
        r->tap(Button::DPAD_UP);
        EXPECT(sv().row == tt::SeqRow::PATTERN);
    } else if (t == "B+\u2190/\u2192 next or last 16 steps") {
        sv().row = tt::SeqRow::PATTERN;
        d.cursor().slot = tt::SLOT_LENGTH;
        r->chord(Button::A, Button::DPAD_UP);
        sv().row = tt::SeqRow::STEPS;
        r->chord(Button::B, Button::DPAD_RIGHT);
        EXPECT(d.cursor().page == 1);
        r->chord(Button::B, Button::DPAD_LEFT);
        EXPECT(d.cursor().page == 0);
    } else if (t == "A+START play note") {
        r->a();
        const std::string before = song();
        EXPECT(sounds_on_a_start(*r) && song() == before);
    } else if (t == "B+\u2191/\u2193 next or last pattern") {
        r->chord(Button::B, Button::DPAD_UP);
        EXPECT(d.cursor().pattern == 1);
        r->chord(Button::B, Button::DPAD_DOWN);
        EXPECT(d.cursor().pattern == 0);
    } else if (t == "START play, again stop") {
        r->start(); r->run(30);
        EXPECT(r->host.playing_song() && d.open);
        r->start(); r->run(30);
        EXPECT(!r->host.is_playing());
    } else if (t == "R+B mute, R+A solo track") {
        const int mine = 1 << track();
        r->latch(Button::B);
        EXPECT(muted_tracks(*r) == mine);
        r->latch(Button::B);
        r->latch(Button::A);
        EXPECT(muted_tracks(*r) == (0xFF & ~mine) && d.open);
    } else if (t == "L+R unmute all") {
        r->latch(Button::B);
        EXPECT(muted_tracks(*r) != 0);
        r->chord(Button::L_SHIFT, Button::R_SHIFT);
        EXPECT(muted_tracks(*r) == 0);
    } else if (t == "R+\u2193 mixer") {
        r->chord(Button::R_SHIFT, Button::DPAD_DOWN);
        EXPECT(d.desk() && d.open);
        r->b();
        EXPECT(d.screen == tt::Screen::SEQ);
    } else if (t == "B or R+\u2191 back to table") {
        r->b();
        EXPECT(d.screen == tt::Screen::TABLE && d.open);
        r->a();
        r->chord(Button::R_SHIFT, Button::DPAD_UP);
        EXPECT(d.screen == tt::Screen::TABLE && d.open);
    } else {
        std::printf("NO CHECK topic %d \"%s\"\n", static_cast<int>(tp), t.c_str());
        ++g_failures;
    }
    return true;
}

// The help lines of the mixers' PRE / POST switch.
void check_send(const Line& line) {
    const std::string& t    = line.text;
    const bool         live = line.topic == HelpTopic::TT_LIVE_SEND;
    auto               r    = at(line.topic);
    tt::State&         d    = r->s.tabletop;
    // DESK 8: the first strip's track. LIVE 4: BASS, ACID and MONO.
    const auto post  = [&](int track) { return songcore::track_send_post(r->p(), track); };
    const auto sends = [&] { return live ? (post(3) && post(4) ? 1 : post(3) || post(4) ? 2 : 0) : post(0) ? 1 : 0; };
    if (t == "A switch PRE or POST") {
        const auto version = r->s.projectVersion;
        EXPECT(sends() == 1);   // a new song is POST
        r->a();
        EXPECT(sends() == 0 && r->s.projectVersion != version && d.open && d.desk());
        r->a();
        EXPECT(sends() == 1);
        if (live) {   // one track of the group on PRE: A sets all of them to POST
            songcore::set_track_send_post(r->p(), 4, false);
            EXPECT(sends() == 2);
            r->a();
            EXPECT(sends() == 1);
        }
    } else if (t == "A+B back to POST") {
        r->a();
        EXPECT(sends() == 0);
        r->aB();
        EXPECT(sends() == 1 && d.open && d.desk());
        r->aB();   // already there
        EXPECT(sends() == 1);
    } else if (t == "\u2191/\u2193 pick a row") {
        const auto row = [&] { return live ? static_cast<int>(d.liveRow) : static_cast<int>(d.deskRow); };
        const int  was = row();
        r->tap(Button::DPAD_UP);
        EXPECT(row() == was - 1);
        r->tap(Button::DPAD_DOWN);
        EXPECT(row() == was);
    } else if (live) {
        check_live(line);
    } else {
        check_desk(line);
    }
}

void check_macro(const Line& line) {
    const std::string& t  = line.text;
    const HelpTopic    tp = line.topic;
    auto               r  = at(tp);
    tt::State&         d  = r->s.tabletop;
    const auto song  = [&] { return songcore::serialize_project(r->p()); };
    const auto macro = [&]() -> tt::Macro& { return d.rig.device[1].macro[d.cursor().macro]; };
    const auto cutoff = [&] {
        const int id = d.rig.device[1].instrument;
        return tt::knob_at(r->p().instruments[static_cast<size_t>(id)], tt::DeviceKind::ACID, 1).value;
    };
    const bool panel = tp == HelpTopic::TT_MACRO;
    const bool more  = t == "A+\u2191/\u2193 turn it more" || t == "A+\u2191/\u2193 set it more";
    if (t == "A pick its knobs") {
        r->a();
        EXPECT(d.screen == tt::Screen::MACRO && d.macroRow == 0 && help_topic(r->s) == HelpTopic::TT_MACRO_TURN);
    } else if (t == "A+\u2190/\u2192 turn it" || t == "A+\u2191/\u2193 turn it more") {
        const int was = cutoff();
        r->chord(Button::A, more ? Button::DPAD_UP : Button::DPAD_RIGHT);
        if (!more)
            for (int i = 0; i < 3; ++i) r->chord(Button::A, Button::DPAD_RIGHT);
        EXPECT(macro().value == (more ? 16 : 4) && cutoff() > was);
        r->chord(Button::A, more ? Button::DPAD_DOWN : Button::DPAD_LEFT);
        EXPECT(macro().value == (more ? 0 : 3) && (!more || cutoff() == was));
    } else if (t == "A+B back to 00") {
        const int was = cutoff();
        r->chord(Button::A, Button::DPAD_UP);
        r->aB();
        EXPECT(macro().value == 0 && cutoff() == was && macro().count == 1);
    } else if (t == "\u2190/\u2192 pick M1 or M2") {
        r->tap(Button::DPAD_RIGHT);
        EXPECT(d.cursor().macro == 1);
        r->tap(Button::DPAD_LEFT);
        EXPECT(d.cursor().macro == 0);
    } else if (t == "\u2191/\u2193 pick a row") {
        if (panel) {
            r->tap(Button::DPAD_UP);
            EXPECT(d.cursor().row == tt::Row::KNOBS);
        } else {
            const int was = d.macroRow;
            r->tap(Button::DPAD_DOWN);
            EXPECT(d.macroRow == (was + 1) % 3);   // the knob, CUTOFF, ADD
            r->tap(Button::DPAD_UP);
            EXPECT(d.macroRow == was);
        }
    } else if (t == "R+\u2190/\u2192 device, R+\u2193 mixer") {
        r->chord(Button::R_SHIFT, Button::DPAD_RIGHT);
        EXPECT(d.device == 2 && d.screen == tt::Screen::DEVICE);
        r->chord(Button::R_SHIFT, Button::DPAD_DOWN);
        EXPECT(d.desk());
    } else if (t == "R+\u2190/\u2192 M1 or M2, R+\u2193 mixer") {
        r->chord(Button::R_SHIFT, Button::DPAD_RIGHT);
        EXPECT(d.cursor().macro == 1 && d.screen == tt::Screen::MACRO && d.macroRow == 0 && d.device == 1);
        r->chord(Button::R_SHIFT, Button::DPAD_LEFT);
        EXPECT(d.cursor().macro == 0);
        r->chord(Button::R_SHIFT, Button::DPAD_DOWN);
        EXPECT(d.desk());
    } else if (t == "START play, again stop") {
        const tt::Screen was = d.screen;
        r->start(); r->run(30);
        EXPECT(r->host.playing_song() && d.screen == was);
        r->start(); r->run(30);
        EXPECT(!r->host.is_playing());
    } else if (t == "B or R+\u2191 back to table") {
        r->b();
        EXPECT(d.open && d.screen == tt::Screen::TABLE);
    } else if (t == "B or R+\u2191 back to device") {
        r->b();
        EXPECT(d.panel() && d.cursor().row == tt::Row::MACRO);
        r->a();
        r->chord(Button::R_SHIFT, Button::DPAD_UP);
        EXPECT(d.panel());
    } else if (t == "A hear the step") {
        const std::string before = song();
        r->a();
        EXPECT(r->run(200) > 0.001f && song() == before);
    } else if (t == "A+\u2190/\u2192 pick another knob") {
        r->chord(Button::A, Button::DPAD_RIGHT);
        EXPECT(macro().target[0].knob == 2 && macro().count == 1);
        r->chord(Button::A, Button::DPAD_LEFT);
        EXPECT(macro().target[0].knob == 1);
    } else if (t == "A+B take it out") {
        r->aB();
        EXPECT(macro().count == 0 && d.screen == tt::Screen::MACRO);
    } else if (t == "\u2190/\u2192 knob, FROM or TO") {
        const int was = d.macroCol;
        r->tap(Button::DPAD_RIGHT);
        EXPECT(d.macroCol == (was + 1) % 3);
        r->tap(Button::DPAD_LEFT);
        r->tap(Button::DPAD_LEFT);
        EXPECT(d.macroCol == (was + 2) % 3);
    } else if (t == "A+\u2190/\u2192 set it" || t == "A+\u2191/\u2193 set it more") {
        const int was = macro().target[0].from;
        r->chord(Button::A, more ? Button::DPAD_UP : Button::DPAD_RIGHT);
        EXPECT(macro().target[0].from == was + (more ? 16 : 1));
        r->chord(Button::A, more ? Button::DPAD_DOWN : Button::DPAD_LEFT);
        EXPECT(macro().target[0].from == was);
    } else if (t == "A add a knob") {
        r->a();
        EXPECT(macro().count == 2 && macro().target[1].knob != macro().target[0].knob && d.macroRow == 2);
    } else {
        std::printf("NO CHECK topic %d \"%s\"\n", static_cast<int>(tp), t.c_str());
        ++g_failures;
    }
}

// The CHORD control, on POLY's panel and on QUADKEY cabled to it. The cursor starts on it, with a
// note on the first step.
void check_chord(const Line& line) {
    const std::string& t   = line.text;
    const bool         seq = line.topic == HelpTopic::TT_SEQ_CHORD;
    auto               r   = at(line.topic);
    tt::State&         d   = r->s.tabletop;
    const auto sv     = [&]() -> tt::SeqView& { return d.seqView[d.seq]; };
    const auto on     = [&] { return seq ? sv().row == tt::SeqRow::CHORD : d.cursor().row == tt::Row::CHORD; };
    const auto device = [&]() -> const tt::Device& { return d.rig.device[d.device]; };
    const auto chord  = [&] {
        const songcore::PhraseStep* s =
            tt::find_step(r->p(), device().tracks[0], d.cursor().pattern, d.cursor().at());
        return s ? tt::chord_of(*s) : tt::CHORD_NONE;
    };
    const auto song = [&] { return songcore::serialize_project(r->p()); };
    EXPECT(on() && device().kind == tt::DeviceKind::POLY);
    if (t == "A+\u2190/\u2192 pick a chord") {
        const auto version = r->s.projectVersion;
        r->chord(Button::A, Button::DPAD_RIGHT);
        EXPECT(chord() == 0 && r->s.projectVersion != version && on());
        r->chord(Button::A, Button::DPAD_RIGHT);
        EXPECT(chord() == 1);
        r->chord(Button::A, Button::DPAD_LEFT);
        r->chord(Button::A, Button::DPAD_LEFT);
        r->chord(Button::A, Button::DPAD_LEFT);
        EXPECT(chord() == tt::CHORD_NONE);
    } else if (t == "A+B no chord") {
        r->chord(Button::A, Button::DPAD_RIGHT);
        r->aB();
        EXPECT(chord() == tt::CHORD_NONE && on() && d.open);
    } else if (t == "A hear the step") {
        r->chord(Button::A, Button::DPAD_RIGHT);
        r->quiet();
        const std::string before = song();
        r->a();
        EXPECT(r->run(200) > 0.001f && song() == before && on());
    } else if (t == "\u2190/\u2192 pick a step") {
        const int was = d.cursor().step;
        r->tap(Button::DPAD_RIGHT);
        EXPECT(d.cursor().step == was + 1 && on());
        r->tap(Button::DPAD_LEFT);
        EXPECT(d.cursor().step == was && on());
    } else if (seq) {
        check_seq(line);
    } else if (t == "\u2191/\u2193 pick a row") {
        r->tap(Button::DPAD_UP);
        EXPECT(d.cursor().row == tt::Row::LANE);
        r->tap(Button::DPAD_UP);
        EXPECT(d.cursor().row == tt::Row::MACRO);
        r->tap(Button::DPAD_UP);
        EXPECT(d.cursor().row == tt::Row::KNOBS);
        // POLY has two rows of knobs: the first press down is the lower one. Then the macro knobs.
        r->tap(Button::DPAD_DOWN);
        r->tap(Button::DPAD_DOWN);
        r->tap(Button::DPAD_DOWN);
        r->tap(Button::DPAD_DOWN);
        EXPECT(on());
        r->tap(Button::DPAD_DOWN);
        EXPECT(d.cursor().row == tt::Row::STEPS);
    } else if (t == "R+\u2190/\u2192 device, R+\u2193 mixer") {
        const int was = d.device;
        r->chord(Button::R_SHIFT, Button::DPAD_LEFT);
        EXPECT(d.device == was - 1);
        r->chord(Button::R_SHIFT, Button::DPAD_RIGHT);
        EXPECT(d.device == was);
        r->chord(Button::R_SHIFT, Button::DPAD_DOWN);
        EXPECT(d.desk() && d.open);
    } else if (t == "B+\u2190/\u2192 next or last 16 steps") {
        d.cursor().row  = tt::Row::PATTERN;
        d.cursor().slot = tt::SLOT_LENGTH;
        r->chord(Button::A, Button::DPAD_UP);
        d.cursor().row = tt::Row::CHORD;
        r->chord(Button::B, Button::DPAD_RIGHT);
        EXPECT(d.cursor().page == 1 && on());
        r->chord(Button::B, Button::DPAD_LEFT);
        EXPECT(d.cursor().page == 0 && on());
    } else if (t == "START play, again stop") {
        r->start(); r->run(30);
        EXPECT(r->host.playing_song() && d.open && on());
        r->start(); r->run(30);
        EXPECT(!r->host.is_playing());
    } else if (t == "B or R+\u2191 back to table") {
        for (const bool byB : {true, false}) {
            if (byB) r->b();
            else r->chord(Button::R_SHIFT, Button::DPAD_UP);
            EXPECT(d.screen == tt::Screen::TABLE && d.open && d.cell == d.device);
            r->a();
        }
    } else {
        std::printf("NO CHECK topic %d \"%s\"\n", static_cast<int>(line.topic), t.c_str());
        ++g_failures;
    }
}

// BOOM's AC column, accent track and knobs, as on the TR-808. False: a line every panel has.
bool check_tt_boom(const Line& line) {
    const std::string& t    = line.text;
    auto               r    = at(line.topic);
    const auto         view = [&]() -> tt::DeviceView& { return r->s.tabletop.cursor(); };
    const auto         drum = [&] {
        const int id = r->s.tabletop.rig.device[0].instrument;
        return id < 0 ? synth::drums::Patch{} : r->p().instruments[static_cast<size_t>(id)].drum;
    };
    const auto accented = [&](int i) {
        const tt::Device&           d = r->s.tabletop.rig.device[0];
        const songcore::PhraseStep* s = tt::find_step(r->p(), d.tracks[0], view().pattern, i);
        return s && songcore::drum_step_accent(*s, d.instrument);
    };
    const auto value = [&] { return static_cast<int>(view().ac ? drum().accent : drum().level[0]); };
    const int  column = tt::boom_column(view());

    if (t == "\u2190/\u2192 pick a drum or AC") {
        r->tap(Button::DPAD_RIGHT);
        EXPECT(tt::boom_column(view()) == (column + 1) % tt::BOOM_COLUMNS);
        r->tap(Button::DPAD_LEFT);
        r->tap(Button::DPAD_LEFT);
        EXPECT(tt::boom_column(view()) == (column + tt::BOOM_COLUMNS - 1) % tt::BOOM_COLUMNS);
    } else if (t == "\u2191 go to ACCENT LEVEL" || t == "\u2191 go to its knobs") {
        r->tap(Button::DPAD_UP);
        EXPECT(view().row == tt::Row::KNOBS && tt::boom_column(view()) == column);
    } else if (t == "\u2193 go to the drums") {
        r->tap(Button::DPAD_DOWN);
        EXPECT(view().row == tt::Row::PADS && view().ac);
    } else if (t == "\u2191 go to the patterns") {
        r->tap(Button::DPAD_UP);
        EXPECT(view().row == tt::Row::PATTERN);
    } else if (t == "\u2191 pick AC or a drum") {
        r->tap(Button::DPAD_UP);
        EXPECT(view().row == tt::Row::PADS && view().ac);
        r->tap(Button::DPAD_RIGHT);
        EXPECT(!view().ac && view().pad == 0);
    } else if (t == "A accent on or off") {
        view().step = 4;
        r->a();
        EXPECT(accented(4) && tt_drums(*r, 4) == 0);
        r->a();
        EXPECT(!accented(4));
    } else if (t == "A+B take the accent off") {
        view().step = 4;
        const std::string before = songcore::serialize_project(r->p());
        r->aB();   // nothing there: nothing happens
        EXPECT(songcore::serialize_project(r->p()) == before);
        r->a();
        EXPECT(accented(4));
        r->aB();
        EXPECT(!accented(4));
    } else if (t == "A+\u2190/\u2192 by 1, A+\u2191/\u2193 by 16") {
        const int was = value();
        r->aRight();
        EXPECT(value() == was + 1);
        r->aLeft();
        EXPECT(value() == was);
        r->aDown();
        EXPECT(value() == was - 16);
        r->aUp();
        EXPECT(value() == was);
    } else if (t == "A+B reset to default") {
        const int was = value();
        r->aDown();
        EXPECT(value() != was);
        r->aB();
        EXPECT(value() == was);
    } else if (t == "\u2191/\u2193 pick a knob or row") {
        const tt::DeviceView was = view();
        r->tap(Button::DPAD_DOWN);
        EXPECT(view().row != was.row || view().knob != was.knob);
        r->tap(Button::DPAD_UP);
        EXPECT(view().row == was.row && view().knob == was.knob);
        r->tap(Button::DPAD_UP);
        EXPECT(view().row != was.row || view().knob != was.knob);
    } else if (t == "A+START play drum") {
        sounds_on_a_start(*r);   // the first one may make the instrument
        const std::string before = songcore::serialize_project(r->p());
        EXPECT(sounds_on_a_start(*r));
        EXPECT(songcore::serialize_project(r->p()) == before);
    } else if (t == "A+\u2190/\u2192 turn one step" || t == "A+B reset to 3") {
        r->aRight();
        EXPECT(drum().knob[0][0] == 3);   // the panel counts from 1: 4
        if (t == "A+B reset to 3") r->aB();
        else r->aLeft();
        EXPECT(drum().knob[0][0] == 2);
    } else if (t == "A+\u2190/\u2192 pick the sound" || t == "A+B reset to the first sound") {
        constexpr int LT = 1 << synth::drums::LT;
        r->aRight();
        EXPECT(drum().other == LT);
        r->aRight();
        EXPECT(drum().other == LT);
        if (t == "A+B reset to the first sound") r->aB();
        else r->aLeft();
        EXPECT(drum().other == 0);
    } else {
        return false;
    }
    return true;
}

// SWING's own lines.
bool check_swing(const Line& line) {
    if (line.topic != HelpTopic::TT_SWING) return false;
    const std::string& t = line.text;
    auto               r = at(line.topic);
    tt::State&         d = r->s.tabletop;
    EXPECT(help_topic(r->s) == HelpTopic::TT_SWING);   // SELECT shows it here
    const auto swing = [&] { return tt::device_swing(r->p(), d.rig.device[d.device], d.cursor().pattern); };
    if (t == "A+\u2190/\u2192 less or more") {
        r->chord(Button::A, Button::DPAD_RIGHT);
        EXPECT(swing() == 1);
        r->chord(Button::A, Button::DPAD_LEFT);
        EXPECT(swing() == 0);
    } else if (t == "A+B back to 50") {
        r->chord(Button::A, Button::DPAD_RIGHT);
        r->aB();
        EXPECT(swing() == 0 && tt::SWING_PERCENT[0] == 50);
    } else if (t == "\u2190 LEN, \u2192 REC") {
        r->tap(Button::DPAD_LEFT);
        EXPECT(d.cursor().slot == tt::SLOT_LENGTH);
        r->tap(Button::DPAD_RIGHT);
        r->tap(Button::DPAD_RIGHT);
        EXPECT(d.cursor().slot == tt::SLOT_REC);
    } else if (t == "B+\u2191/\u2193 next or last pattern") {
        r->chord(Button::B, Button::DPAD_UP);
        EXPECT(d.cursor().pattern == 1);
        r->chord(Button::B, Button::DPAD_DOWN);
        EXPECT(d.cursor().pattern == 0);
    } else if (t == "START play, again stop") {
        r->start(); r->run(30);
        EXPECT(r->host.is_playing() && d.open);
        r->start(); r->run(30);
        EXPECT(!r->host.is_playing());
    } else if (t == "B or R+\u2191 back to table") {
        r->b();
        EXPECT(d.screen == tt::Screen::TABLE && d.open);
        d.screen = tt::Screen::DEVICE;
        r->chord(Button::R_SHIFT, Button::DPAD_UP);
        EXPECT(d.screen == tt::Screen::TABLE && d.open);
    } else {
        return false;
    }
    return true;
}

// CLK's own lines.
bool check_click(const Line& line) {
    if (line.topic != HelpTopic::TT_CLICK) return false;
    const std::string& t = line.text;
    auto               r = at(line.topic);
    tt::State&         d = r->s.tabletop;
    EXPECT(help_topic(r->s) == HelpTopic::TT_CLICK);   // SELECT shows it here
    const bool& on    = r->s.settings.metronomeEnabled;
    const int&  level = r->s.settings.metronomeVolume;
    EXPECT(!on && level == 0x80);
    if (t == "A click on or off") {
        r->a();
        EXPECT(on);
        r->a();
        EXPECT(!on);
    } else if (t == "A+\u2190/\u2192 quieter or louder") {
        r->chord(Button::A, Button::DPAD_LEFT);
        EXPECT(level == 0x7F && !on);   // a turn does not press the button
        r->chord(Button::A, Button::DPAD_RIGHT);
        EXPECT(level == 0x80 && !on);
    } else if (t == "A+\u2191/\u2193 level by 16") {
        r->chord(Button::A, Button::DPAD_UP);
        EXPECT(level == 0x90 && !on);
        r->chord(Button::A, Button::DPAD_DOWN);
        EXPECT(level == 0x80 && !on);
    } else if (t == "A+B back to 80") {
        r->chord(Button::A, Button::DPAD_UP);
        r->aB();
        EXPECT(level == 0x80 && !on);
    } else if (t == "\u2190 back, \u2192 patterns") {
        r->tap(Button::DPAD_LEFT);
        EXPECT(d.cursor().slot == tt::SLOT_REC);
        r->tap(Button::DPAD_RIGHT);
        r->tap(Button::DPAD_RIGHT);
        EXPECT(d.cursor().slot == 0);
    } else if (t == "B+\u2191/\u2193 next or last pattern") {
        r->chord(Button::B, Button::DPAD_UP);
        EXPECT(d.cursor().pattern == 1);
        r->chord(Button::B, Button::DPAD_DOWN);
        EXPECT(d.cursor().pattern == 0);
    } else if (t == "START play, again stop") {
        r->start(); r->run(30);
        EXPECT(r->host.is_playing() && d.open);
        r->start(); r->run(30);
        EXPECT(!r->host.is_playing());
    } else if (t == "B or R+\u2191 back to table") {
        r->b();
        EXPECT(d.screen == tt::Screen::TABLE && d.open);
        d.screen = tt::Screen::DEVICE;
        r->chord(Button::R_SHIFT, Button::DPAD_UP);
        EXPECT(d.screen == tt::Screen::TABLE && d.open);
    } else {
        return false;
    }
    return true;
}

// The strips of the returns and of MIX, and A on an EQ knob of any strip.
bool check_strip(const Line& line) {
    using T = HelpTopic;
    const std::string& t  = line.text;
    const T            tp = line.topic;
    const bool         mine = tp >= T::SCREEN_TT_RETURNS && tp <= T::TT_STRIP_NONE;
    if (tp == T::TT_BOX_EQ || (!mine && t != "A move the band")) return false;
    auto       r = at(tp);
    tt::State& d = r->s.tabletop;
    if (tp != T::SCREEN_TT_RETURNS) EXPECT(r->topic() == tp);   // a screen's help is not under a cursor
    if (t == "A move the band") {
        const auto slot = [&] {
            if (tp == T::TT_STRIP_EQ) return r->p().fxSlots[0].eqSlot;
            const int id = tp == T::TT_DESK_EQ ? tt::strip_instrument(r->p(), d.rig, d.strip_track())
                                               : tt::channel_instruments(r->p(), d.rig, d.channel).front();
            return r->p().instruments[static_cast<size_t>(id)].eqSlot;
        };
        const auto band = [&] {
            const int row = d.live() && !tt::on_returns_page(d.strip) ? static_cast<int>(d.liveRow)
                                                                      : static_cast<int>(d.desk_row());
            return tt::eq_band_of(static_cast<tt::StripKnob>(row));
        };
        const auto point = [&] { return tt::eq_point(band(), tt::eq_slot_freq(r->p(), slot(), band())); };
        EXPECT(point() == 0);
        r->a();
        EXPECT(point() == 1);
        r->a();
        EXPECT(point() == 2);
        r->a();
        EXPECT(point() == 0 && slot() == -1);   // and flat again: no preset is held
        return true;
    }
    songcore::Project& p   = r->p();
    songcore::BusSlot& rev = p.fxSlots[songcore::BUS_REV];
    const auto value = [&]() -> int {
        if (tp == T::TT_STRIP_DRIVE) return rev.drive;
        if (tp == T::TT_STRIP_SEND) return rev.send[songcore::BUS_DEL];
        if (tp == T::TT_STRIP_PAN) return rev.pan;
        if (tp == T::TT_STRIP_FILTER) return rev.filter;
        if (tp == T::TT_STRIP_MIX_FADER) return p.masterVolume;
        if (tp == T::TT_STRIP_EQ)
            return tt::eq_slot_gain(p, rev.eqSlot, tt::eq_band_of(tt::desk_knob(d.desk_row())));
        return p.reverbWet;
    };
    const int was = value();
    if (t == "A+\u2190/\u2192 by 1, A+\u2191/\u2193 by 16" || t == "A+\u2190/\u2192 1 dB, A+\u2191/\u2193 4 dB" ||
        t == "A+\u2190/\u2192 a little, A+\u2191/\u2193 more") {
        const bool top   = tp == T::TT_STRIP_MIX_FADER;   // at FF: down and back
        const int  small = tp == T::TT_STRIP_EQ ? tt::EQ_PER_DB : 1;
        const int  big   = tp == T::TT_STRIP_EQ ? 4 * tt::EQ_PER_DB : 16;
        const int  way   = top ? -1 : 1;
        r->chord(Button::A, top ? Button::DPAD_LEFT : Button::DPAD_RIGHT);
        EXPECT(value() == was + way * small);
        r->chord(Button::A, top ? Button::DPAD_DOWN : Button::DPAD_UP);
        EXPECT(value() == was + way * (small + big));
    } else if (t == "A+B reset to default" || t == "A+B drive off" || t == "A+B no send" || t == "A+B back to 0") {
        r->chord(Button::A, tp == T::TT_STRIP_MIX_FADER ? Button::DPAD_LEFT : Button::DPAD_RIGHT);
        EXPECT(value() != was);
        r->aB();
        EXPECT(value() == was);
    } else if (t == "\u2190/\u2192 pick a strip") {
        const int strip = d.strip;
        r->tap(Button::DPAD_RIGHT);
        EXPECT(d.strip == tt::strip_step(p, strip, +1));
        r->tap(Button::DPAD_LEFT);
        EXPECT(d.strip == strip);
        r->tap(Button::DPAD_LEFT);
        EXPECT(d.strip == tt::strip_step(p, strip, -1));
    } else if (t == "\u2191/\u2193 pick a row") {
        const tt::DeskRow row = d.desk_row();
        const bool        top = row == tt::DeskRow::DRIVE;
        r->tap(top ? Button::DPAD_DOWN : Button::DPAD_UP);
        EXPECT(d.desk_row() != row);
        r->tap(top ? Button::DPAD_UP : Button::DPAD_DOWN);
        EXPECT(d.desk_row() == row);
    } else if (t == "A change PRE or POST") {
        r->a();
        EXPECT(rev.sendPost);
        r->a();
        EXPECT(!rev.sendPost);
    } else if (t == "A+B set PRE") {
        r->a();
        EXPECT(rev.sendPost);
        r->aB();
        EXPECT(!rev.sendPost);
    } else if (t == "A mute on or off") {
        r->a();
        EXPECT(p.reverbMute);
        r->a();
        EXPECT(!p.reverbMute);
    } else if (t == "R+B mute, R+A solo return") {
        r->latch(Button::B);
        EXPECT(p.reverbMute && !p.delayMute);
        r->latch(Button::B);
        EXPECT(!p.reverbMute);
        r->latch(Button::A);
        EXPECT(!p.reverbMute && p.delayMute && p.dryMute);
    } else if (t == "L+R unmute all") {
        p.reverbMute = p.delayMute = true;
        r->chord(Button::L_SHIFT, Button::R_SHIFT);
        EXPECT(!p.reverbMute && !p.delayMute);
    } else if (t == "START play, again stop") {
        r->tap(Button::START);
        EXPECT(r->host.is_playing());
        r->tap(Button::START);
        EXPECT(!r->host.is_playing());
    } else if (t == "L+START all tracks play it") {
        r->chord(Button::L_SHIFT, Button::START);
        EXPECT(r->host.is_playing());
    } else if (t == "B or R+\u2191 go back") {
        r->tap(Button::B);
        EXPECT(!d.desk() && d.open);
        r->chord(Button::R_SHIFT, Button::DPAD_DOWN);
        EXPECT(d.desk());
        r->chord(Button::R_SHIFT, Button::DPAD_UP);
        EXPECT(!d.desk());
    } else {
        return false;
    }
    return true;
}

// L+A and SELECT+B, on every kind of step: the copy, the question, and L+B after each.
void check_pattern_chords(const Line& line) {
    auto       r = at(line.topic);
    tt::State& d = r->s.tabletop;
    EXPECT(help_topic(r->s) == line.topic);   // SELECT shows it here
    const tt::Device& dev   = d.rig.device[d.device];
    const auto        view  = [&]() -> tt::DeviceView& { return d.cursor(); };
    const int         track = dev.tracks[0];
    const int         from  = view().pattern;
    songcore::PhraseStep* s = tt::make_step(r->p(), track, from, 3);
    EXPECT(s != nullptr);
    if (!s) return;
    s->note = songcore::Note{2, 4};
    const auto note = [&](int pattern) {
        const songcore::PhraseStep* has = tt::find_step(r->p(), track, pattern, 3);
        return has && has->note == songcore::Note{2, 4};
    };
    r->chord(Button::L_SHIFT, Button::A);
    const int to = view().pattern;
    EXPECT(to == from + 1 && note(to) && note(from));
    EXPECT(tt::step_phrase(r->p(), track, to, 3) != tt::step_phrase(r->p(), track, from, 3));
    r->chord(Button::L_SHIFT, Button::B);
    EXPECT(tt::pattern_empty(r->p(), dev, to) && note(from));

    view().pattern = from;
    const std::string before = songcore::serialize_project(r->p());
    r->chord(Button::SELECT, Button::B);
    EXPECT(r->s.confirm.is_open() && note(from) && !r->s.helpFull);   // it asks first
    r->b();
    EXPECT(!r->s.confirm.is_open() && songcore::serialize_project(r->p()) == before);
    r->chord(Button::SELECT, Button::B);
    r->a();
    EXPECT(tt::pattern_empty(r->p(), dev, from));
    r->chord(Button::L_SHIFT, Button::B);
    EXPECT(note(from));
}

// The way from TABLETOP to PROJECT and back (ui/tabletop_map.h).
bool check_project_door(const Line& line) {
    namespace tt = pt::tabletop;
    const std::string& t    = line.text;
    const bool         bOr  = t == "B or R+\u2191 back to PROJECT";
    const bool         open = t == "R+\u2191 open PROJECT";
    const bool         rack = t == "R+\u2193 mixer, R+\u2191 PROJECT";
    const bool         back = t == "R+\u2193 back after R+\u2191 there";
    if (!bOr && !open && !rack && !back) return false;
    auto       r = at(line.topic);
    tt::State& d = r->s.tabletop;
    if (back) r->a();   // PROJECT's row opens the table
    const tt::Screen was  = d.screen;
    const int        cell = d.cell;
    if (bOr) {
        r->b();
        EXPECT(!d.open && r->s.currentScreen == ScreenType::PROJECT);
        r->a();   // in again, on PROJECT's row
    }
    if (rack) {
        r->chord(Button::R_SHIFT, Button::DPAD_DOWN);
        EXPECT(d.desk() && d.open);
        r->b();
        EXPECT(d.screen == was);
    }
    r->chord(Button::R_SHIFT, Button::DPAD_UP);
    EXPECT(!d.open && d.away && r->s.currentScreen == ScreenType::PROJECT);
    r->chord(Button::R_SHIFT, Button::DPAD_DOWN);
    EXPECT(d.open && d.screen == was && d.cell == cell);
    return true;
}

// The shelf's BOXES tab.
bool check_shelf_boxes(const Line& line) {
    namespace tt = pt::tabletop;
    if (line.topic != HelpTopic::TT_SHELF_BOXES) return false;
    const std::string& t = line.text;
    auto       r = at(line.topic);
    tt::State& d = r->s.tabletop;
    const auto boxes = [&] {
        int n = 0;
        for (int bus = 0; bus < songcore::BUS_COUNT; ++bus) n += songcore::bus_exists(r->p(), bus);
        return n;
    };
    EXPECT(help_topic(r->s) == HelpTopic::TT_SHELF_BOXES);
    if (t == "A put it on an AUX") {
        const int before = boxes();
        r->a();
        EXPECT(d.screen == tt::Screen::RACK && boxes() == before + 1);
    } else if (t == "\u2191/\u2193 pick a box") {
        r->tap(Button::DPAD_DOWN);
        EXPECT(d.item == 1);
        r->tap(Button::DPAD_UP);
        EXPECT(d.item == 0);
    } else if (t == "\u2190/\u2192 other shelves") {
        r->tap(Button::DPAD_LEFT);
        EXPECT(d.screen == tt::Screen::SHELF && d.tab != tt::SHELF_BOXES);
        r->tap(Button::DPAD_RIGHT);
        EXPECT(d.tab == tt::SHELF_BOXES);
    } else if (t == "START play, again stop") {
        r->start();
        r->run(30);
        EXPECT(r->host.playing_song() && d.open);
        r->start();
        r->run(30);
        EXPECT(!r->host.playing_song());
    } else if (t == "B go back") {
        r->b();
        EXPECT(d.screen == tt::Screen::TABLE && d.open);
        d.screen = tt::Screen::SHELF;
        d.boxFor = songcore::BUS_EXTRA_FIRST;   // as opened from the rack
        r->b();
        EXPECT(d.screen == tt::Screen::RACK && d.open);
    } else {
        return false;
    }
    return true;
}

bool check_tabletop(const Line& line) {
    if (check_shelf_boxes(line)) return true;
    if (check_project_door(line)) return true;
    if (check_strip(line)) return true;
    if (check_click(line)) return true;
    if (check_swing(line)) return true;
    const std::string& t  = line.text;
    const HelpTopic    tp = line.topic;
    using T = HelpTopic;
    const bool boom = tp >= T::TT_DRUM_ACCENT && tp <= T::TT_DRUM_SWITCH;
    const bool drive = tp >= T::TT_DESK_DRIVE && tp <= T::TT_BOX_DRIVE;
    if (tp >= T::TT_JACK_EMPTY && tp <= T::TT_BOX_EQ) { check_insert(line); return true; }
    if (t == "L+A copy, SELECT+B wipe") {
        check_pattern_chords(line);
        return true;
    }
    if (tp == T::TT_CRATE_KIT) { check_kit(line); return true; }
    if (tp == T::TT_PATCH || tp == T::TT_RESET) { check_patch(line); return true; }
    if (tp != T::PROJECT_TABLETOP && !boom && !drive && (tp < T::SCREEN_TT_DRUM || tp > T::TT_MACRO_ADD)) return false;
    if ((boom || tp == T::TT_DRUM_PAD) && check_tt_boom(line)) return true;
    if (tp == T::TT_DESK_SEND || tp == T::TT_LIVE_SEND) {
        check_send(line);
        return true;
    }
    if (tp >= T::TT_DESK_DRIVE && tp <= T::TT_BOX_DRIVE) {
        if (check_drive(line)) return true;
        if (tp == T::TT_BOX_DRIVE) return check_box(line);
        if (tp == T::TT_LIVE_DRIVE || tp == T::TT_LIVE_MIX_DRIVE) check_live(line);
        else check_desk(line);
        return true;
    }
    if (tp >= T::TT_MACRO && tp <= T::TT_MACRO_ADD) {
        check_macro(line);
        return true;
    }
    if (tp == T::TT_CHORD || tp == T::TT_SEQ_CHORD) {
        check_chord(line);
        return true;
    }
    if (tp == T::TT_DESK_TRIM || tp == T::TT_DESK_EQ || tp == T::TT_DESK_FILTER || tp == T::TT_DESK_NO_KNOB) {
        check_desk(line);
        return true;
    }
    if (tp == T::TT_LIVE_TRIM || tp == T::TT_LIVE_EQ || tp == T::TT_LIVE_NO_KNOB) {
        check_live(line);
        return true;
    }
    if (tp >= T::SCREEN_TT_RACK && tp <= T::TT_BOX_SEND) return check_box(line);
    if (tp >= T::SCREEN_TT_DRUM && check_rec(line)) return true;
    if (tp >= T::SCREEN_TT_ORBIT && tp <= T::TT_ORBIT_NO_CABLE) return check_orbit(line);
    if (tp >= T::SCREEN_TT_KNOBROW && tp <= T::TT_KNOBROW_STEP) return check_knob_row(line);

    if (t == "A open TABLETOP") {
        auto r = at(tp);
        r->a();
        EXPECT(r->s.tabletop.open);
        return true;
    }
    if (t == "B there: come back") return false;   // checked with PROJECT's other doors

    const auto view = [](Rig& r) -> tt::DeviceView& { return r.s.tabletop.cursor(); };
    const auto step = [&](Rig& r, int i) { view(r).row = tt::Row::STEPS; view(r).step = i; };
    constexpr int BD = 1 << synth::drums::BD;
    // The step of ACID or MONO under the cursor, with a note put on it through the buttons.
    const auto here = [&](Rig& r) -> const songcore::PhraseStep* {
        return tt::find_step(r.p(), r.s.tabletop.rig.device[r.s.tabletop.device].tracks[0], view(r).pattern,
                             view(r).at());
    };
    const auto noted = [&](Rig& r) {
        const tt::Row row = view(r).row;
        step(r, 4);
        r.a();
        view(r).row = row;
        r.quiet();
    };
    const auto midi = [&](Rig& r) { return songcore::note_to_midi(here(r)->note); };

    if (tp >= T::SCREEN_TT_CRATE && tp < T::TT_REC && check_crate(line)) return true;
    if (tp >= T::TT_TABLE_LIVE && tp < T::SCREEN_TT_CRATE) {
        check_live(line);
        return true;
    }
    if (tp >= T::SCREEN_TT_QUADKEY && tp < T::TT_TABLE_LIVE) {
        check_seq(line);
        return true;
    }
    if (tp >= T::SCREEN_TT_DESK && tp <= T::TT_DESK_FADER) {
        check_desk(line);
        return true;
    }
    if (tp >= T::SCREEN_TT_TABLE && tp < T::SCREEN_TT_QUADKEY) {
        check_table(line);
        return true;
    }

    if (t == "A on a drum: play it" || t == "A play drum") {
        auto r = at(tp);
        view(*r).row = tt::Row::PADS;
        r->a();   // the first press may make the instrument
        const std::string before = songcore::serialize_project(r->p());
        r->quiet();
        r->a();
        EXPECT(r->run(200) > 0.001f);
        EXPECT(songcore::serialize_project(r->p()) == before);
    } else if (t == "A on a step: hit on or off" || t == "A hit on or off") {
        auto r = at(tp);
        step(*r, 4);
        r->a();
        EXPECT(tt_drums(*r, 4) == BD);
        r->a();
        EXPECT(tt_drums(*r, 4) == 0);
    } else if (t == "A+B take the hit off") {
        auto r = at(tp);
        step(*r, 4);
        const std::string before = songcore::serialize_project(r->p());
        r->aB();   // nothing there: nothing happens
        EXPECT(songcore::serialize_project(r->p()) == before);
        r->a();
        r->aB();
        EXPECT(tt_drums(*r, 4) == 0);
    } else if (t == "A+START play drum") {
        auto r = at(tp);
        step(*r, 0);
        r->a();
        for (const tt::Row row : {tt::Row::PADS, tt::Row::STEPS}) {
            view(*r).row = row;
            const std::string before = songcore::serialize_project(r->p());
            EXPECT(sounds_on_a_start(*r));
            EXPECT(songcore::serialize_project(r->p()) == before);
        }
    } else if (t == "START play, again stop") {
        for (const bool live : {false, true}) {
            auto r = at(tp);
            r->b();
            r->b();
            r->host.set_live_mode(live);
            open_panel(*r, boom || tp == T::SCREEN_TT_DRUM || tp == T::TT_DRUM_PAD || tp == T::TT_DRUM_STEP ||
                                   tp == T::TT_PATTERN || tp == T::TT_LENGTH
                               ? 0 : 1);
            step(*r, 0);
            r->a();
            r->quiet();
            r->start(); r->run(30);
            EXPECT(r->host.is_playing() && r->host.playing_song() && r->host.live_mode());
            EXPECT(r->s.tabletop.open);
            r->start(); r->run(30);
            EXPECT(!r->host.is_playing() && r->host.live_mode() == live);
        }
    } else if (t == "R+B mute, R+A solo track") {
        auto r = at(tp);
        view(*r).pad = 1;   // the snare: the drum machine's one track
        const tt::Device& d     = r->s.tabletop.rig.device[r->s.tabletop.device];
        const int         track = d.tracks[0];
        r->latch(Button::B);
        EXPECT(muted_tracks(*r) == 1 << track);
        r->latch(Button::B);
        EXPECT(muted_tracks(*r) == 0);
        r->latch(Button::A);
        EXPECT(muted_tracks(*r) == (0xFF & ~(1 << track)));
        r->latch(Button::A);
        EXPECT(muted_tracks(*r) == 0);
        r->chord(Button::R_SHIFT, Button::B);   // B let go first: as it was
        EXPECT(muted_tracks(*r) == 0 && r->s.tabletop.open);
        // B down a moment before R is the same chord, not B back.
        r->down(Button::B); r->down(Button::R_SHIFT); r->up(Button::R_SHIFT); r->up(Button::B);
        EXPECT(muted_tracks(*r) == 1 << track && r->s.tabletop.open);
    } else if (t == "L+R unmute all") {
        auto r = at(tp);
        r->latch(Button::A);
        EXPECT(muted_tracks(*r) != 0);
        r->chord(Button::L_SHIFT, Button::R_SHIFT);
        EXPECT(muted_tracks(*r) == 0);
    } else if (t == "B or R+\u2191 back to table") {
        for (const bool byB : {true, false}) {
            auto r = at(tp);
            if (byB) r->b();
            else r->chord(Button::R_SHIFT, Button::DPAD_UP);
            EXPECT(r->s.tabletop.open && r->s.tabletop.screen == tt::Screen::TABLE);
            EXPECT(r->s.tabletop.cell == r->s.tabletop.device);
        }
    } else if (t == "\u2191/\u2193 drums or steps" || t == "\u2191 pick another drum" ||
               t == "\u2193 go to its steps") {
        auto r = at(tp);
        view(*r).row = tt::Row::STEPS;
        r->tap(Button::DPAD_UP);
        EXPECT(view(*r).row == tt::Row::PADS);
        r->tap(Button::DPAD_DOWN);
        EXPECT(view(*r).row == tt::Row::STEPS);
    } else if (t == "\u2190/\u2192 pick a drum") {
        auto r = at(tp);
        r->tap(Button::DPAD_RIGHT);
        EXPECT(view(*r).pad == 1);
        r->tap(Button::DPAD_LEFT);
        r->tap(Button::DPAD_LEFT);
        EXPECT(view(*r).pad == tt::PADS - 1);
    } else if (t == "\u2191 go to the patterns") {
        auto r = at(tp);
        r->tap(Button::DPAD_UP);
        EXPECT(view(*r).row == tt::Row::PATTERN);
    } else if (t == "\u2193 go to the drums") {
        auto r = at(tp);
        r->tap(Button::DPAD_DOWN);
        EXPECT(view(*r).row == tt::Row::PADS);
    } else if (t == "\u2190/\u2192 pick a pattern") {
        auto r = at(tp);
        r->tap(Button::DPAD_RIGHT);
        EXPECT(view(*r).slot == 1);
        r->tap(Button::DPAD_LEFT);
        r->tap(Button::DPAD_LEFT);
        EXPECT(view(*r).slot == tt::SLOT_REC);
    } else if (t == "\u2190 patterns, \u2192 SWING") {
        auto r = at(tp);
        r->tap(Button::DPAD_LEFT);
        EXPECT(view(*r).slot == tt::PATTERNS - 1);
        r->tap(Button::DPAD_RIGHT);
        r->tap(Button::DPAD_RIGHT);
        EXPECT(view(*r).slot == tt::SLOT_SWING);
    } else if (t == "B+\u2191/\u2193 next or last pattern") {
        auto r = at(tp);
        r->chord(Button::B, Button::DPAD_UP);
        EXPECT(view(*r).pattern == 1 && r->s.tabletop.open);
        r->chord(Button::B, Button::DPAD_DOWN);
        EXPECT(view(*r).pattern == 0 && r->s.tabletop.open);
    } else if (t == "B+\u2190/\u2192 next or last 16 steps") {
        auto r = at(tp);
        r->chord(Button::B, Button::DPAD_RIGHT);
        EXPECT(view(*r).page == 0);   // 16 steps are one page
        const tt::Row row = view(*r).row;
        const int     slot = view(*r).slot;
        view(*r).row  = tt::Row::PATTERN;
        view(*r).slot = tt::SLOT_LENGTH;
        r->chord(Button::A, Button::DPAD_UP);
        view(*r).row  = row;
        view(*r).slot = slot;
        r->chord(Button::B, Button::DPAD_RIGHT);
        EXPECT(view(*r).page == 1 && r->s.tabletop.open);
        r->chord(Button::B, Button::DPAD_LEFT);
        EXPECT(view(*r).page == 0 && r->s.tabletop.open);
    } else if (t == "L+START all tracks play it") {
        auto r = at(tp);
        r->chord(Button::B, Button::DPAD_UP);
        const tt::Row row = view(*r).row;
        view(*r).row  = tt::Row::STEPS;
        view(*r).step = 0;
        r->a();   // a kick in pattern 2
        view(*r).row = row;
        r->quiet();
        r->chord(Button::L_SHIFT, Button::START);
        r->run(30);
        const int kick = r->s.tabletop.rig.device[r->s.tabletop.device].tracks[0];
        EXPECT(r->host.playing_song() && r->host.live_mode() && r->s.tabletop.open);
        EXPECT(r->host.playheads(kick).songRow == 1);
        r->chord(Button::B, Button::DPAD_DOWN);   // queues the drum machine back to pattern 1
        r->chord(Button::L_SHIFT, Button::START);
        // The whole row: track 1 has a chain on it, and the tracks without one are queued to stop.
        EXPECT(r->host.live_queue(0).targetRow == 0);
        for (int track = 1; track < 8; ++track) {
            const songcore::LiveSlot q = r->host.live_queue(track);
            EXPECT(q.stop || q.targetRow == 0);
        }
    } else if (t == "A show it, playing: queue it" || t == "A again: start it next bar") {
        auto r = at(tp);
        view(*r).row  = tt::Row::STEPS;
        view(*r).step = 0;
        r->a();   // a hit, so pattern 1 sounds
        view(*r).row  = tt::Row::PATTERN;
        view(*r).slot = 1;
        r->a();
        EXPECT(view(*r).pattern == 1 && !r->host.is_playing());
        view(*r).slot = 0;
        r->a();
        r->start(); r->run(30);
        view(*r).slot = 2;
        r->a();
        const tt::Device& d = r->s.tabletop.rig.device[0];
        for (int i = 0; i < d.trackCount; ++i) {
            const songcore::LiveSlot q = r->host.live_queue(d.tracks[i]);
            EXPECT(view(*r).pattern == 2 && q.targetRow == 2 && !q.immediate);
        }
        if (t == "A again: start it next bar") {
            r->a();
            for (int i = 0; i < d.trackCount; ++i) {
                const songcore::LiveSlot q = r->host.live_queue(d.tracks[i]);
                EXPECT(q.targetRow == 2 && q.immediate);
            }
        }
    } else if (t == "A+\u2190/\u2192 1 step less or more") {
        auto r = at(tp);
        const auto length = [&] { return tt::pattern_length(r->p(), r->s.tabletop.rig.device[0], 0); };
        r->chord(Button::A, Button::DPAD_LEFT);
        EXPECT(length() == 15);
        r->chord(Button::A, Button::DPAD_RIGHT);
        EXPECT(length() == 16);
    } else if (t == "A+\u2191/\u2193 8 steps more or less") {
        auto r = at(tp);
        const auto length = [&] { return tt::pattern_length(r->p(), r->s.tabletop.rig.device[0], 0); };
        r->chord(Button::A, Button::DPAD_UP);
        EXPECT(length() == 24);
        r->chord(Button::A, Button::DPAD_DOWN);
        EXPECT(length() == 16);
    } else if (t == "A+B back to 16 steps") {
        auto r = at(tp);
        const auto length = [&] { return tt::pattern_length(r->p(), r->s.tabletop.rig.device[0], 0); };
        r->chord(Button::A, Button::DPAD_LEFT);
        r->aB();
        EXPECT(length() == 16 && r->s.tabletop.open);
    } else if (t == "R+\u2190/\u2192 device, R+\u2193 mixer") {
        auto r = at(tp);
        const int was = r->s.tabletop.device;
        r->chord(Button::R_SHIFT, Button::DPAD_RIGHT);
        EXPECT(r->s.tabletop.device == (was + 1) % r->s.tabletop.rig.count && r->s.tabletop.open);
        r->chord(Button::R_SHIFT, Button::DPAD_LEFT);
        EXPECT(r->s.tabletop.device == was && r->s.tabletop.open);
        r->chord(Button::R_SHIFT, Button::DPAD_DOWN);
        EXPECT(r->s.tabletop.desk() && r->s.tabletop.open);
    } else if (t == "A on a step: note on or off" || t == "A note on or off") {
        auto r = at(tp);
        step(*r, 4);
        r->a();
        const int id = r->s.tabletop.rig.device[1].instrument;
        EXPECT(here(*r) && songcore::step_has_note(*here(*r)) && here(*r)->instrument == id);
        r->a();
        EXPECT(here(*r) && !songcore::step_has_note(*here(*r)));
    } else if (t == "A+\u2190/\u2192 note down or up" || t == "A+\u2190/\u2192 1 semitone") {
        auto r = at(tp);
        noted(*r);
        step(*r, 4);
        const int was = midi(*r);
        r->chord(Button::A, Button::DPAD_RIGHT);
        EXPECT(midi(*r) == was + 1);
        r->chord(Button::A, Button::DPAD_LEFT);
        EXPECT(midi(*r) == was);
    } else if (t == "A+\u2191/\u2193 1 octave") {
        auto r = at(tp);
        noted(*r);
        step(*r, 4);
        const int was = midi(*r);
        r->chord(Button::A, Button::DPAD_UP);
        EXPECT(midi(*r) == was + 12);
        r->chord(Button::A, Button::DPAD_DOWN);
        EXPECT(midi(*r) == was);
    } else if (t == "A+B delete, empty: note OFF") {
        auto r = at(tp);
        step(*r, 4);
        r->aB();
        EXPECT(here(*r) && songcore::note_is_off(here(*r)->note));
        r->aB();
        EXPECT(here(*r) && here(*r)->note == songcore::Note::EMPTY());
        r->a();
        r->aB();
        EXPECT(here(*r) && midi(*r) < 0);   // gone: an OFF where a note before it rang
    } else if (t == "A accent on or off") {
        auto r = at(tp);
        noted(*r);
        r->a();
        EXPECT(here(*r)->volume == 0x7F);
        r->a();
        EXPECT(here(*r)->volume == 0x60);
    } else if (t == "A slide on or off") {
        auto r = at(tp);
        noted(*r);
        r->a();
        EXPECT(here(*r)->fx[0].type == songcore::FX_LEG && here(*r)->fx[0].value == 0);
        r->a();
        EXPECT(here(*r)->fx[0].type == songcore::FX_NONE);
    } else if (t == "\u2190/\u2192 pick a step") {
        auto r = at(tp);
        r->tap(Button::DPAD_RIGHT);
        EXPECT(view(*r).step == 1);
        r->tap(Button::DPAD_LEFT);
        r->tap(Button::DPAD_LEFT);
        EXPECT(view(*r).step == 15);
    } else if (t == "\u2191/\u2193 pick a row") {
        auto r = at(tp);
        const tt::Row row   = view(*r).row;
        const bool    top   = row == tt::Row::PATTERN;
        r->tap(top ? Button::DPAD_DOWN : Button::DPAD_UP);
        EXPECT(view(*r).row != row);
        r->tap(top ? Button::DPAD_UP : Button::DPAD_DOWN);
        EXPECT(view(*r).row == row);
    } else if (t == "\u2190/\u2192 pick a knob") {
        auto r = at(tp);
        r->tap(Button::DPAD_RIGHT);
        EXPECT(view(*r).knob == 1);
        r->tap(Button::DPAD_LEFT);
        r->tap(Button::DPAD_LEFT);
        EXPECT(view(*r).knob == synth::va::acid_engine().paramCount - 1);
    } else if (t == "A+\u2190/\u2192 by 1, A+\u2191/\u2193 by 16" || t == "A+B reset to default") {
        auto r = at(tp);
        view(*r).knob = 1;   // CUTOFF
        const synth::va::Engine& e     = synth::va::acid_engine();
        const auto               value = [&] {
            return songcore::va_value(r->p().instruments[static_cast<size_t>(
                                          r->s.tabletop.rig.device[1].instrument)], e, 1);
        };
        r->chord(Button::A, Button::DPAD_RIGHT);
        EXPECT(value() == e.params[1].def + 1);
        if (t == "A+B reset to default") {
            r->aB();
            EXPECT(value() == e.params[1].def && r->s.tabletop.open);
        } else {
            r->chord(Button::A, Button::DPAD_UP);
            EXPECT(value() == e.params[1].def + 17);
            r->chord(Button::A, Button::DPAD_DOWN);
            r->chord(Button::A, Button::DPAD_LEFT);
            EXPECT(value() == e.params[1].def);
        }
    } else if (t == "A+START play instrument") {
        auto r = at(tp);
        const std::string before = songcore::serialize_project(r->p());
        EXPECT(sounds_on_a_start(*r));
        EXPECT(songcore::serialize_project(r->p()) == before);
    } else {
        std::printf("NO CHECK topic %d \"%s\"\n", static_cast<int>(tp), t.c_str());
        ++g_failures;
    }
    return true;
}

// A button held over TABLETOP names itself in the top panel, which draws
// the guide's words.
void check_tabletop_held() {
    const Line line{HelpTopic::NONE, "tabletop held names"};
    Canvas canvas;
    const auto hints = [&canvas](Rig& r) {
        const GuideLines g = guide_lines(canvas, r.s);
        return g.line[1].text + "\n" + g.line[2].text;
    };
    const std::pair<Button, const char*> held[] = {
        {Button::A, "A+B take the hit off"},          {Button::B, "B+\u2190/\u2192 next or last 16 steps"},
        {Button::L_SHIFT, "L+A copy, SELECT+B wipe"}, {Button::R_SHIFT, "R+B mute, R+A solo track"},
        {Button::START, "START play, again stop"}};
    for (const auto& h : held) {
        auto r = at(HelpTopic::TT_DRUM_STEP);
        r->s.statusMessage.clear();
        r->down(h.first);
        // A and B wait for their release, so the popup is still up.
        EXPECT(r->s.tabletop.open);
        if (hints(*r).find(h.second) == std::string::npos)
            std::printf("held over TABLETOP: \"%s\" not in \"%s\"\n", h.second, hints(*r).c_str());
        EXPECT(hints(*r).find(h.second) != std::string::npos);
        r->up(h.first);
    }
    const std::pair<HelpTopic, std::pair<Button, const char*>> rows[] = {
        {HelpTopic::TT_PATTERN, {Button::L_SHIFT, "L+START all tracks play it"}},
        {HelpTopic::TT_PATTERN, {Button::B, "B+\u2191/\u2193 next or last pattern"}},
        {HelpTopic::TT_LENGTH, {Button::A, "A+\u2190/\u2192 1 step less or more"}},
        {HelpTopic::TT_LENGTH, {Button::B, "B+\u2191/\u2193 next or last pattern"}},
        {HelpTopic::TT_NOTE_STEP, {Button::A, "A+\u2190/\u2192 1 semitone"}},
        {HelpTopic::TT_NOTE_STEP, {Button::R_SHIFT, "R+\u2190/\u2192 device, R+\u2193 mixer"}},
        {HelpTopic::TT_KNOB, {Button::A, "A+B reset to default"}},
        {HelpTopic::TT_DESK_KNOB, {Button::R_SHIFT, "R+B mute, R+A solo track"}},
        {HelpTopic::TT_DESK_FADER, {Button::A, "A+B reset to default"}},
        {HelpTopic::TT_DESK_MUTE, {Button::B, "B or R+\u2191 go back"}},
        {HelpTopic::TT_TABLE_DEVICE, {Button::A, "A+B take a device off"}},
        {HelpTopic::TT_TABLE_DEVICE, {Button::R_SHIFT, "R+B mute, R+A solo device"}},
        {HelpTopic::TT_TABLE_MIXER, {Button::START, "START play, again stop"}},
        {HelpTopic::TT_SEQ_STEP, {Button::A, "A+\u2190/\u2192 1 semitone"}},
        {HelpTopic::TT_SEQ_KNOB, {Button::B, "B+\u2191/\u2193 next or last pattern"}},
        {HelpTopic::TT_ARP_KEY, {Button::A, "A+B lift all keys"}},
        {HelpTopic::TT_TABLE_SEQ, {Button::A, "A+B take it off"}},
        {HelpTopic::SCREEN_TT_MIDI, {Button::A, "A+B pull it out"}}};
    for (const auto& row : rows) {
        auto r = at(row.first);
        r->s.statusMessage.clear();
        r->down(row.second.first);
        if (hints(*r).find(row.second.second) == std::string::npos)
            std::printf("held over TABLETOP: \"%s\" not in \"%s\"\n", row.second.second, hints(*r).c_str());
        EXPECT(hints(*r).find(row.second.second) != std::string::npos);
        r->up(row.second.first);
    }
}

// "hold R, move a slider: map it" and "hold L, move a slider: free it", at the first value down the
// screen from where the topic shows.
void check_slider(const Line& line) {
    auto r = at(line.topic);
    const auto held = [&](Button b, int pos) {
        r->event(b, true);
        r->d->slider_move(0, pos);
        r->event(b, false);
    };
    const songcore::SliderMap& m = r->p().sliders[0];
    for (int i = 0; i < 24 && m.kind == songcore::SliderKind::NONE; ++i) {
        held(Button::R_SHIFT, 1 + i);
        if (m.kind == songcore::SliderKind::NONE) r->tap(Button::DPAD_DOWN);
    }
    EXPECT(m.kind != songcore::SliderKind::NONE);
    if (line.text == "hold R, move a slider: map it") {
        const SliderFace face = r->d->slider_face(0);
        EXPECT(face.mapped && !face.name.empty());
        // Past the value and it writes: both ends of its travel.
        r->d->slider_move(0, 0);
        r->d->slider_move(0, SLIDER_TOP);
        const std::string top = r->d->slider_face(0).value;
        r->d->slider_move(0, 0);
        EXPECT(r->d->slider_face(0).value != top);
    } else {
        held(Button::L_SHIFT, 200);
        EXPECT(m.kind == songcore::SliderKind::NONE && !r->d->slider_face(0).mapped);
    }
}

// TAPE: on PROJECT's EXPORT row, and on either mixer's MIX strip.
bool check_tape(const Line& line) {
    const std::string& t  = line.text;
    const HelpTopic    tp = line.topic;
    if (tp != HelpTopic::PROJECT_EXPORT_TAPE && tp != HelpTopic::TT_DESK_TAPE && tp != HelpTopic::TT_LIVE_TAPE)
        return false;
    auto       r    = at(tp);
    tt::State& d    = r->s.tabletop;
    const bool live = tp == HelpTopic::TT_LIVE_TAPE;
    EXPECT(r->topic() == tp);
    if (t == "A tape on or off") {
        r->a();
        EXPECT(r->s.tapeOn && !r->s.take.isOpen);
        r->run(20);
        r->a();
        EXPECT(!r->s.tapeOn && r->s.take.isOpen && r->s.take.recorded);
    } else if (t == "\u2191 go to the MIX fader") {
        r->tap(Button::DPAD_UP);
        EXPECT(live ? d.mixRow == tt::MixRow::FADER : d.desk_row() == tt::DeskRow::FADER);
    } else if (t == "\u2190/\u2192 pick a track" || t == "\u2190/\u2192 pick a group") {
        const auto where = [&] { return live ? d.channel : d.strip; };
        const int  mix   = where();
        r->tap(Button::DPAD_LEFT);
        EXPECT(where() == mix - 1);
        r->tap(Button::DPAD_RIGHT);
        EXPECT(where() == mix);
    } else if (t == "START play, again stop") {
        r->start();
        EXPECT(r->host.is_playing() && !r->s.tapeOn);
        r->start();
        EXPECT(!r->host.is_playing());
    } else if (t == "B or R+\u2191 go back") {
        r->b();
        EXPECT(d.open && !d.desk());
        r = at(tp);
        r->chord(Button::R_SHIFT, Button::DPAD_UP);
        EXPECT(r->s.tabletop.open && !r->s.tabletop.desk());
    } else {
        return false;
    }
    return true;
}

// SETTINGS, the synths' ages and ACID's batteries: the value the line is about changes, and it alone.
bool check_unit(const Line& line) {
    if (line.topic != HelpTopic::SET_UNIT_AGE && line.topic != HelpTopic::SET_UNIT_BATTERY) return false;
    if (line.text != "A+D-PAD change") return false;
    auto r = at(line.topic);
    const bool battery = line.topic == HelpTopic::SET_UNIT_BATTERY;
    r->aRight();
    int aged = 0;
    for (int u = 0; u < synth::unit::UNITS; ++u) aged += r->s.settings.unitAge[u] != 0;
    EXPECT(r->s.settings.acidBattery == (battery ? 1 : 0) && aged == (battery ? 0 : 1));
    r->aLeft();
    EXPECT(r->s.settings.acidBattery == 0);
    for (int u = 0; u < synth::unit::UNITS; ++u) EXPECT(r->s.settings.unitAge[u] == 0);
    return true;
}

// SETTINGS > BUFFER: both ways of the D-pad walk the sizes, AUTO first and round again.
bool check_buffer(const Line& line) {
    if (line.topic != HelpTopic::SET_BUFFER || line.text != "A+D-PAD pick size") return false;
    auto r = at(line.topic);
    EXPECT(r->s.settings.audioBuffer == 0);
    r->aRight();
    EXPECT(r->s.settings.audioBuffer == 128);
    r->aRight();
    EXPECT(r->s.settings.audioBuffer == 256);
    r->aLeft();
    r->aLeft();
    EXPECT(r->s.settings.audioBuffer == 0);
    r->aLeft();
    EXPECT(r->s.settings.audioBuffer == 2048);
    r->aRight();
    EXPECT(r->s.settings.audioBuffer == 0);
    r->aUp();
    EXPECT(r->s.settings.audioBuffer != 0);
    r->aDown();
    EXPECT(r->s.settings.audioBuffer == 0);
    return true;
}

// The transport's lines.
bool check_transport(const Line& line) {
    if (line.text == "SELECT+START play from 00") {
        auto r = at(line.topic);
        r->p().tracks[0].chainRefs = {0, 0, 0};
        const auto row = [&] { r->run(30); return r->host.playheads(0).songRow; };
        const auto press = [&] { r->chord(Button::SELECT, Button::START); };
        r->host.play_song(2);
        EXPECT(row() == 2);
        r->host.stop();
        press();   // stopped
        EXPECT(r->host.playing_song() && row() == 0 && !r->s.helpFull);
        r->host.play_song(2);
        EXPECT(row() == 2);
        press();   // playing
        EXPECT(r->host.playing_song() && row() == 0 && !r->s.helpFull);
        return true;
    }
    if (line.text == "L+B select, B copy, L+A paste") {
        auto r = at(line.topic);
        fill_if_empty(*r);
        select_two(*r);
        EXPECT(r->s.selection.active);
        r->b();
        EXPECT(!r->s.selection.active && r->s.clipboard->has_data());
        r->s.songCursor.row = 4;
        r->chord(Button::L_SHIFT, Button::A);
        EXPECT(songcore::chain_at(r->p(), 0, 4) == 0);
        return true;
    }
    return false;
}

// The lines of OVERDUB, the length box, the AUTO row and a step being set, on ACID.
bool check_lanes(const Line& line) {
    if (line.topic < HelpTopic::TT_OVERDUB || line.topic > HelpTopic::TT_AUTO_EDIT) return false;
    namespace tt = pt::tabletop;
    const std::string& t    = line.text;
    const HelpTopic    tp   = line.topic;
    auto               r    = at(tp);
    tt::State&         d    = r->s.tabletop;
    EXPECT(help_topic(r->s) == tp);
    const tt::Device& dev   = d.rig.device[d.device];
    EXPECT(dev.kind == tt::DeviceKind::ACID);
    auto&      v      = d.cursor();
    const auto holds  = [&](int step, int knob = -1) { return tt::lane_holds(r->p(), dev, v.pattern, step, knob); };
    const auto value  = [&](int step, int knob) { return tt::lane_value(r->p(), dev, v.pattern, step, knob); };
    const auto length = [&] { return tt::lane_length(r->p(), dev, v.pattern, 16); };
    const auto locked = [&] { return tt::lane_locked(r->p(), dev, v.pattern); };
    // A step with a knob set on it, and the cursor back on its box.
    const auto set_step = [&] {
        if (tp != HelpTopic::TT_AUTO_EDIT) r->a();
        v.knob = 1;
        r->chord(Button::A, Button::DPAD_UP);
        if (tp != HelpTopic::TT_AUTO_EDIT) r->b();
    };

    if (t == "A overdub on or off") {
        r->a();
        EXPECT(!d.rec.overdub);
        r->a();
        EXPECT(d.rec.overdub);
    } else if (t == "\u2190/\u2192 pick on this row") {
        r->tap(Button::DPAD_LEFT);
        EXPECT(v.slot == tt::SLOT_REC);
        r->tap(Button::DPAD_RIGHT);
        EXPECT(v.slot == tt::SLOT_OVERDUB);
    } else if (t == "R+START record on or off") {
        r->chord(Button::R_SHIFT, Button::START);
        EXPECT(d.rec.armed);
        r->chord(Button::R_SHIFT, Button::START);
        EXPECT(!d.rec.armed);
    } else if (t == "A lock on or off") {
        r->a();
        EXPECT(!locked());
        r->a();
        EXPECT(locked());
    } else if (t == "A+\u2190/\u2192 1 step less or more") {
        r->a();
        r->chord(Button::A, Button::DPAD_LEFT);
        EXPECT(length() == 15);
        r->chord(Button::A, Button::DPAD_RIGHT);
        EXPECT(length() == 16);
    } else if (t == "A+\u2191/\u2193 8 steps more or less") {
        r->a();
        r->chord(Button::A, Button::DPAD_UP);
        EXPECT(length() == 24);
        r->chord(Button::A, Button::DPAD_DOWN);
        EXPECT(length() == 16);
    } else if (t == "A+B lock on") {
        r->a();
        r->aB();
        EXPECT(locked());
    } else if (t == "A set this step") {
        r->a();
        EXPECT(d.editing_lane() && d.laneEdit == 0);
    } else if (t == "A+B clear this step") {
        set_step();
        EXPECT(holds(0));
        r->aB();
        EXPECT(!holds(0));
    } else if (t == "A+B clear this knob here") {
        set_step();
        EXPECT(holds(0, 1));
        r->aB();
        EXPECT(!holds(0, 1) && d.editing_lane());
    } else if (t == "A+\u2190/\u2192 by 1, A+\u2191/\u2193 by 16") {
        v.knob         = 1;
        const int was  = value(0, 1);
        r->chord(Button::A, Button::DPAD_RIGHT);
        EXPECT(value(0, 1) == was + 1 && value(1, 1) == was);
        r->chord(Button::A, Button::DPAD_LEFT);
        r->chord(Button::A, Button::DPAD_UP);
        EXPECT(value(0, 1) == was + 16);
        r->chord(Button::A, Button::DPAD_DOWN);
        EXPECT(value(0, 1) == was);
    } else if (t == "\u2190/\u2192/\u2191/\u2193 pick a knob") {
        v.knob = 0;
        r->tap(Button::DPAD_RIGHT);
        EXPECT(v.knob == 1);
        r->tap(Button::DPAD_LEFT);
        r->tap(Button::DPAD_DOWN);
        EXPECT(v.knob > 1);
        r->tap(Button::DPAD_UP);
        EXPECT(v.knob == 0 && d.editing_lane());
    } else if (t == "B done") {
        r->b();
        EXPECT(!d.editing_lane() && v.row == tt::Row::AUTO && d.screen == tt::Screen::DEVICE);
    } else if (t == "A+START play instrument") {
        r->chord(Button::A, Button::START);
        EXPECT(d.editing_lane() && !r->host.is_playing());
    } else if (t == "\u2190/\u2192 pick a step") {
        r->tap(Button::DPAD_RIGHT);
        EXPECT(v.step == 1);
    } else if (t == "\u2191/\u2193 pick a row") {
        const tt::Row was = v.row;
        r->tap(Button::DPAD_UP);
        EXPECT(v.row != was);
        r->tap(Button::DPAD_DOWN);
        EXPECT(v.row == was);
    } else if (t == "B+\u2190/\u2192 next or last 16 steps") {
        v.row = tt::Row::LANE;
        r->a();
        r->chord(Button::A, Button::DPAD_UP);
        v.row = tt::Row::AUTO;
        r->chord(Button::B, Button::DPAD_RIGHT);
        EXPECT(v.lanePage == 1);
        r->chord(Button::B, Button::DPAD_LEFT);
        EXPECT(v.lanePage == 0);
    } else if (t == "B+\u2191/\u2193 next or last pattern") {
        r->chord(Button::B, Button::DPAD_UP);
        EXPECT(v.pattern == 1);
        r->chord(Button::B, Button::DPAD_DOWN);
        EXPECT(v.pattern == 0);
    } else if (t == "R+\u2190/\u2192 device, R+\u2193 mixer") {
        const int was = d.device;
        r->chord(Button::R_SHIFT, Button::DPAD_RIGHT);
        EXPECT(d.device != was);
        r->chord(Button::R_SHIFT, Button::DPAD_LEFT);
        r->chord(Button::R_SHIFT, Button::DPAD_DOWN);
        EXPECT(d.screen == tt::Screen::DESK);
    } else if (t == "START play, again stop") {
        r->tap(Button::START);
        EXPECT(r->host.is_playing());
        r->tap(Button::START);
        EXPECT(!r->host.is_playing());
    } else if (t == "R+B mute, R+A solo track") {
        const auto muted = [&] { return r->p().tracks[static_cast<size_t>(dev.tracks[0])].mute; };
        r->latch(Button::B);
        EXPECT(muted());
        r->latch(Button::B);
        r->latch(Button::A);
        EXPECT(!muted() && d.screen == tt::Screen::DEVICE);
    } else if (t == "B or R+\u2191 back to table") {
        r->b();
        EXPECT(d.screen == tt::Screen::TABLE);
    } else {
        return false;
    }
    return true;
}

// DEFEAT on the MVERB box.
bool check_defeat(const Line& line) {
    if (line.topic != HelpTopic::TT_BOX_DEFEAT) return false;
    namespace tt = pt::tabletop;
    const std::string& t = line.text;
    auto               r = at(line.topic);
    tt::State&         d = r->s.tabletop;
    EXPECT(help_topic(r->s) == HelpTopic::TT_BOX_DEFEAT);
    const auto on = [&] { return r->p().fxSlots[songcore::BUS_EXTRA_FIRST].fx[songcore::BUS_MVERB_DEFEAT]; };
    if (t == "A on or off") {
        r->a();
        EXPECT(on() == 1);
        r->a();
        EXPECT(on() == 0);
    } else if (t == "A+B off") {
        r->a();
        r->aB();
        EXPECT(on() == 0);
    } else if (t == "\u2190/\u2192 pick a knob") {
        const int was = d.boxKnob;
        r->tap(Button::DPAD_RIGHT);
        EXPECT(d.boxKnob != was);
        r->tap(Button::DPAD_LEFT);
        EXPECT(d.boxKnob == was);
    } else if (t == "\u2191/\u2193 knobs or sends") {
        r->tap(Button::DPAD_DOWN);
        EXPECT(d.boxRow == 1);
        r->tap(Button::DPAD_UP);
        EXPECT(d.boxRow == 0);
    } else if (t == "R+\u2190/\u2192 next or last box") {
        r->chord(Button::R_SHIFT, Button::DPAD_RIGHT);
        EXPECT(d.rack != songcore::BUS_EXTRA_FIRST);
        r->chord(Button::R_SHIFT, Button::DPAD_LEFT);
        EXPECT(d.rack == songcore::BUS_EXTRA_FIRST);
    } else if (t == "START play, again stop") {
        r->tap(Button::START);
        EXPECT(r->host.is_playing());
        r->tap(Button::START);
        EXPECT(!r->host.is_playing());
    } else if (t == "B or R+\u2191 back to boxes") {
        r->b();
        EXPECT(d.screen == tt::Screen::RACK);
    } else {
        return false;
    }
    return true;
}

bool check_line(const Line& line) {
    if (check_defeat(line)) return true;
    if (check_lanes(line)) return true;
    if (check_buffer(line)) return true;
    if (check_transport(line)) return true;
    if (check_unit(line)) return true;
    if (check_tape(line)) return true;
    if (line.text == "hold R, move a slider: map it" || line.text == "hold L, move a slider: free it") {
        check_slider(line);
        return true;
    }
    if (check_tabletop(line)) return true;
    const std::string& t  = line.text;
    const HelpTopic    tp = line.topic;
    using T = HelpTopic;

    Setup arp;
    if (arp_place(tp, arp) && check_arp(line)) return true;

    if (t == "R+A make arpeggio") {
        auto r = at(tp);
        r->chord(Button::R_SHIFT, Button::A);
        EXPECT(r->s.arp.isOpen);
        return true;
    }
    if (check_record(line)) return true;
    if (check_rack(line)) return true;

    if (check_feel(line)) return true;
    if (tp >= T::SCREEN_BOOM && tp <= T::INST_BOOM_PANEL) { check_boom(line); return true; }

    if (tp == T::SCREEN_FILE_BROWSER) { check_browser(line); return true; }
    if (tp == T::FILE_GET && (t == "A open the page" || t == "A or B close the address")) {
        check_get(line);
        return true;
    }

    // ── steps ──
    long n = 0, m = 0;
    if (std::sscanf(t.c_str(), "A+←/→ by %ld, A+↑/↓ by %ld", &n, &m) == 2) { check_steps(line, n, m); return true; }
    if (t == "A+←/→ semitone, A+↑/↓ octave") { check_steps(line, 1, 12); return true; }
    if (t == "A+←/→ note, A+↑/↓ octave")     { check_steps(line, 1, 12); return true; }
    if (t == "A+←/→ semitone, A+↑/↓ by 16")  { check_steps(line, 1, 16); return true; }
    if (t == "A+←/→ fine, A+↑/↓ coarse")     { check_steps(line, 0, 0); return true; }
    if (t == "A+←/→ by 0.1 dB, A+↑/↓ by 1 dB") { check_steps(line, 1, 10); return true; }
    if (t == "A+←/→ by 1 ms, A+↑/↓ by 10 ms")  { check_steps(line, 1, 10); return true; }

    if (t == "A+←/→ by 1" || t == "A+↑/↓ by 16 (instrument only)") {
        const bool instrument = t != "A+←/→ by 1";
        const songcore::MapScope want = instrument ? songcore::MapScope::INSTRUMENT : songcore::MapScope::TRACK;
        auto r = at(tp);
        songcore::MidiMapping& map = r->p().midiMappings.at(static_cast<size_t>(r->s.midiMapCursor.row));
        for (const songcore::MapDest& d : songcore::MAP_DESTS)
            if (d.scope == want) { map.dest = static_cast<uint8_t>(d.id); break; }
        map.scopeIndex = 0;
        if (instrument) { r->aUp(); EXPECT(map.scopeIndex == 16); r->aDown(); }
        else            { r->aRight(); EXPECT(map.scopeIndex == 1); r->aLeft(); }
        EXPECT(map.scopeIndex == 0);
        return true;
    }

    // ── A+B: back to what the line says ──
    static const std::map<std::string, long> RESETS = {
        {"A+B reset to 0", 0},    {"A+B reset to 00", 0x00}, {"A+B reset to 06", 0x06}, {"A+B reset to 10", 0x10},
        {"A+B reset to 12", 12},  {"A+B reset to 28", 0x28}, {"A+B reset to 40", 0x40}, {"A+B reset to 60", 0x60},
        {"A+B reset to 7F", 0x7F}, {"A+B reset to 80", 0x80}, {"A+B reset to FF", 0xFF}, {"A+B reset to +0", 24},
        {"A+B reset to 0.0", 120}, {"A+B reset to middle", 0x80}, {"A+B reset free time to 40", 0x40},
        {"A+B reset to 1", 0},    {"A+B reset to 48", 1},    {"A+B reset to C-4", 60},
        {"A+B reset to CHROMATIC", 0}, {"A+B reset to STRAIGHT", 0}, {"A+B reset to DEFAULT", 0},
        {"A+B reset to DIGITAL", 0},   {"A+B reset to CSAW", 0},     {"A+B reset to the first", 1},
    };
    if (const auto it = RESETS.find(t); it != RESETS.end()) { check_reset(line, it->second); return true; }
    if (t == "A+B reset to --" || t == "A+B reset to ----") { check_reset(line, -1, /*wantEmpty=*/true); return true; }
    if (t == "A+B reset" && ((tp >= T::FX_BUS_FILTER && tp <= T::FX_BUS_MVERB) || tp == T::FX_BUS_BBD)) {   // every cell of the bus's type
        const auto first_cell = at(tp);
        const int  bus   = effects_row_bus(first_cell->s.effectsCursorRow);
        const EffectsLines rows = effects_lines(first_cell->s.project);
        int tried = 0;
        for (int l = 0; l < rows.count; ++l)
            for (int c = 0; c < rows.line[l].count; ++c) {
                const int row = rows.line[l].cell[c];
                if (rows.line[l].section != effects_bus_section(bus) || effects_row_field(row) < EFFECTS_FIELD_FX)
                    continue;
                auto r = at(tp);
                r->s.effectsCursorRow = row;
                r->aB();
                const long def = read(*r).v;
                r->aRight();
                if (read(*r).v == def) r->aLeft();
                EXPECT(read(*r).v != def);
                r->aB();
                EXPECT(read(*r).v == def);
                if (read(*r).v != def) std::printf("  row %d default %ld reads %ld\n", row, def, read(*r).v);
                ++tried;
            }
        EXPECT(tried > 0);
        return true;
    }
    if (t == "A+B reset to default" || t == "A+B reset" || t == "A+B reset to AUTO" ||
        t == "A+B reset to song TEMPO") {
        auto r = at(tp);
        r->aB();
        const Value first = read(*r);
        r->aUp();
        if (read(*r).v == first.v) r->aDown();
        if (read(*r).v == first.v) r->aRight();
        if (read(*r).v == first.v) r->aLeft();
        EXPECT(read(*r).v != first.v);
        r->aB();
        EXPECT(read(*r).v == first.v);
        return true;
    }
    if (t == "A+B reset to lowest" || t == "A+B reset to highest") {
        auto r = at(tp);
        const Value v0 = read(*r);
        const long want = t == "A+B reset to lowest" ? v0.lo : v0.hi;
        check_reset(line, want);
        return true;
    }
    if (t == "A+B to the very start" || t == "A+B to the very end") {
        auto r = at(tp);
        se_select_middle(*r);
        r->aB();
        EXPECT(t == "A+B to the very start" ? r->s.sampleEditor.selectionStart == 0
                                            : r->s.sampleEditor.selectionEnd == r->s.sampleEditor.totalFrames);
        return true;
    }

    // ── the D-pad with A ──
    if (starts(t, "A+D-PAD on tick")) {
        auto r = at(tp);
        r->s.grooveQuantize = 2;
        r->s.grooveCursor = {0, 1};
        for (int i = 0; i < 4; ++i) r->p().grooves[0].steps[static_cast<size_t>(i)] = 0x0C;
        const auto two = [&] { return std::make_pair(r->p().grooves[0].steps[0], r->p().grooves[0].steps[2]); };
        const auto was = two();
        r->aRight();
        EXPECT(two().first != was.first && two().second != was.second);
        return true;
    }
    if (t == "A+D-PAD step through slices") {
        auto r = at(tp);
        for (Button way : {Button::DPAD_UP, Button::DPAD_DOWN, Button::DPAD_LEFT, Button::DPAD_RIGHT}) {
            auto rr = at(tp);
            const int was = rr->s.sampleEditor.sliceIndex;
            rr->chord(Button::A, way);
            EXPECT(rr->s.sampleEditor.sliceIndex != was);
        }
        return true;
    }
    if (starts(t, "A+D-PAD")) { check_any_dpad(line); return true; }
    if (t == "A+←/→ browse commands" || t == "A+←/→ browse, A+B clear" || t == "A+←/→ browse list" ||
        starts(t, "A+←/→ pick") || t == "A+←/→ change" || t == "A+←/→ change a cell" ||
        t == "A+←/→ step through slices") {
        check_horizontal(line);
        if (t == "A+←/→ browse, A+B clear") {
            auto r = at(tp);
            fill_if_empty(*r);
            r->aB();
            EXPECT(read(*r).empty);
        }
        return true;
    }
    if (t == "A+→ on ----: turn on" || t == "A+→ on --: turn on") {
        auto r = at(tp);
        r->aB();
        EXPECT(read(*r).empty);
        r->aRight();
        EXPECT(!read(*r).empty);
        return true;
    }
    if (t == "A+↑/↓ open command list") {
        for (Button way : {Button::DPAD_UP, Button::DPAD_DOWN}) {
            auto r = at(tp);
            r->down(Button::A); r->tap(way);
            EXPECT(r->s.fxHelper.isOpen);
            r->up(Button::A);
        }
        return true;
    }
    if (t == "Hold A, move, let go: pick") {
        auto r = at(tp);
        const std::string before = songcore::serialize_project(r->p());
        r->down(Button::A); r->tap(Button::DPAD_UP); r->tap(Button::DPAD_RIGHT); r->tap(Button::DPAD_RIGHT);
        r->up(Button::A);
        EXPECT(!r->s.fxHelper.isOpen && songcore::serialize_project(r->p()) != before);
        return true;
    }
    if (t == "A+↑/↓ open full list") {
        auto r = at(tp);
        r->down(Button::A); r->tap(Button::DPAD_UP);
        EXPECT(r->s.mapPicker.isOpen);
        r->up(Button::A);
        return true;
    }

    // ── A+B: clear and delete ──
    if (t == "A+B clear" || t == "A+B clear command" || t == "A+B clear note" || t == "A+B clear, R+→ open" ||
        t == "A+B clear, R+→ open chain" ||
        t == "A+B remove line" || t == "A+B end list here") {
        {
            auto r = at(tp);
            fill_if_empty(*r);
            const size_t maps = r->p().midiMappings.size();
            r->aB();
            if (t == "A+B remove line") EXPECT(r->p().midiMappings.size() == maps - 1);
            else                        EXPECT(read(*r).empty);
        }
        if (t == "A+B clear, R+→ open" || t == "A+B clear, R+→ open chain") {
            auto r = at(tp);
            const ScreenType from = r->s.currentScreen;
            r->chord(Button::R_SHIFT, Button::DPAD_RIGHT);
            EXPECT(r->s.currentScreen != from);
        }
        return true;
    }
    if (t == "A+B on MIN or MAX: reset") {
        for (MapCol col : {MapCol::MIN, MapCol::MAX}) {
            auto r = at(tp);
            r->p().midiMappings.resize(1);
            songcore::MidiMapping& map = r->p().midiMappings[0];
            map.dest = static_cast<uint8_t>(songcore::MAP_DESTS[0].id);
            map.rangeMin = 10; map.rangeMax = 20;
            r->s.midiMapCursor = {0, static_cast<int>(col)};
            r->aB();
            EXPECT(col == MapCol::MIN ? map.rangeMin == songcore::MAP_DESTS[0].min
                                      : map.rangeMax == songcore::MAP_DESTS[0].max);
        }
        return true;
    }
    if (t == "A+B on --- put OFF: end note" || t == "A+B put OFF: end note") {
        auto r = at(tp);
        r->s.phraseCursor = {4, 1};
        r->aB();
        EXPECT(r->p().phrases[0].steps[4].note == songcore::Note::OFF());
        return true;
    }
    if (t == "A+B empty slot, no undo" || t == "A+B on name: empty it") {
        auto r = at(tp);
        r->synth_instrument(0, songcore::InstrumentType::SAMPLER);
        r->host.load_sample(0, write_sample("kick.wav"));
        r->s.currentScreen = ScreenType::INST_POOL; r->s.poolCursorColumn = 0; r->s.currentInstrument = 0;
        r->aB();
        EXPECT(!r->ins().sampleFilePath.has_value());
        return true;
    }
    if (t == "A+B on EQ slot: clear") {
        auto r = at(tp);
        r->s.sampleEditor.fxType = SampleEditorModule::FX_EQ;
        r->s.sampleEditor.fxEqSlot = 5;
        r->aB();
        EXPECT(r->s.sampleEditor.fxEqSlot == -1);
        return true;
    }
    if (t == "A+B on TSTRETCH: reset") {
        auto r = at(tp);
        r->s.sampleEditor.fxType = SampleEditorModule::FX_SYNC;
        r->s.sampleEditor.syncType = SampleEditorModule::SYNC_TSTRETCH;
        r->s.sampleEditor.stretchBpm = 90; r->s.sampleEditor.stretchGrainMs = 80;
        r->aB();
        EXPECT(r->s.sampleEditor.stretchBpm == 0 && r->s.sampleEditor.stretchGrainMs == 40);
        return true;
    }
    if (t == "A+B put it back" || t == "A+B in MANUAL: delete it") {
        const bool manual = t != "A+B put it back";
        auto r = at(tp);
        SampleEditorState& se = r->s.sampleEditor;
        se_cursor(*r, SampleRow::SLICE, 0);
        // TRANSIENT or DIVIDE, then the cursor on the second slice's start.
        for (int i = 0; i < 4 && se.sliceMethod != (manual ? SampleEditorModule::SLICE_MANUAL
                                                           : SampleEditorModule::SLICE_DIVIDE); ++i)
            r->aRight();
        if (manual) {
            se_cursor(*r, SampleRow::SLICE_AT, 0);
            r->start(); r->run(20); r->a();   // a cut at the playhead
        }
        se_cursor(*r, SampleRow::SLICE_AT, 0);
        for (int i = 0; i < 3 && se.sliceIndex == 0; ++i) r->aRight();
        se_cursor(*r, SampleRow::SLICE_AT, 1);
        const auto marks = slice_marks(se);
        if (manual) {
            EXPECT(!marks.empty());
            r->aB();
            EXPECT(slice_marks(se).size() + 1 == marks.size());
        } else {
            r->aUp();
            EXPECT(slice_marks(se) != marks);
            r->aB();
            EXPECT(slice_marks(se) == marks);
        }
        return true;
    }

    // ── A+START ──
    if (starts(t, "A+START play")) {
        auto r = at(tp);
        if (t == "A+START play voice") {
            r->host.load_soundfont(0, write_soundfont("two.sf2"));
            r->s.currentScreen = ScreenType::INSTRUMENT;
            cursor_to_instrument_cell(*r, InstrumentCell::PATCH);
        }
        if (t == "A+START play it") r->s.currentInstrument = 0;
        EXPECT(sounds_on_a_start(*r));
        return true;
    }

    // ── START ──
    if (t == "START play from this row" || t == "START play phrase" || t == "START play song" ||
        t == "START play song from 00" || t == "START play, B close" || t == "START play, again stop" ||
        t == "START play with effect") {
        auto r = at(tp);
        r->quiet();
        if (t == "START play, again stop" && r->s.currentScreen == ScreenType::SAMPLE_EDITOR) {
            r->start(); EXPECT(r->run(30) > 0.001f);
            r->start(); r->run(30); EXPECT(r->run(100) < 0.001f);
            return true;
        }
        if (t == "START play with effect") {
            r->s.sampleEditor.fxType = SampleEditorModule::FX_EQ;
            r->start(); EXPECT(r->run(30) > 0.001f);
            return true;
        }
        const ScreenType screen = r->s.currentScreen;
        const bool overlay = r->s.eq.isOpen || theme_editor_up(r->s);
        if (screen == ScreenType::SONG)  long_song(*r);
        if (screen == ScreenType::CHAIN) long_song(*r);
        r->start();
        if (t == "START play from this row")
            playing_from(line, *r, screen == ScreenType::SONG, screen == ScreenType::SONG ? 2 : -1,
                         screen == ScreenType::CHAIN ? 2 : -1);
        else if (t == "START play phrase") playing_from(line, *r, false, -1, -1);
        else if (t == "START play song from 00") playing_from(line, *r, true, 0, -1);
        else if (t == "START play song") playing_from(line, *r, true, -1, -1);
        else { r->run(30); EXPECT(r->host.is_playing()); }
        if (t == "START play, B close") {
            EXPECT(overlay);
            r->b();
            EXPECT(!r->s.eq.isOpen && !theme_editor_up(r->s));
        } else {
            r->start(); EXPECT(!r->host.is_playing());
        }
        return true;
    }
    if (t == "R+START play song" || t == "R+START play song from here") {
        auto r = at(tp);
        r->quiet();
        long_song(*r);
        r->chord(Button::R_SHIFT, Button::START);
        playing_from(line, *r, true, 2, -1);
        return true;
    }
    if (t == "L+START jump here next") {
        auto r = at(tp);
        long_song(*r);
        r->s.songCursor = {0, 1};
        r->start(); r->run(30);
        r->s.songCursor = {2, 1};
        r->chord(Button::L_SHIFT, Button::START);
        EXPECT(r->host.live_queue(0).targetRow == 2);
        return true;
    }

    // ── mute and solo ──
    if (t == "Let go of R first to keep it") {
        const bool mute = tp != T::PHRASE_FX_TYPE && tp != T::PHRASE_FX_VALUE && tp != T::TABLE_FX_TYPE &&
                          tp != T::TABLE_FX_VALUE;
        for (bool rFirst : {true, false}) {
            auto r = at(tp);
            if (!mute) fill_if_empty(*r);
            const std::string before = songcore::serialize_project(r->p());
            r->down(Button::R_SHIFT); r->down(Button::B);
            EXPECT(songcore::serialize_project(r->p()) != before);
            r->up(rFirst ? Button::R_SHIFT : Button::B);
            r->up(rFirst ? Button::B : Button::R_SHIFT);
            EXPECT((songcore::serialize_project(r->p()) != before) == rFirst);
        }
        return true;
    }
    if (starts(t, "R+B mute, R+A solo")) {
        auto r = at(tp);
        const auto muted = [&](int ch) { return *songcore::mix_channel_mute(r->p(), ch); };
        int ch = 0;
        if (tp == T::MIXER_REVERB_RETURN) ch = songcore::MIX_CH_REVERB;
        if (tp == T::MIXER_DELAY_RETURN) ch = songcore::MIX_CH_DELAY;
        if (tp == T::MIXER_BUS_RETURN) ch = songcore::MIX_CH_REVERB + r->s.mixerCursorColumn;
        // Held, then R let go first: it stays. The other key let go first: it was only for the hold.
        r->down(Button::R_SHIFT); r->down(Button::B);
        EXPECT(muted(ch));
        r->up(Button::B);
        EXPECT(!muted(ch));
        r->up(Button::R_SHIFT);
        r->latch(Button::B);
        EXPECT(muted(ch));
        r->latch(Button::B);
        EXPECT(!muted(ch));
        r->latch(Button::A);
        const bool returns = ch >= songcore::MIX_CH_REVERB;
        EXPECT(!muted(ch) && muted(returns ? (ch == songcore::MIX_CH_REVERB ? songcore::MIX_CH_DELAY
                                                                           : songcore::MIX_CH_REVERB)
                                           : ch == 0 ? 1 : 0));
        return true;
    }
    if (t == "L+R unmute all") {
        auto r = at(tp);
        r->latch(Button::B);
        r->down(Button::L_SHIFT); r->tap(Button::R_SHIFT); r->up(Button::L_SHIFT);
        for (const songcore::Track& tr : r->p().tracks) EXPECT(!tr.mute);
        return true;
    }
    if (t == "R+B switch off/on" || t == "R+B switch command off" || t == "L+R switch all back on") {
        auto r = at(tp);
        fill_if_empty(*r);
        const bool table = r->s.currentScreen == ScreenType::TABLE;
        const auto off = [&] {
            int count = 0;
            for (int i = 0; i < songcore::FX_SLOTS; ++i)
                count += table ? r->p().tables[0].rows[0].fx[i].off : r->p().phrases[0].steps[0].fx[i].off;
            return count;
        };
        r->latch(Button::B);
        EXPECT(off() == 1);
        if (t == "L+R switch all back on") {
            r->down(Button::L_SHIFT); r->tap(Button::R_SHIFT); r->up(Button::L_SHIFT);
        } else {
            r->latch(Button::B);
        }
        EXPECT(off() == 0);
        return true;
    }

    // ── selection, clipboard, fill, clone ──
    if (t == "L+B select, B copy") {
        auto r = at(tp);
        select_two(*r);
        EXPECT(r->s.selection.active);
        r->b();
        EXPECT(!r->s.selection.active && r->s.clipboard->has_data());
        return true;
    }
    if (t == "L+A paste" || t == "L+A cut, or paste here") {
        auto r = at(tp);
        fill_if_empty(*r);
        const long was = read(*r).v;
        select_two(*r);
        if (t == "L+A cut, or paste here") {
            r->chord(Button::L_SHIFT, Button::A);
            EXPECT(r->s.clipboard->has_data() && !r->s.selection.active);
            r->tap(Button::DPAD_UP);
            EXPECT(read(*r).empty);
        } else {
            r->b();
        }
        for (int i = 0; i < 6; ++i) r->tap(Button::DPAD_DOWN);
        r->chord(Button::L_SHIFT, Button::A);
        EXPECT(!read(*r).empty && read(*r).v == was);
        return true;
    }
    if (t == "L+D-PAD fill rows below") {
        for (Button way : {Button::DPAD_UP, Button::DPAD_DOWN, Button::DPAD_LEFT, Button::DPAD_RIGHT}) {
            auto r = at(tp);
            fill_if_empty(*r);
            r->p().phrases[0].steps[0].instrument = 1;
            const std::string before = songcore::serialize_project(r->p());
            for (int i = 0; i < 3 && songcore::serialize_project(r->p()) == before; ++i)
                r->chord(Button::L_SHIFT, way);
            // ↑ shuffles what ↓, ← or → laid down, so it needs one of them first.
            if (way == Button::DPAD_UP) {
                for (int i = 0; i < 4 && songcore::serialize_project(r->p()) == before; ++i) {
                    r->chord(Button::L_SHIFT, Button::DPAD_LEFT);
                    r->chord(Button::L_SHIFT, way);
                }
            }
            EXPECT(songcore::serialize_project(r->p()) != before);
        }
        return true;
    }
    if (t == "L+B then A clone chain" || t == "L+B then A clone phrase") {
        auto r = at(tp);
        r->down(Button::L_SHIFT); r->tap(Button::B); r->tap(Button::A); r->up(Button::L_SHIFT);
        const int got = t == "L+B then A clone chain" ? r->p().tracks[0].chainRefs[0]
                                                      : r->p().chains[0].phraseRefs[0];
        EXPECT(got != 0 && got >= 0);
        return true;
    }

    // ── the theme editor ──
    if (t == "L+A hold row, ROLL skips it" || t == "R+A roll this row") {
        auto r = at(tp);
        if (theme_color_index(r->s.themeEditor.cursorRow) < 0) r->s.themeEditor.cursorRow = 2;
        const int color = theme_color_index(r->s.themeEditor.cursorRow);
        if (t == "R+A roll this row") {
            const std::string before = serialize_theme(r->s.theme);
            for (int i = 0; i < 4 && serialize_theme(r->s.theme) == before; ++i) r->chord(Button::R_SHIFT, Button::A);
            EXPECT(serialize_theme(r->s.theme) != before);
        } else {
            r->chord(Button::L_SHIFT, Button::A);
            EXPECT(r->s.themeEditor.locks.locked(color));
        }
        return true;
    }
    if (t == "↑/↓ row, ←/→ red, green, blue" || t == "←/→ pick red, green, blue") {
        auto r = at(tp);
        ThemeEditorState& es = r->s.themeEditor;
        if (theme_color_index(es.cursorRow) < 0) es.cursorRow = 2;
        es.cursorChannel = 0;
        r->tap(Button::DPAD_RIGHT); EXPECT(es.cursorChannel == 1);
        r->tap(Button::DPAD_RIGHT); EXPECT(es.cursorChannel == 2);
        r->tap(Button::DPAD_LEFT);  EXPECT(es.cursorChannel == 1);
        if (t[0] != '\xe2' || starts(t, "↑")) {
            const int row = es.cursorRow;
            r->tap(Button::DPAD_DOWN); EXPECT(es.cursorRow == row + 1);
            r->tap(Button::DPAD_UP);   EXPECT(es.cursorRow == row);
        }
        return true;
    }

    // ── the D-pad alone ──
    if (t == "←/→ pick band, ↑/↓ setting") {
        auto r = at(tp);
        r->s.eq.cursorRow = 1;
        r->tap(Button::DPAD_RIGHT); EXPECT(r->s.eq.cursorRow / 4 == 1);
        r->tap(Button::DPAD_LEFT);  EXPECT(r->s.eq.cursorRow == 1);
        r->tap(Button::DPAD_DOWN);  EXPECT(r->s.eq.cursorRow != 1 && r->s.eq.cursorRow / 4 == 0);
        r->tap(Button::DPAD_UP);    EXPECT(r->s.eq.cursorRow == 1);
        return true;
    }
    if (t == "↑/↓ move through rows, pairs") {
        auto r = at(tp);
        r->s.modCursorRow = 0;
        for (int i = 0; i < 12; ++i) r->tap(Button::DPAD_DOWN);
        EXPECT(r->s.modCursorPair == 1);
        return true;
    }
    if (t == "←/→ switch between the two") {
        auto r = at(tp);
        r->tap(Button::DPAD_RIGHT); EXPECT(r->s.modCursorSide == 1);
        r->tap(Button::DPAD_LEFT);  EXPECT(r->s.modCursorSide == 0);
        return true;
    }
    if (t == "↑/↓ pick instrument") {
        auto r = at(tp);
        r->tap(Button::DPAD_DOWN); EXPECT(r->s.currentInstrument == 1);
        r->tap(Button::DPAD_UP);   EXPECT(r->s.currentInstrument == 0);
        return true;
    }

    // ── B ──
    if (t == "B+D-PAD switch chain" || t == "B+D-PAD switch phrase") {
        for (Button way : {Button::DPAD_UP, Button::DPAD_DOWN, Button::DPAD_LEFT, Button::DPAD_RIGHT}) {
            auto r = at(tp);
            const bool chain = t == "B+D-PAD switch chain";
            (chain ? r->s.currentChain : r->s.currentPhrase) = 40;
            r->chord(Button::B, way);
            EXPECT((chain ? r->s.currentChain : r->s.currentPhrase) != 40);
        }
        return true;
    }
    if (t == "B+←/→ SONG or LIVE mode") {
        auto r = at(tp);
        r->chord(Button::B, Button::DPAD_RIGHT); EXPECT(r->host.live_mode());
        r->chord(Button::B, Button::DPAD_LEFT);  EXPECT(!r->host.live_mode());
        return true;
    }
    if (starts(t, "B+←/→ switch")) {
        auto r = at(tp);
        int* item = t == "B+←/→ switch groove"  ? &r->s.currentGroove
                    : t == "B+←/→ switch scale" ? &r->s.currentScale
                    : t == "B+←/→ switch table" ? &r->s.currentTable
                    : t == "B+←/→ switch EQ slot" ? &r->s.eq.slotIndex
                                                  : &r->s.currentInstrument;
        *item = 5;
        r->chord(Button::B, Button::DPAD_RIGHT); EXPECT(*item == 6);
        r->chord(Button::B, Button::DPAD_LEFT);  EXPECT(*item == 5);
        return true;
    }
    if (starts(t, "B+↑/↓ jump 16")) {
        auto r = at(tp);
        int* item = t == "B+↑/↓ jump 16 rows"     ? &r->s.songCursor.row
                    : t == "B+↑/↓ jump 16 tables" ? &r->s.currentTable
                                                  : &r->s.currentInstrument;
        *item = 40;
        r->chord(Button::B, Button::DPAD_UP);
        EXPECT(std::abs(*item - 40) == 16);
        r->chord(Button::B, Button::DPAD_DOWN);
        EXPECT(*item == 40);
        return true;
    }
    if (t == "B+↑/↓ set from any cell") {
        for (CursorPosition from : {CursorPosition{3, 1}, CursorPosition{0, GROOVE_COL_PANEL}}) {
            auto r = at(tp);
            r->s.grooveCursor = from;
            const int q = r->s.grooveQuantize;
            r->chord(Button::B, Button::DPAD_UP);
            EXPECT(r->s.grooveQuantize != q);
            r->chord(Button::B, Button::DPAD_DOWN);
            EXPECT(r->s.grooveQuantize == q);
        }
        return true;
    }
    if (t == "B back") {
        auto r = at(tp);
        const ScreenType from = r->s.currentScreen;
        r->s.settingsReturnScreen = r->s.midiReturnScreen = r->s.midiMapReturnScreen = ScreenType::PROJECT;
        r->b();
        EXPECT(from != ScreenType::PROJECT && r->s.currentScreen == ScreenType::PROJECT);
        return true;
    }
    if (t == "B back, asks if unsaved" || t == "B leave, asks if unsaved") {
        {
            auto r = at(tp);
            if (!screen_is(*r, ScreenType::SAMPLE_EDITOR)) r->a();
            EXPECT(screen_is(*r, ScreenType::SAMPLE_EDITOR));
            r->b();
            EXPECT(!screen_is(*r, ScreenType::SAMPLE_EDITOR));
        }
        auto r = at(tp);
        if (!screen_is(*r, ScreenType::SAMPLE_EDITOR)) r->a();
        r->s.sampleEditor.isModified = true;
        r->b();
        EXPECT(screen_is(*r, ScreenType::SAMPLE_EDITOR) && r->s.sampleEditor.showConfirmClose);
        return true;
    }
    if (t == "B close" || t == "B close list") {
        auto r = at(tp);
        if (tp == T::MIXER_BUS_ADD || tp == T::PROJECT_EXPORT_MIX || tp == T::PROJECT_EXPORT_STEMS) r->a();
        const auto open = [&] {
            return r->s.confirm.is_open() || r->s.renderDialog.isOpen || r->s.eq.isOpen || theme_editor_up(r->s);
        };
        EXPECT(open());
        r->b();
        EXPECT(!open());
        return true;
    }
    if (t == "B back, load nothing") {
        auto r = at(tp);
        r->a(); EXPECT(screen_is(*r, ScreenType::FILE_BROWSER));
        const std::string before = songcore::serialize_project(r->p());
        r->b(); EXPECT(!screen_is(*r, ScreenType::FILE_BROWSER) && songcore::serialize_project(r->p()) == before);
        return true;
    }
    if (t == "B there: come back") {
        auto r = at(tp);
        const ScreenType from = r->s.currentScreen;
        r->a(); EXPECT(r->s.currentScreen != from || theme_editor_up(r->s) || r->s.tabletop.open);
        r->b(); EXPECT(r->s.currentScreen == from && !theme_editor_up(r->s) && !r->s.tabletop.open);
        return true;
    }
    if (t == "Nothing: it only shows a value") {
        for (Button way : {Button::DPAD_UP, Button::DPAD_DOWN, Button::DPAD_LEFT, Button::DPAD_RIGHT, Button::B}) {
            auto r = at(tp);
            const std::string before = songcore::serialize_project(r->p());
            r->chord(Button::A, way); r->a();
            EXPECT(songcore::serialize_project(r->p()) == before);
        }
        return true;
    }

    // ── R + D-pad ──
    const auto go = [&](Button way, ScreenType want) { check_screen(line, Button::R_SHIFT, way, want); };
    if (t == "R+→ open chain")  { go(Button::DPAD_RIGHT, ScreenType::CHAIN); return true; }
    if (t == "R+→ open phrase") { go(Button::DPAD_RIGHT, ScreenType::PHRASE); return true; }
    if (t == "R+→ open instrument" || t == "R+→ open in INSTRUMENT") { go(Button::DPAD_RIGHT, ScreenType::INSTRUMENT); return true; }
    if (t == "R+← back to song")  { go(Button::DPAD_LEFT, ScreenType::SONG); return true; }
    if (t == "R+← back to chain") { go(Button::DPAD_LEFT, ScreenType::CHAIN); return true; }
    if (t == "R+← back to phrase" || t == "R+← go to phrase") { go(Button::DPAD_LEFT, ScreenType::PHRASE); return true; }
    if (t == "R+↑ open MODS")   { go(Button::DPAD_UP, ScreenType::MODS); return true; }
    if (t == "R+↑ go to MIXER") { go(Button::DPAD_UP, ScreenType::MIXER); return true; }
    if (t == "R+↓ go to EFFECTS") { go(Button::DPAD_DOWN, ScreenType::EFFECTS); return true; }
    if (t == "R+↓ go to GROOVE")  { go(Button::DPAD_DOWN, ScreenType::GROOVE); return true; }
    if (t == "R+↓ back to phrase")     { go(Button::DPAD_DOWN, ScreenType::PHRASE); return true; }
    if (t == "R+↓ back to instrument") { go(Button::DPAD_DOWN, ScreenType::INSTRUMENT); return true; }
    if (t == "R+↓ back where you were") {
        for (ScreenType from : {ScreenType::SONG, ScreenType::CHAIN, ScreenType::PHRASE, ScreenType::INSTRUMENT,
                                ScreenType::TABLE}) {
            auto r = at(tp);
            r->s.currentScreen = from;
            r->s.previousColumn = from == ScreenType::SONG ? 0 : from == ScreenType::CHAIN ? 1
                                  : from == ScreenType::PHRASE ? 2 : from == ScreenType::INSTRUMENT ? 3 : 4;
            r->chord(Button::R_SHIFT, Button::DPAD_UP);
            if (!screen_is(*r, ScreenType::PROJECT)) continue;   // PROJECT is not above this one
            r->chord(Button::R_SHIFT, Button::DPAD_DOWN);
            EXPECT(screen_is(*r, from));
        }
        return true;
    }
    if (t == "R+↑/↓ zoom in, out") {
        for (SampleRow row : {SampleRow::VIEW, SampleRow::OPS1, SampleRow::NAME}) {
            auto r = at(tp);
            se_cursor(*r, row, 0);
            r->chord(Button::R_SHIFT, Button::DPAD_UP);   EXPECT(r->s.sampleEditor.zoomLevel == 1);
            r->chord(Button::R_SHIFT, Button::DPAD_DOWN); EXPECT(r->s.sampleEditor.zoomLevel == 0);
        }
        return true;
    }
    if (t == "R+↑/↓ pick song part") {
        auto r = at(tp);
        r->p().tracks[0].chainRefs = {0, -1, 0};
        r->a();
        r->chord(Button::R_SHIFT, Button::DPAD_DOWN); EXPECT(r->s.renderDialog.startRow == 2);
        r->chord(Button::R_SHIFT, Button::DPAD_UP);   EXPECT(r->s.renderDialog.startRow == 0);
        return true;
    }

    // ── the keyboard ──
    if (t == "START save, SELECT cancel") { check_keyboard(line, true); return true; }
    if (t == "START apply, SELECT cancel") { check_keyboard(line, false); return true; }
    if (t == "A open keyboard") { check_opens(line, [](Rig& r) { return r.s.qwerty.isOpen; }, false); return true; }
    if (t == "A type a name")   { check_opens(line, [](Rig& r) { return r.s.qwerty.isOpen; }, false); return true; }

    return check_a_line(line);
}

// ─── The top panel's own lines (GUIDE_* in help_text.h) ──────────────────────────────────────────

void check_guide() {
    const Line line{HelpTopic::NONE, "guide"};
    const auto song = [] {
        auto r = std::make_unique<Rig>();
        r->s.currentScreen = ScreenType::SONG;
        r->p().tracks[0].chainRefs = {0, 0, 0, 0};
        r->s.songCursor = {0, 1};
        return r;
    };
    {   // "D-PAD grow, L+B widen", "B copy, L+A cut, L+R cancel"
        auto r = song();
        r->chord(Button::L_SHIFT, Button::B);
        r->tap(Button::DPAD_DOWN);
        EXPECT(r->s.selection.bounds().height() == 2);
        const int before = r->s.selection.bounds().width() * r->s.selection.bounds().height();
        r->chord(Button::L_SHIFT, Button::B);
        EXPECT(r->s.selection.bounds().width() * r->s.selection.bounds().height() > before);
        r->down(Button::L_SHIFT); r->tap(Button::R_SHIFT); r->up(Button::L_SHIFT);
        EXPECT(!r->s.selection.active);
    }
    {   // "START queue chain, L+START row", "R+START stop track", "L+START queue whole row",
        // "R+B mute, R+A solo, R+START stop"
        auto r = song();
        r->p().tracks[1].chainRefs = {0, 0};
        r->chord(Button::B, Button::DPAD_RIGHT);
        r->start(); r->run(30);
        EXPECT(r->host.is_playing() && r->host.playheads(1).songRow < 0);
        r->s.songCursor = {1, 1};
        r->start();
        EXPECT(r->host.live_queue(0).targetRow == 1);
        r->chord(Button::L_SHIFT, Button::START);
        EXPECT(r->host.live_queue(1).targetRow == 1);
        r->chord(Button::R_SHIFT, Button::START);
        EXPECT(r->host.live_queue(0).stop);
    }
    {   // "R+D-PAD: no screens from here", "B back"
        for (ScreenType screen : {ScreenType::SETTINGS, ScreenType::MIDI, ScreenType::MIDI_MAP}) {
            auto r = song();
            r->s.currentScreen = screen;
            for (Button way : {Button::DPAD_UP, Button::DPAD_DOWN, Button::DPAD_LEFT, Button::DPAD_RIGHT}) {
                r->chord(Button::R_SHIFT, way);
                EXPECT(r->s.currentScreen == screen);
            }
        }
    }
}

// Whatever TOP PANEL says, a held button puts its names in the top panel, on every screen.
void check_held_names() {
    const Line line{HelpTopic::NONE, "held names"};
    Canvas canvas;
    const auto text = [&canvas](Rig& r) {
        const GuideLines g = guide_lines(canvas, r.s);
        return g.line[0].text + "\n" + g.line[1].text + "\n" + g.line[2].text;
    };
    const auto has = [](const std::string& s, const char* part) { return s.find(part) != std::string::npos; };
    const Button buttons[] = {Button::A, Button::B, Button::L_SHIFT, Button::R_SHIFT, Button::SELECT,
                              Button::START};
    const HelpTopic screens[] = {
        HelpTopic::SCREEN_SONG, HelpTopic::SCREEN_CHAIN, HelpTopic::SCREEN_PHRASE, HelpTopic::SCREEN_INSTRUMENT,
        HelpTopic::SCREEN_TABLE, HelpTopic::SCREEN_PROJECT, HelpTopic::SCREEN_GROOVE, HelpTopic::SCREEN_SCALE,
        HelpTopic::SCREEN_MODS, HelpTopic::SCREEN_INST_POOL, HelpTopic::SCREEN_MIXER, HelpTopic::SCREEN_EFFECTS,
        HelpTopic::SCREEN_SETTINGS, HelpTopic::SCREEN_MIDI, HelpTopic::SCREEN_MIDI_MAP, HelpTopic::SCREEN_EQ,
        HelpTopic::SCREEN_THEME, HelpTopic::SCREEN_SAMPLE_EDITOR, HelpTopic::SCREEN_FILE_BROWSER};
    for (const HelpTopic t : screens) {
        const bool browser = t == HelpTopic::SCREEN_FILE_BROWSER;
        for (const Button b : buttons) {
            auto r = at(t);
            r->s.statusMessage.clear();
            EXPECT(r->s.theme.visualizerType != VisualizerType::GUIDE && !guide_up(r->s));
            const ScreenType before = r->s.currentScreen;
            r->down(b);
            // B leaves some screens on the press; what is held is then named on the screen it led to.
            const bool same = r->s.currentScreen == before;
            // The file browser's own top line names the SELECT keys, and A and B answer its questions.
            const bool named = !(browser && same && b != Button::L_SHIFT && b != Button::R_SHIFT);
            if (guide_up(r->s) != named)
                std::printf("held: screen topic %d, button %d\n", static_cast<int>(t), static_cast<int>(b));
            EXPECT(guide_up(r->s) == named);
            if (named) {
                const std::string s = text(*r);
                EXPECT(s.size() > 2);
                if (b == Button::L_SHIFT) EXPECT(has(s, "L+") || has(s, "L:"));
                if (b == Button::R_SHIFT && t != HelpTopic::SCREEN_EQ && t != HelpTopic::SCREEN_THEME)
                    EXPECT(has(s, "R+") || has(s, "\xE2\x86"));   // or an arrow: where R+D-PAD goes
                if (b == Button::SELECT) EXPECT(has(s, "SELECT"));
                if (b == Button::START) EXPECT(has(s, "START"));
            }
            r->up(b);
            EXPECT(!guide_held(r->s));
        }
        // What the SELECT line says is true: a tap opens the help, from any editor.
        if (!browser) {
            auto r = at(t);
            r->tap(Button::SELECT);
            EXPECT(r->s.helpFull);
        }
    }
    const struct { HelpTopic screen; Button button; const char* says; } named[] = {
        {HelpTopic::SCREEN_SONG, Button::A, "A+B clear"},
        {HelpTopic::SCREEN_SONG, Button::B, "B+\xE2\x86\x91/\xE2\x86\x93 jump 16 rows"},
        {HelpTopic::SCREEN_SONG, Button::START, "START play, again stop"},
        {HelpTopic::SCREEN_MIXER, Button::L_SHIFT, "L+R unmute all"},
        {HelpTopic::SCREEN_FILE_BROWSER, Button::L_SHIFT, "L+B mark files, B copy"},
        {HelpTopic::SCREEN_FILE_BROWSER, Button::R_SHIFT, "R+\xE2\x86\x90 folder up"},
        {HelpTopic::SCREEN_SAMPLE_EDITOR, Button::R_SHIFT, "zoom in, out"},
    };
    for (const auto& n : named) {
        auto r = at(n.screen);
        r->down(n.button);
        EXPECT(has(text(*r), n.says));
    }
    {   // On the ZOOM cell, held R names the zoom once.
        auto r = at(HelpTopic::SE_ZOOM);
        r->down(Button::R_SHIFT);
        const GuideLines g = guide_lines(canvas, r->s);
        EXPECT(g.line[1].text == "R+\xE2\x86\x91/\xE2\x86\x93 zoom in, out" && !has(g.line[2].text, "zoom"));
    }
    {   // START on the name cell plays: it must not say what START does in the keyboard.
        auto r = at(HelpTopic::INST_NAME);
        r->down(Button::START);
        EXPECT(!has(text(*r), "apply"));
    }
    {   // A popup prints its own buttons; the screen's do not work under it.
        auto r = at(HelpTopic::SCREEN_SONG);
        r->s.confirm.open(ConfirmDialogState::Kind::TOP_PANEL, ConfirmDialogState::TOP_PANEL_YES);
        for (const Button b : {Button::L_SHIFT, Button::R_SHIFT}) {
            r->down(b);
            EXPECT(!guide_up(r->s));
            r->up(b);
        }
    }
    {   // The browser's question stays in sight.
        auto r = at(HelpTopic::SCREEN_FILE_BROWSER);
        r->s.fileBrowser.mode = BrowserMode::DELETE;
        r->down(Button::L_SHIFT);
        EXPECT(!guide_up(r->s));
    }
}

// BOOM's panel is off the screen map, but R+D-PAD leaves it as from INSTRUMENT: held R says so.
void check_boom_moves() {
    const Line line{HelpTopic::NONE, "boom moves"};
    Canvas canvas;
    const struct { Button way; ScreenType to; const char* says; } moves[] = {
        {Button::DPAD_LEFT, ScreenType::PHRASE, "\xE2\x86\x90PHRASE"}, {Button::DPAD_RIGHT, ScreenType::TABLE, "\xE2\x86\x92TABLE"},
        {Button::DPAD_UP, ScreenType::MODS, "\xE2\x86\x91MODS"}, {Button::DPAD_DOWN, ScreenType::MIXER, "\xE2\x86\x93MIXER"}};
    for (const auto& m : moves) {
        auto r = at(HelpTopic::SCREEN_BOOM);
        EXPECT(r->s.currentScreen == ScreenType::BOOM);
        r->down(Button::R_SHIFT);
        const GuideLines g = guide_lines(canvas, r->s);
        EXPECT(g.line[1].text.find(m.says) != std::string::npos);
        r->tap(m.way);
        r->up(Button::R_SHIFT);
        EXPECT(r->s.currentScreen == m.to);
    }
}

// The popups name a held button in the top panel too, whatever TOP PANEL says, and what they name works.
void check_popup_names() {
    const Line line{HelpTopic::NONE, "popup names"};
    Canvas canvas;
    const auto text = [&canvas](Rig& r) {
        const GuideLines g = guide_lines(canvas, r.s);
        return g.line[0].text + "\n" + g.line[1].text + "\n" + g.line[2].text;
    };
    const auto has = [](const std::string& s, const char* part) { return s.find(part) != std::string::npos; };
    const Button buttons[] = {Button::A, Button::B, Button::L_SHIFT, Button::R_SHIFT, Button::SELECT,
                              Button::START};
    const auto names_every_button = [&](const std::function<std::unique_ptr<Rig>()>& open, Overlay popup) {
        for (const Button b : buttons) {
            auto r = open();
            r->s.statusMessage.clear();
            EXPECT(top_overlay(r->s) != nullptr && top_overlay(r->s)->id == popup);
            r->down(b);
            // B closes some popups on the press.
            if (top_overlay(r->s) == nullptr || top_overlay(r->s)->id != popup) continue;
            EXPECT(guide_held(r->s) && guide_up(r->s));
            EXPECT(text(*r).size() > 2);
            EXPECT(!has(text(*r), "R+D-PAD: no screens") && !has(text(*r), "PHRASE and TABLE"));
        }
    };
    const auto arp = [] {
        auto r = std::make_unique<Rig>();
        r->s.currentScreen = ScreenType::PHRASE;
        r->chord(Button::R_SHIFT, Button::A);
        return r;
    };
    names_every_button(arp, Overlay::ARP);
    {
        auto r = arp();
        r->down(Button::R_SHIFT);
        EXPECT(has(text(*r), "R+\xE2\x86\x92 carry on in next phrase") && has(text(*r), "R+\xE2\x86\x90 go back a phrase"));
        r->tap(Button::DPAD_RIGHT);
        EXPECT(r->s.currentPhrase == 1);
        r->tap(Button::DPAD_LEFT);
        EXPECT(r->s.currentPhrase == 0);
        r->up(Button::R_SHIFT);
        r->down(Button::START);
        EXPECT(has(text(*r), "START hear it"));
    }
    const auto render = [] {
        auto r = std::make_unique<Rig>();
        r->p().tracks[0].chainRefs = {0, -1, 0};   // two parts
        r->s.currentScreen = ScreenType::PROJECT;
        r->s.projectCursor = {static_cast<int>(ProjectRow::EXPORT), 1};
        r->a();
        return r;
    };
    names_every_button(render, Overlay::RENDER_DIALOG);
    {
        auto r = render();
        r->down(Button::R_SHIFT);
        EXPECT(has(text(*r), "R+\xE2\x86\x91/\xE2\x86\x93 other part of song"));
        r->tap(Button::DPAD_DOWN);
        EXPECT(r->s.renderDialog.startRow == 2);
        r->tap(Button::DPAD_UP);
        EXPECT(r->s.renderDialog.startRow == 0);
        r->up(Button::R_SHIFT);
        r->down(Button::A);
        EXPECT(has(text(*r), "A+D-PAD change") && has(text(*r), "A on RENDER: write the file"));
        r->tap(Button::DPAD_RIGHT);
        EXPECT(r->s.renderDialog.startRow == 1);
        r->up(Button::A);
        r->down(Button::L_SHIFT);
        EXPECT(has(text(*r), "D-PAD pick row") && has(text(*r), "B close"));
        r->up(Button::L_SHIFT);
        r->tap(Button::DPAD_DOWN);
        EXPECT(r->s.renderDialog.cursorRow == 1);
        r->b();
        EXPECT(!r->s.renderDialog.isOpen);
    }
    // The two pickers are up only while A is held; letting go sets the pick.
    {
        auto r = std::make_unique<Rig>();
        r->s.currentScreen = ScreenType::PHRASE;
        r->s.phraseCursor = {0, 4};
        r->down(Button::A);
        r->tap(Button::DPAD_UP);
        EXPECT(r->s.fxHelper.isOpen && guide_held(r->s));
        EXPECT(has(text(*r), "A+D-PAD pick") && has(text(*r), "let go of A: set it"));
        r->tap(Button::DPAD_RIGHT);
        const int picked = r->s.fxHelper.selected_effect_code();
        r->up(Button::A);
        EXPECT(!r->s.fxHelper.isOpen && r->p().phrases[0].steps[0].fx[0].type == picked && picked != 0);
    }
    {
        auto r = std::make_unique<Rig>();
        r->s.currentScreen = ScreenType::MIDI_MAP;
        r->p().midiMappings.push_back({});
        r->s.midiMapCursor = {0, static_cast<int>(MapCol::GROUP)};
        r->down(Button::A);
        r->tap(Button::DPAD_UP);
        EXPECT(r->s.mapPicker.isOpen && guide_held(r->s));
        EXPECT(has(text(*r), "A+D-PAD pick") && has(text(*r), "let go of A: set it"));
        r->tap(Button::DPAD_DOWN);
        const songcore::MapDest* picked = r->s.mapPicker.selected();
        r->up(Button::A);
        EXPECT(!r->s.mapPicker.isOpen && picked && r->p().midiMappings[0].dest == static_cast<int>(picked->id));
    }
    const auto stretch = [] {
        auto r = std::make_unique<Rig>();
        r->synth_instrument(0, songcore::InstrumentType::SAMPLER);
        r->host.load_sample(0, write_sample("kick.wav"));
        open_sample_editor(*r);
        se_cursor(*r, SampleRow::FX, 1);
        r->s.sampleEditor.fxType = SampleEditorModule::FX_SYNC;
        r->s.sampleEditor.syncType = SampleEditorModule::SYNC_TSTRETCH;
        r->a();
        return r;
    };
    names_every_button(stretch, Overlay::STRETCH);
    {
        auto r = stretch();
        r->down(Button::R_SHIFT);
        EXPECT(has(text(*r), "START play, again stop") && has(text(*r), "B close"));
        r->up(Button::R_SHIFT);
        r->down(Button::A);
        EXPECT(has(text(*r), "A+D-PAD pick length"));
        r->up(Button::A);
        r->b();
        EXPECT(!r->s.sampleEditor.stretchOpen);
    }
}

// START in the file browser hears a sample. On any other file it says so.
void check_browser_silent() {
    const Line line{HelpTopic::NONE, "browser START"};
    const struct { HelpTopic opener; songcore::InstrumentType type; const char* file; } files[] = {
        {HelpTopic::INST_SOURCE_LOAD, songcore::InstrumentType::SOUNDFONT, "quiet.sf2"},
        {HelpTopic::INST_SOURCE_LOAD, songcore::InstrumentType::FM, "quiet.syx"},
        {HelpTopic::INST_PRESET_LOAD, songcore::InstrumentType::ACID, "quiet.pti"},
        {HelpTopic::PROJECT_LOAD, songcore::InstrumentType::ACID, "quiet.ptp"},
        {HelpTopic::SCALE_LOAD, songcore::InstrumentType::ACID, "quiet.pts"},
        {HelpTopic::THEME_LOAD, songcore::InstrumentType::ACID, "quiet.ptt"}};
    for (const auto& f : files) {
        const auto open = [&] {
            auto r = at(f.opener);
            if (f.opener == HelpTopic::INST_SOURCE_LOAD) r->synth_instrument(0, f.type);
            r->a();
            EXPECT(screen_is(*r, ScreenType::FILE_BROWSER));
            return r;
        };
        const std::string file = open()->s.fileBrowser.currentDirectory + "/" + f.file;
        fsys::create_directories(fsys::path(file).parent_path());
        StdFileSystem(g_dir).write_file(file, "x");
        auto r = open();
        EXPECT(browse_to(*r, "/" + std::string(f.file)));
        r->quiet();
        r->start();
        EXPECT(r->run(100) < 0.001f);
        EXPECT(r->s.fileBrowser.statusMessage == "START PLAYS SAMPLES ONLY");
        if (r->s.fileBrowser.statusMessage.empty()) std::printf("  no message on %s\n", f.file);
        fsys::remove(file);
    }
}

// ARP's START plays its own notes over a playing song, and the next START stops.
void check_arp_start() {
    const Line line{HelpTopic::NONE, "arp START"};
    auto r = std::make_unique<Rig>();
    r->s.currentScreen = ScreenType::SONG;
    r->start(); r->run(30);
    EXPECT(r->host.playing_song());
    r->s.currentScreen = ScreenType::PHRASE;
    r->chord(Button::R_SHIFT, Button::A);
    r->start(); r->run(30);
    EXPECT(r->host.is_playing() && !r->host.playing_song() && r->s.arp.previewing);
    r->start(); r->run(30);
    EXPECT(!r->host.is_playing() && !r->s.arp.previewing);
}

// "INST PLAYS NO CHORDS" is said for every instrument whose CHD note renders as the note alone.
void check_arp_no_chords() {
    const Line line{HelpTopic::NONE, "arp no chords"};
    using T = songcore::InstrumentType;
    for (const T type : {T::ACID, T::MONO, T::BOOM, T::POLY, T::HOOVER, T::MACRO, T::FM, T::SAMPLER}) {
        std::string wav[2];
        for (int chord = 0; chord < 2; ++chord) {
            auto r = std::make_unique<Rig>();
            r->synth_instrument(0, type);
            if (type == T::SAMPLER) r->host.load_sample(0, write_sample("kick.wav"));
            if (chord) r->p().phrases[0].steps[0].fx[0] = {songcore::FX_CHD, 0x00, false};
            r->host.push_params();
            const std::string file = g_dir + "/chord.wav";
            EXPECT(r->host.render_song_to_wav(file, songcore::RenderOptions{}).ok);
            std::ifstream in(file, std::ios::binary);
            wav[chord].assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        }
        const bool none = wav[0] == wav[1];
        EXPECT(arp_plays_no_chords(type) == none);
        if (arp_plays_no_chords(type) != none)
            std::printf("  type %s: CHD %s\n", songcore::instrument_type_name(type), none ? "not heard" : "heard");
    }
}

// ─── A+START on every instrument type and every cell ─────────────────────────────────────────────

void check_audition() {
    const Line line{HelpTopic::NONE, "audition"};
    for (auto type : songcore::INSTRUMENT_TYPE_CYCLE) {
        if (type == songcore::InstrumentType::EXTERNAL) continue;   // plays MIDI gear, no sound of its own
        const auto make = [&] {
            auto r = std::make_unique<Rig>();
            r->synth_instrument(0, type);
            if (type == songcore::InstrumentType::SAMPLER) r->host.load_sample(0, write_sample("kick.wav"));
            if (type == songcore::InstrumentType::SOUNDFONT) r->host.load_soundfont(0, write_soundfont("two.sf2"));
            return r;
        };
        for (int row = 0; row < instrument_row_count(type); ++row)
            for (int col = 0; col < 6; ++col) {
                if (instrument_cell_at(type, row, col) == InstrumentCell::NONE) continue;
                auto r = make();
                r->s.currentScreen = ScreenType::INSTRUMENT;
                r->s.instrumentCursor = {row, col};
                const bool heard = sounds_on_a_start(*r);
                EXPECT(heard);
                if (!heard) std::printf("  type %s row %d col %d\n", songcore::instrument_type_name(type), row, col);
            }
        for (ScreenType screen : {ScreenType::INST_POOL, ScreenType::MODS}) {
            auto r = make();
            r->s.currentScreen = screen;
            EXPECT(sounds_on_a_start(*r));
        }
    }
    // A+START is heard whatever the mixer says of the track at the SONG cursor: muted, its fader at 00,
    // or another track soloed.
    for (int mixer = 0; mixer < 3; ++mixer)
        for (const ScreenType screen : {ScreenType::INSTRUMENT, ScreenType::TABLE, ScreenType::RACK,
                                        ScreenType::BOOM}) {
            auto r = std::make_unique<Rig>();
            if (screen == ScreenType::BOOM) r->synth_instrument(0, songcore::InstrumentType::BOOM);
            r->p().tracks[1].chainRefs = {0};
            if (mixer == 0) r->p().tracks[0].mute = true;
            if (mixer == 1) r->p().tracks[0].volume = 0;
            if (mixer == 2) {   // track 2 soloed, as R+A does it
                r->s.currentScreen = ScreenType::SONG;
                r->s.songCursor = {0, 2};
                r->latch(Button::A);
                EXPECT(r->p().tracks[0].mute && !r->p().tracks[1].mute);
            }
            r->s.songCursor = {0, 1};
            r->host.push_params();
            r->s.currentScreen = screen;
            if (screen == ScreenType::BOOM) r->s.drumCursor.row = 1;
            const bool heard = sounds_on_a_start(*r);
            EXPECT(heard);
            if (!heard) std::printf("  mixer case %d screen %d\n", mixer, static_cast<int>(screen));
        }
    // TABLE's "A+START play table" sounds where instrument N, which owns table N, is empty.
    {
        auto r = std::make_unique<Rig>();
        r->s.currentScreen = ScreenType::TABLE;
        r->s.currentTable  = 5;
        EXPECT(songcore::instrument_is_free(r->p().instruments[5]));
        EXPECT(sounds_on_a_start(*r));   // through instrument 00, the one in hand
        r->s.currentInstrument = 6;      // empty too: nothing to play, and it says so
        r->s.statusMessage.clear();
        EXPECT(!sounds_on_a_start(*r));
        EXPECT(r->s.statusMessage == "INSTRUMENT 05 IS EMPTY");
    }
    // The fault the owner saw: a synth note holds a voice until the next note or OFF, so a song with all
    // eight tracks busy left the audition without one.
    for (auto type : {songcore::InstrumentType::ACID, songcore::InstrumentType::POLY, songcore::InstrumentType::MONO,
                      songcore::InstrumentType::HOOVER, songcore::InstrumentType::FM, songcore::InstrumentType::MACRO}) {
        auto r = std::make_unique<Rig>();
        r->synth_instrument(1, type);
        for (int t = 0; t < 8; ++t) r->p().tracks[static_cast<size_t>(t)].chainRefs = {0};
        r->p().phrases[0].steps[0].instrument = 1;
        r->s.currentScreen = ScreenType::SONG;
        r->start(); r->run(100);
        // The busy tracks muted, the audition's channel left open: what is heard is the audition.
        for (int t = 1; t < 8; ++t) r->p().tracks[static_cast<size_t>(t)].mute = true;
        r->s.currentScreen = ScreenType::INSTRUMENT;
        r->host.push_params();
        const int before = g_engine->getActiveVoiceCount();
        r->down(Button::A); r->down(Button::START);
        r->run(20);
        EXPECT(g_engine->getActiveVoiceCount() == before + 1);
        r->up(Button::START); r->up(Button::A);
    }
}

}  // namespace

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IOLBF, 0);
    // Every entry's lines, the top panel's own included.
    std::vector<Line> lines;
    for (size_t i = 0; i < static_cast<size_t>(HelpTopic::COUNT); ++i) {
        const HelpEntry& e = HELP_ENTRIES[i];
        std::set<std::string> seen;
        const auto add = [&](const char* k) {
            if (k && *k && seen.insert(k).second) lines.push_back({static_cast<HelpTopic>(i), k});
        };
        for (const char* k : e.keys) add(k);
        for (const char* k : e.guide) add(k);
        for (const char* k : e.guideEmpty) add(k);
    }
    if (argc > 1 && std::strcmp(argv[1], "--list") == 0) {
        std::map<std::string, int> uses;
        for (const Line& l : lines) ++uses[l.text];
        for (const auto& u : uses) std::printf("%3d  %s\n", u.second, u.first.c_str());
        return 0;
    }

    g_dir = (fsys::temp_directory_path() / "pt_keys_test").string();
    fsys::remove_all(g_dir);
    fsys::create_directories(g_dir + "/Samples");
    auto engine = std::make_unique<AudioEngine>();
    g_engine = engine.get();

    load_drums();
    find_places();
    const int only = argc > 1 ? std::atoi(argv[1]) : -1;   // `keys_test 24`: that topic alone
    int unplaced = 0;
    for (const Line& line : lines) {
        if (only >= 0 && static_cast<int>(line.topic) != only) continue;
        if (g_places.count(static_cast<int>(line.topic)) == 0) {
            std::printf("NO PLACE topic %d \"%s\"\n", static_cast<int>(line.topic), line.text.c_str());
            ++unplaced;
            continue;
        }
        if (!check_line(line)) {
            std::printf("NO CHECK topic %d \"%s\"\n", static_cast<int>(line.topic), line.text.c_str());
            ++g_failures;
        }
    }
    check_guide();
    check_held_names();
    check_boom_moves();
    check_popup_names();
    check_browser_silent();
    check_arp_start();
    check_arp_no_chords();
    check_tabletop_held();
    check_audition();

    fsys::remove_all(g_dir);
    std::printf("%zu help lines, %d checks, %d failed, %d without a place\n", lines.size(), g_checks,
                g_failures, unplaced);
    return g_failures || unplaced ? 1 : 0;
}
