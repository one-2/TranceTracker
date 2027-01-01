#ifndef POCKETTRACKER_SONGCORE_MODEL_H
#define POCKETTRACKER_SONGCORE_MODEL_H

// The song data model behind the .ptp / .pti JSON (project_io.h).
// ⚠️ Field defaults, order and pool sizes are part of the file format: a key equal to its member
// initializer is omitted on save and a missing one loads as it. No floating point, so a .ptp
// round-trips exactly.

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <map>
#include <string>
#include <vector>
#include <optional>

// For the CC-slot ids `resolve_cc_param` translates; event.h is a leaf, so no cycle.
#include "insert_fx.h"
#include "event.h"
#include "voice_codes.h"
#include "program.h"   // PROGRAM_SLOTS — the engine's program table is one row per instrument
#include "send_cells.h"
#include "bus_fx.h"
#include "bus_graph.h"
#include "../synths/drums/drum-kit.h"
#include "../synths/va/va-voice.h"

namespace songcore {

// ─── pool sizes ─────────────────────────────────────────────────────────────────────────────────

// Canonical pool sizes, above the structs so members and accessors can both use them.
constexpr int POOL_PHRASES     = 256;
constexpr int POOL_CHAINS      = 256;
constexpr int POOL_TRACKS      = 8;
constexpr int POOL_INSTRUMENTS = 128;
static_assert(POOL_INSTRUMENTS == PROGRAM_SLOTS,
              "the engine's program table is one row per instrument — the two sizes are one number");
constexpr int POOL_TABLES      = 128;
constexpr int POOL_GROOVES     = 128;
constexpr int POOL_EQPRESETS   = 128;
constexpr int POOL_SCALES      = 16;

// Rows in one chain and steps in one phrase, fixed by the screen geometry.
constexpr int CHAIN_ROWS  = 16;
constexpr int PHRASE_ROWS = 16;

// ─── small helpers ────────────────────────────────────────────────────────────────────────────

// Lower 8 bits as 2-digit UPPERCASE hex.
inline std::string hex2(int v) {
    static const char* H = "0123456789ABCDEF";
    unsigned b = static_cast<unsigned>(v) & 0xFFu;
    std::string s(2, '0');
    s[0] = H[(b >> 4) & 0xF];
    s[1] = H[b & 0xF];
    return s;
}
inline std::string default_instrument_name(int id) { return "INST" + hex2(id); }
inline std::string default_table_name(int id)      { return "TBL"  + hex2(id); }

// ─── enums (serialised by NAME) ─────────────────────────────────────────────────────────────────

// ModType and ModDest: voice_codes.h, which the engine shares.
// SAMPLER, SOUNDFONT and the synths play in the engine; EXTERNAL leaves as MIDI (midi_out.h). MACRO is
// the vendored macro-oscillator (vendor/braids), one of MACRO_MODEL_NAMES.
// ⚠️ Append only. The TYPE cell steps in `INSTRUMENT_TYPE_CYCLE` order, not this one; a build without MIDI
// skips EXTERNAL there (`instrument_type_offered`).
enum class InstrumentType { SAMPLER, SOUNDFONT, EXTERNAL, MACRO, FM, ACID, POLY, MONO, HOOVER, BOOM };

// Each enum's names, in enum order: index 0 also answers for an out-of-range value.
inline constexpr const char* MOD_TYPE_NAMES[] = {"NONE", "AHD", "ADSR", "LFO", "DRUM", "TRIG",
                                                 "TRACKING", "SCALAR", "ENV", "VELOCITY"};
inline constexpr const char* MOD_DEST_NAMES[] = {"NONE", "VOLUME", "PAN", "PITCH", "FINE_PITCH",
                                                 "FILTER_CUTOFF", "FILTER_RES", "SAMPLE_START",
                                                 "MOD_AMT", "MOD_RATE", "MOD_BOTH", "TIMBRE", "COLOR",
                                                 "MOD1_AMT", "MOD1_RATE", "MOD1_BOTH",
                                                 "MOD2_AMT", "MOD2_RATE", "MOD2_BOTH",
                                                 "MOD3_AMT", "MOD3_RATE", "MOD3_BOTH",
                                                 "MOD4_AMT", "MOD4_RATE", "MOD4_BOTH"};
inline constexpr const char* INSTRUMENT_TYPE_NAMES[] = {"SAMPLER", "SOUNDFONT", "EXTERNAL", "MACRO", "FM",
                                                       "ACID", "POLY", "MONO", "HOOVER", "BOOM"};

// A MACRO instrument's models. A file stores the name; the index is the oscillator's own shape number
// (braids/settings.h, MacroOscillatorShape), so the order is upstream's.
// ⚠️ A name is never changed or reused: a saved instrument finds its model by it.
inline constexpr const char* MACRO_MODEL_NAMES[] = {
    "CSAW", "MRPH", "SWSQ", "FOLD", "BUZZ", "SUBQ", "SUBS", "SYNQ", "SYNS", "SAW3", "SQR3", "TRI3",
    "SIN3", "RING", "SWRM", "COMB", "TOY*", "ZLPF", "ZPKF", "ZBPF", "ZHPF", "VOSM", "VOWL", "VFOF",
    "HARM", "FM",   "FBFM", "WTFM", "PLUK", "BOWD", "BLOW", "FLUT", "BELL", "DRUM", "KICK", "CYMB",
    "SNAR", "WTBL", "WMAP", "WLIN", "WTX4", "NOIS", "TWNQ", "CLKN", "CLOU", "PRTC", "QPSK"};

// ⚠️ Display names, not the serialised ones above — swapping them widens the UI or breaks the file.
// DRUM and TRIG load as AHD and ADSR; TRK follows the note's pitch; SCL's `amount` IS the output;
// ENV is a curved ADSR timed in seconds; VEL is the note's velocity. Only AHD, ADSR, LFO, TRK and VEL
// are offered.
inline constexpr const char* MOD_TYPE_DISPLAY_NAMES[] = {"---", "AHD", "ADSR", "LFO", "DRUM", "TRIG",
                                                         "TRK", "SCL", "ENV", "VEL"};
inline constexpr const char* MOD_DEST_DISPLAY_NAMES[] = {"---", "VOL", "PAN", "PITCH", "FINE", "CUT",
                                                         "RES", "STA", "MOD A", "MOD R", "MOD B", "TIMB",
                                                         "COLR",
                                                         "M1 AMT", "M1 RATE", "M1 BOTH",
                                                         "M2 AMT", "M2 RATE", "M2 BOTH",
                                                         "M3 AMT", "M3 RATE", "M3 BOTH",
                                                         "M4 AMT", "M4 RATE", "M4 BOTH"};

template <typename E, size_t N>
inline const char* enum_name(E e, const char* const (&names)[N]) {
    const auto i = static_cast<size_t>(e);
    return i < N ? names[i] : names[0];
}
template <typename E, size_t N>
inline bool enum_from_name(const std::string& s, const char* const (&names)[N], E& out) {
    for (size_t i = 0; i < N; ++i)
        if (s == names[i]) { out = static_cast<E>(i); return true; }
    return false;
}

inline const char* mod_type_name(ModType t) { return enum_name(t, MOD_TYPE_NAMES); }
inline const char* mod_dest_name(ModDest d) { return enum_name(d, MOD_DEST_NAMES); }
// The name a project file stores. Screens show instrument_type_label (below).
inline const char* instrument_type_name(InstrumentType t) { return enum_name(t, INSTRUMENT_TYPE_NAMES); }
inline const char* mod_type_display_name(ModType t) { return enum_name(t, MOD_TYPE_DISPLAY_NAMES); }
inline const char* mod_dest_display_name(ModDest d) { return enum_name(d, MOD_DEST_DISPLAY_NAMES); }
inline bool mod_type_from_name(const std::string& s, ModType& out) { return enum_from_name(s, MOD_TYPE_NAMES, out); }
inline bool mod_dest_from_name(const std::string& s, ModDest& out) { return enum_from_name(s, MOD_DEST_NAMES, out); }
inline bool instrument_type_from_name(const std::string& s, InstrumentType& out) {
    return enum_from_name(s, INSTRUMENT_TYPE_NAMES, out);
}

// An index into MACRO_MODEL_NAMES and back. An unknown name leaves `out` alone, as the enums do.
inline const char* macro_model_name(int model) { return enum_name(model, MACRO_MODEL_NAMES); }
inline bool macro_model_from_name(const std::string& s, int& out) {
    return enum_from_name(s, MACRO_MODEL_NAMES, out);
}

// The virtual-analog engine (synth::va::engine) an instrument type plays, or -1.
inline int va_engine_index(InstrumentType t) {
    const int i = static_cast<int>(t) - static_cast<int>(InstrumentType::ACID);
    return i >= 0 && i < synth::va::ENGINES ? i : -1;
}
static_assert(static_cast<int>(InstrumentType::HOOVER) - static_cast<int>(InstrumentType::ACID) + 1 == synth::va::ENGINES,
              "a type per engine");

/** The type as a screen shows it: an engine's own name, which may be newer than the stored one. */
inline const char* instrument_type_label(InstrumentType t) {
    const int va = va_engine_index(t);
    return va >= 0 ? synth::va::engine(va).name : instrument_type_name(t);
}

// What the TYPE and DEST cells cycle over, and how many models a MACRO instrument has.
inline constexpr int INSTRUMENT_TYPE_COUNT = static_cast<int>(std::size(INSTRUMENT_TYPE_NAMES));
inline constexpr int MACRO_MODEL_COUNT     = static_cast<int>(std::size(MACRO_MODEL_NAMES));
inline constexpr int MOD_DEST_COUNT        = static_cast<int>(std::size(MOD_DEST_NAMES));
// Whether the MODS screen offers a DEST: TIMBRE and COLOR only on MACRO; STA nowhere, since nothing
// reads it (a project that has it keeps it).
inline bool mod_dest_offered(InstrumentType t, ModDest d) {
    switch (d) {
        case ModDest::SAMPLE_START: return false;
        case ModDest::TIMBRE: case ModDest::COLOR:
            return t == InstrumentType::MACRO;
        default: return true;
    }
}
static_assert(std::size(MOD_TYPE_DISPLAY_NAMES) == std::size(MOD_TYPE_NAMES) &&
              std::size(MOD_DEST_DISPLAY_NAMES) == std::size(MOD_DEST_NAMES), "a name per entry");

// ─── leaf structs ───────────────────────────────────────────────────────────────────────────────
// The FM synth: the patch it plays and the file it was read from. `mode` ("6OP", "4OP", "2OP") picks the
// folder PATCH steps through and the files LOAD lists. The patch itself is kept, so a song plays the
// same without the file. BRIGHT and ENV sit over the patch, 0x80 = as written: BRIGHT moves every
// modulator's level, ENV stretches every envelope (synths/fm.cpp).
constexpr int FM_KNOB_CENTRE = 0x80;
struct FmSettings {
    std::string mode      = "6OP";
    std::string patchName = "INIT VOICE";
    std::string patchFile;     // "" for none
    int         patchIndex = 0;   // the voice inside that file
    FmPatch     patch = fm_init_patch(6);
    int         bright = FM_KNOB_CENTRE;   // 0-255
    int         env    = FM_KNOB_CENTRE;   // 0-255

    bool operator==(const FmSettings& o) const {
        return mode == o.mode && patchName == o.patchName && patchFile == o.patchFile &&
               patchIndex == o.patchIndex && patch == o.patch && bright == o.bright && env == o.env;
    }
};
inline int fm_mode_ops(const std::string& mode) { return mode == "2OP" ? 2 : mode == "4OP" ? 4 : 6; }
inline const char* fm_mode_name(int ops) { return ops == 2 ? "2OP" : ops == 4 ? "4OP" : "6OP"; }

// One virtual-analog engine's settings. Parameters are keyed by name and hold only what differs from
// the engine's default, so a build whose engine has other parameters, or none, keeps what it cannot use.
struct VaPatch {
    int preset = 0;                      // 1.. = the preset last picked; 0 = none
    std::map<std::string, int> params;   // 00-FF
    bool operator==(const VaPatch& o) const { return preset == o.preset && params == o.params; }
    bool operator!=(const VaPatch& o) const { return !(*this == o); }
};

// A Note always serialises BOTH pitch and octave (no field defaults). The default ctor is EMPTY.
struct Note {
    int pitch  = -1;  // 0-11 chromatic, -1 = empty, -2 = OFF
    int octave = 0;
    bool operator==(const Note& o) const { return pitch == o.pitch && octave == o.octave; }
    bool operator!=(const Note& o) const { return !(*this == o); }
    static Note EMPTY() { return Note{-1, 0}; }
    static Note OFF()   { return Note{-2, 0}; }   // lets go of the note sounding on the track
    static Note C4()    { return Note{ 0, 4}; }
};

// ⚠️ A note cell has THREE states. "Not empty" is not "plays a note": ask the one you mean.
inline bool note_is_off(const Note& n)   { return n.pitch == -2; }
inline bool note_is_pitch(const Note& n) { return n.pitch >= 0; }

// ─── Note ↔ MIDI ↔ display ──────────────────────────────────────────────────────────────────────
inline int note_to_midi(const Note& n) {
    if (n.pitch < 0) return -1;
    return (n.octave + 1) * 12 + n.pitch;  // C-4 = 60 (standard MIDI)
}
inline Note note_from_midi(int midi) {
    if (midi < 0 || midi > 127) return Note::EMPTY();
    return Note{midi % 12, midi / 12 - 1};
}

// An authored 0x00-0xFF byte as a 0-1 gain. The model's own arithmetic, shared by the sequencer, UI
// and MIDI — one copy.
inline float hex_to_float(int hex) { return (hex & 0xFF) / 255.0f; }

// Two chars each, so every note renders in a fixed 3-char cell.
inline const char* const NOTE_NAMES[12] = {"C-", "C#", "D-", "D#", "E-", "F-",
                                           "F#", "G-", "G#", "A-", "A#", "B-"};

/** "C-4", "OFF", or "---" when empty — the 3-char cell every grid draws. */
inline std::string note_name(const Note& n) {
    if (note_is_off(n)) return "OFF";
    if (n.pitch < 0 || n.pitch > 11) return "---";
    return std::string(NOTE_NAMES[n.pitch]) + std::to_string(n.octave);
}

// One command cell: an effect code (FX_NONE = empty), its value, and R+B's switch (see `as_played`).
struct FxSlot {
    int  type  = 0x00;
    int  value = 0x00;
    bool off   = false;
};
inline bool operator==(const FxSlot& a, const FxSlot& b) {
    return a.type == b.type && a.value == b.value && a.off == b.off;
}
inline bool operator!=(const FxSlot& a, const FxSlot& b) { return !(a == b); }

// FX1..FX3. ⚠️ The file names them `fx1Type`, `fx2Value`, `fx3Off`…: the one place a model field does
// not mirror its JSON key, so `project_io.h` maps index to name.
inline constexpr int FX_SLOTS = 3;
using FxSlots = std::array<FxSlot, FX_SLOTS>;

// A further note on a step, beside the step's own: TABLETOP's pads. It sounds on its instrument's own
// lane of the track, so it cuts nothing but itself.
struct StepHit {
    Note note       = Note::EMPTY();
    int  instrument = 0x00;
    int  volume     = 0x7F;
    bool operator==(const StepHit& o) const { return note == o.note && instrument == o.instrument && volume == o.volume; }
};

struct PhraseStep {
    Note note = Note::EMPTY();
    int  instrument = 0x00;
    int  volume     = 0x7F;
    FxSlots fx{};
    // Parameter changes from this row on (songcore/param_lock.h): control key → the value it shows.
    std::map<std::string, int> locks{};
    // TABLETOP only, and only on a step with a note. The tracker's screens neither show nor write them.
    std::vector<StepHit> more{};
    int  hits    = 0;       // BOOM voices beside the note and the HIT cells, bit v
    bool ownLane = false;   // the note sounds on its instrument's lane, as `more` does
};

/** A step that triggers a note — an OFF does not, and neither does its instrument column. */
inline bool step_has_note(const PhraseStep& s) { return note_is_pitch(s.note); }

struct Phrase {
    int id = 0;
    std::vector<PhraseStep> steps = std::vector<PhraseStep>(16);
    Phrase() = default;
    explicit Phrase(int id_) : id(id_) {}
};

struct Chain {
    int id = 0;
    std::vector<int> phraseRefs      = std::vector<int>(16, -1);
    std::vector<int> transposeValues = std::vector<int>(16, 0);
    Chain() = default;
    explicit Chain(int id_) : id(id_) {}
};

// The phrase a chain row names, or -1.
// ⚠️ Every bound on a chain row lives here: the arrays may be short and a hand-edited .ptp can hold
// 9999, which would go straight into `project.phrases[ref]`.
inline int chain_phrase_ref(const Chain& c, int row) {
    if (row < 0 || row >= CHAIN_ROWS || row >= static_cast<int>(c.phraseRefs.size())) return -1;
    const int ref = c.phraseRefs[static_cast<size_t>(row)];
    return (ref >= 0 && ref < POOL_PHRASES) ? ref : -1;
}

// A chain row with no phrase. ⚠️ Shared by the scheduler and `nominal_spp_beats`, so a song row's
// length means the same to both.
inline bool chain_is_empty(const Chain& c, int index) { return chain_phrase_ref(c, index) < 0; }

struct TableRow {
    int transpose = 0x00;
    int volume    = -1;
    FxSlots fx{};
};

// A step and a table row both carry `fx`; these read either. A slot NUMBER is 1..3, as on screen and
// in the playback state (0 = none); out of range it reads as an empty slot.
template <typename Row> const FxSlot& fx_slot(const Row& r, int slot) {
    static const FxSlot none{};
    return slot >= 1 && slot <= FX_SLOTS ? r.fx[static_cast<size_t>(slot - 1)] : none;
}
template <typename Row> FxSlot& fx_slot_ref(Row& r, int slot) {   // ⚠️ slot must be 1..3
    return r.fx[static_cast<size_t>(slot - 1)];
}
// The leftmost slot carrying `type`, or 0.
template <typename Row> int slot_with_fx(const Row& r, int type) {
    for (int slot = 1; slot <= FX_SLOTS; ++slot)
        if (r.fx[static_cast<size_t>(slot - 1)].type == type) return slot;
    return 0;
}
// True when any slot carries `type`.
template <typename Row> bool has_fx(const Row& r, int type) { return slot_with_fx(r, type) != 0; }

// ─── A command switched off ──────────────────────────────────────────────────────────────────────
// R+B on a phrase or table command switches it off: it stays in its cell and in the file, and plays
// as an empty slot.
// ⚠️ Playback reads a step or a table row through `as_played`. A reader that takes the raw slots
// plays a command the user has switched off.

// The commands alone, for a reader on the tick: a whole step also copies its `locks` and `more`.
inline FxSlots played_fx(FxSlots fx) {
    for (FxSlot& f : fx) if (f.off) f = FxSlot{};
    return fx;
}
template <typename Row> Row as_played(Row r) {
    r.fx = played_fx(r.fx);
    return r;
}
// An empty slot is never off, so a command later typed or pasted into it starts on.
template <typename Row> void drop_off_from_empty(Row& r) {
    for (FxSlot& f : r.fx) if (f.type == 0x00) f.off = false;
}

struct Table {
    int id = 0;
    std::string name = default_table_name(0);
    std::vector<TableRow> rows = std::vector<TableRow>(16);
    Table() = default;
    explicit Table(int id_) : id(id_), name(default_table_name(id_)) {}
};

// An envelope row's exact time from an older song, which counted tics: it plays while the row still
// holds `value` on `curve`, so editing either hands the row back to its own scale.
struct KeptEnvTime {
    int value = -1;   // −1 = none
    int curve = 0;
    int us    = 0;
};
enum EnvTimeRow { ENV_ATTACK, ENV_HOLD, ENV_DECAY, ENV_RELEASE, ENV_TIME_ROWS };

struct ModSlot {
    ModType type = ModType::NONE;
    ModDest dest = ModDest::NONE;
    int amount = 0xFF;
    int attack = 0x00, hold = 0x00, decay = 0x00;
    int sustain = 0x80;
    int release = 0x00;
    int oscShape = 0x00, lfoTrigMode = LFO_FREE;
    int lfoPolarity = LFO_BI;   // the LFO_* and CURVE_* numbers: voice_codes.h
    int lfoFreq = 0x40;
    // ⚠️ LINEAR is what a file without the key means, so older songs keep their sound; a slot the user
    // turns into AHD/ADSR starts ANALOG.
    int curve = CURVE_LINEAR;
    KeptEnvTime kept[ENV_TIME_ROWS];   // by EnvTimeRow
};

// Which scale the slot's ATK, HOLD, DEC and REL values are read on (`env_ms`).
inline int env_scale(const ModSlot& m) { return m.type == ModType::ENV ? ENV_SCALE_LOG : m.curve; }

inline int env_row_value(const ModSlot& m, EnvTimeRow r) {
    return r == ENV_ATTACK ? m.attack : r == ENV_HOLD ? m.hold : r == ENV_DECAY ? m.decay : m.release;
}

// The row's kept time, if it still applies.
inline bool env_row_kept(const ModSlot& m, EnvTimeRow r) {
    const KeptEnvTime& k = m.kept[r];
    return (m.type == ModType::AHD || m.type == ModType::ADSR) && k.value >= 0 &&
           k.value == env_row_value(m, r) && k.curve == m.curve;
}

// What the row plays, in ms.
inline double env_row_ms(const ModSlot& m, EnvTimeRow r) {
    return env_row_kept(m, r) ? m.kept[r].us / 1000.0 : env_ms(env_row_value(m, r), env_scale(m));
}

// A new groove: two plain 12-tic steps — no groove, but the pair its swing bends is on screen.
// 12 is `TICS_PER_STEP`, spelled out because timing.h includes this file (groove_bank.h asserts it).
inline std::vector<int> default_groove_steps() {
    std::vector<int> s(16, -1);
    s[0] = 12;
    s[1] = 12;
    return s;
}

struct Groove {
    int id = 0;
    std::string name;  // "" = unnamed; the screen then names it by its steps (groove_bank.h)
    std::vector<int> steps = default_groove_steps();
    // Tics per plain step in `steps`: 6, 12 or 24. ⚠️ The groove's alone — an effect's tic stays 1/12.
    int ticksPerStep = 12;
    Groove() = default;
    explicit Groove(int id_) : id(id_) {}
};

// One of the 16 scales: which of the twelve intervals from the key are in it.
// ⚠️ All twelve (the default) means chromatic — no quantizing, which every consumer must keep.
struct Scale {
    int id = 0;
    std::string name;                                        // "" = never named
    std::vector<int> enabled = std::vector<int>(12, 1);      // 1 = the degree is in the scale
    Scale() = default;
    explicit Scale(int id_) : id(id_) {}
};

/** Is every degree in? Then the scale constrains nothing and every quantizer is the identity. */
inline bool scale_is_chromatic(const Scale& s) {
    if (s.enabled.size() != 12) return true;   // a malformed pool must not silently mute notes
    for (int e : s.enabled)
        if (e == 0) return false;
    return true;
}

struct EqBand {
    int type = 0;
    int freq = 0x80;
    int gain = 120;
    int q    = 0x80;
};

struct EqPreset {
    int id = 0;
    std::vector<EqBand> bands = std::vector<EqBand>(3);
    EqPreset() = default;
    explicit EqPreset(int id_) : id(id_) {}
};

struct Track {
    int id = 0;
    std::vector<int> chainRefs;   // empty default
    int  volume = 0xFF;
    bool mute   = false;   // the one switch R+B flips and R+A sets; mute and solo are not two states
    bool sendPost = true;  // sends taken after the fader (POST), not before it (PRE); a file without the key is PRE
    // DESK DRIVE of its tabletop mixer channel, 00 off. Tracks of one `driveGroup` above 0 are one
    // channel (LIVE 4's): one stage over their sum.
    int  drive = 0, driveGroup = 0;
    Insert insert;   // the box in that channel's insert jack
    Track() = default;
    explicit Track(int id_) : id(id_) {}
};

struct SFOverrides {
    int ampAttack = -1, ampDecay = -1, ampSustain = -1, ampRelease = -1;
    int filterCut = -1, filterRes = -1;
    bool operator==(const SFOverrides& o) const {
        return ampAttack == o.ampAttack && ampDecay == o.ampDecay && ampSustain == o.ampSustain &&
               ampRelease == o.ampRelease && filterCut == o.filterCut && filterRes == o.filterRes;
    }
    bool operator!=(const SFOverrides& o) const { return !(*this == o); }
};

// An EXTERNAL instrument's CC slot: the controller, and the value sent with each note-on.
struct MidiCcSlot {
    int cc    = -1;   // -1 = slot unused | 0-127
    int value = -1;   // -1 = send nothing on note-on | 0-127
    bool operator==(const MidiCcSlot& o) const { return cc == o.cc && value == o.value; }
    bool operator!=(const MidiCcSlot& o) const { return !(*this == o); }
};

constexpr int MIDI_CC_SLOTS = 4;

// An EXTERNAL instrument's BEND: the semitones its device bends at full wheel.
constexpr int MIDI_BEND_RANGE_MIN = 1, MIDI_BEND_RANGE_MAX = 48, MIDI_BEND_RANGE_DEFAULT = 12;

// One knob pointed at one parameter (midi_map.h). ⚠️ `dest` is a saved `MapDestId` (append-only).
// The range is in the destination's units and may be inverted.
struct MidiMapping {
    uint8_t controller = 0;   // the CC number the knob sends, 0-127
    uint8_t dest       = 0;   // 0 = empty
    uint8_t scopeIndex = 0;
    int     rangeMin   = 0;
    int     rangeMax   = 255;

    bool operator==(const MidiMapping& o) const {
        return controller == o.controller && dest == o.dest && scopeIndex == o.scopeIndex &&
               rangeMin == o.rangeMin && rangeMax == o.rangeMax;
    }
    bool operator!=(const MidiMapping& o) const { return !(*this == o); }
};

struct Instrument {
    int id = 0;
    std::string name = default_instrument_name(0);
    int volume = 0xFF;
    int pan = 0x80;
    Note root = Note::C4();
    int detune = 0x80;
    int drive = 0x00, crush = 0x0, downsample = 0x0;
    std::string filterType = "off";
    int filterCut = 0x00, filterRes = 0x00;
    int sampleStart = 0x00, sampleEnd = 0xFF;
    bool reverse = false;
    std::string loopMode = "off";
    int loopStart = 0x00, loopEnd = 0xFF;
    std::optional<std::string> sampleFilePath;   // null
    int tableId = -1, tableTicRate = 0x06;
    std::vector<ModSlot> modSlots = std::vector<ModSlot>(4);
    InstrumentType instrumentType = InstrumentType::SAMPLER;
    std::optional<std::string> soundfontPath;    // null
    int sfBank = 0, sfPreset = 0;
    SFOverrides sfOverrides{};
    int reverbSend = 0x00, delaySend = 0x00;
    std::array<int, BUS_EXTRA_COUNT> fxSends{};   // to buses 3..8
    int eqSlot = -1;
    int slicingMode = 0;
    std::vector<int64_t> sliceMarkers;

    // OFF exempts the instrument from the scale quantizer, chain TSP and project transpose (a kit).
    bool transposeEnabled = true;

    FmSettings fm{};   // FM only
    synth::drums::Patch drum{};   // BOOM only: the machine's knobs
    std::map<std::string, VaPatch> va{};   // ACID, POLY, MONO, HOOVER, by engine name

    // ── EXTERNAL only; `volume` scales velocity and `pan` becomes CC 10 ──
    int midiChannel = 0;    // 0-15, shown 1-16
    int midiBank    = -1;   // -1 = send nothing; else the bank sent (CC0/CC32) before the program
    int midiProgram = -1;   // -1 = send nothing; else the program sent with the first note-on
    // Gate length in tics; 0 holds the note until the next note or KIL.
    int midiLen = 0;
    // The pitch commands are scaled to it, and it is sent (RPN 0) before a take's first bend.
    int midiBendRange = MIDI_BEND_RANGE_DEFAULT;
    std::vector<MidiCcSlot> midiCC = std::vector<MidiCcSlot>(MIDI_CC_SLOTS);

    // ── MACRO only ──
    int macroModel  = 0;      // an index into MACRO_MODEL_NAMES
    // 00-FF each; what the two shape depends on the model.
    int macroTimbre = 0x80;
    int macroColor  = 0x80;

    Instrument() = default;
    explicit Instrument(int id_) : id(id_), name(default_instrument_name(id_)) {}
};

// What a type change that starts the sound afresh keeps: the name and the slot's place in the mix and
// the song — level, pan, sends, EQ, table.
inline void keep_instrument_place(Instrument& to, const Instrument& from) {
    to.id           = from.id;
    to.name         = from.name;
    to.volume       = from.volume;
    to.pan          = from.pan;
    to.reverbSend   = from.reverbSend;
    to.delaySend    = from.delaySend;
    to.fxSends      = from.fxSends;
    to.eqSlot       = from.eqSlot;
    to.tableId      = from.tableId;
    to.tableTicRate = from.tableTicRate;
}

// The type `delta` steps on from `from`, wrapping. `external` false passes over EXTERNAL (a build
// without MIDI), also when stepping away from a slot that already is one.
/** The order the TYPE cell steps through — not the enum's, which only grows at its end. */
inline constexpr InstrumentType INSTRUMENT_TYPE_CYCLE[] = {
    InstrumentType::SAMPLER, InstrumentType::SOUNDFONT, InstrumentType::FM, InstrumentType::MACRO,
    InstrumentType::ACID,    InstrumentType::POLY,      InstrumentType::MONO, InstrumentType::HOOVER,
    InstrumentType::BOOM,    InstrumentType::EXTERNAL};
static_assert(std::size(INSTRUMENT_TYPE_CYCLE) == std::size(INSTRUMENT_TYPE_NAMES), "every type in the cycle");

/** What the TYPE cell offers: everything, but EXTERNAL only where there is MIDI and an engine only
 *  once it is built. */
inline bool instrument_type_offered(InstrumentType t, bool midi) {
    const int va = va_engine_index(t);
    if (va >= 0 && synth::va::engine(va).paramCount <= 0) return false;
    return midi || t != InstrumentType::EXTERNAL;
}

/** The next offered type from `cur`, one step either way, wrapping. */
inline InstrumentType next_instrument_type(InstrumentType cur, int delta, bool midi) {
    const int n = static_cast<int>(std::size(INSTRUMENT_TYPE_CYCLE));
    int at = 0;
    for (int i = 0; i < n; ++i) if (INSTRUMENT_TYPE_CYCLE[i] == cur) at = i;
    const int step = delta < 0 ? -1 : 1;
    for (int k = 1; k <= n; ++k) {
        const InstrumentType t = INSTRUMENT_TYPE_CYCLE[((at + step * k) % n + n) % n];
        if (instrument_type_offered(t, midi)) return t;
    }
    return cur;
}

// A note that picks a slice (C-4 = slice 0) rather than a pitch. `sliceOverride` = the step's SLI or -1.
// ⚠️ Whatever moves notes musically must leave such a note alone, or a kit plays a different drum.
inline bool note_selects_slice(const Instrument& ins, int sliceOverride) {
    return (ins.slicingMode != 0 || sliceOverride >= 0) && !ins.sliceMarkers.empty();
}

/** The name is still the auto-generated "INSTxx" — nobody named this slot. */
inline bool instrument_has_default_name(const Instrument& ins) {
    return ins.name == default_instrument_name(ins.id);
}

// The slot holds nothing and may be claimed.
// ⚠️ A null `sampleFilePath` alone is not "free": a SoundFont instrument has one too.
inline bool instrument_is_free(const Instrument& ins) {
    return !ins.sampleFilePath.has_value() && !ins.soundfontPath.has_value() &&
           ins.instrumentType == InstrumentType::SAMPLER;
}

/** Does this instrument's event stream leave the process? Both consumers ask this one predicate, so
 *  a note is never played twice or dropped. */
inline bool instrument_routes_external(const Instrument& ins) {
    return ins.instrumentType == InstrumentType::EXTERNAL;
}

/** A synth makes its own sound: it plays with no file behind it. */
inline bool instrument_is_synth(const Instrument& ins) {
    return ins.instrumentType == InstrumentType::FM || ins.instrumentType == InstrumentType::MACRO ||
           ins.instrumentType == InstrumentType::BOOM || va_engine_index(ins.instrumentType) >= 0;
}

// A new step's V is 7F, and ACID accents a note from V 64. So a note entered on an ACID instrument gets
// V 60: no accent until the user raises it.
inline constexpr int ACID_NEW_NOTE_VOLUME = 0x60;
// A BOOM step is accented at V 7F. A new one is not.
inline constexpr int BOOM_PLAIN_VOLUME = 0x40;
inline constexpr int BOOM_ACCENT_VOLUME = 0x7F;
inline void new_note_volume(const Instrument& ins, PhraseStep& step) {
    if (ins.instrumentType == InstrumentType::ACID) step.volume = ACID_NEW_NOTE_VOLUME;
    if (ins.instrumentType == InstrumentType::BOOM) step.volume = BOOM_PLAIN_VOLUME;
}

// ─── The virtual-analog engines' settings ───────────────────────────────────────────────────────

// Parameter `i` of `e` as this instrument has it.
inline int va_value(const Instrument& ins, const synth::va::Engine& e, int i) {
    const auto patch = ins.va.find(e.key());
    if (patch != ins.va.end()) {
        const auto v = patch->second.params.find(e.params[i].name);
        if (v != patch->second.params.end()) return std::clamp(v->second, 0, 255);
    }
    return e.params[i].def;
}

inline int va_preset(const Instrument& ins, const synth::va::Engine& e) {
    const auto patch = ins.va.find(e.key());
    return patch != ins.va.end() ? patch->second.preset : 0;
}

inline void va_set(Instrument& ins, const synth::va::Engine& e, int i, int value) {
    value = synth::va::snap(va_value(ins, e, i), std::clamp(value, 0, 255), e.params[i].top);
    VaPatch& patch = ins.va[e.key()];
    if (value == e.params[i].def) patch.params.erase(e.params[i].name);
    else patch.params[e.params[i].name] = value;
    if (patch == VaPatch{}) ins.va.erase(e.key());
}

// Preset `n` (1..presetCount) over every parameter; 0 = the parameters' defaults.
inline void va_apply_preset(Instrument& ins, const synth::va::Engine& e, int n) {
    n = std::clamp(n, 0, e.presetCount);
    VaPatch patch;
    patch.preset = n;
    for (int i = 0; n > 0 && i < e.paramCount; ++i)
        if (e.presets[n - 1].value[i] != e.params[i].def) patch.params[e.params[i].name] = e.presets[n - 1].value[i];
    if (patch == VaPatch{}) ins.va.erase(e.key());
    else ins.va[e.key()] = std::move(patch);
}

// The controller a bus CC names for this instrument: 0-127 passes, a slot id becomes its `cc`; −1 = none.
// ⚠️ −1 must never fall back to the raw id: 128 masks to CC 0, BANK SELECT.
inline int resolve_cc_param(const Instrument& ins, uint8_t param) {
    const int slot = cc_slot_index(param);
    if (slot < 0) return param <= 127 ? static_cast<int>(param) : -1;
    if (static_cast<size_t>(slot) >= ins.midiCC.size()) return -1;
    return ins.midiCC[static_cast<size_t>(slot)].cc;
}

// The .ptp / .pti format a writer stamps. What is in memory is always this format; older files are
// migrated on load (project_io.h).
inline constexpr int PROJECT_FORMAT_VERSION = 3;
inline constexpr int PRESET_FORMAT_VERSION  = 2;

// One send bus. ⚠️ A removed bus goes back to `BusSlot{}`, and its number stays empty.
struct BusSlot {
    int         type = BUS_EMPTY;   // BUS_* (send_cells.h)
    ReverbCells reverb;
    DelayCells  delay;              // its `reverbSend` is not read: see `send`
    int         wet = 0x80, inputEq = -1;
    bool        mute = false;
    std::string preset;             // the preset row's label
    std::array<int, BUS_COUNT> send{};   // level to each bus, 00-FF
    BusFxCells  fx{};               // the types after DELAY (bus_fx.h)
    int         drive = 0;          // DESK DRIVE on what the bus gives back, 00 off
    // Its TABLETOP mixer strip, after `drive`: the EQ preset (-1 none), FILTER and PAN, and whether `send`
    // is taken after the fader (`wet`, with the mute and PAN) and not above it.
    Insert      insert;   // between `drive` and the EQ
    int         eqSlot = -1, filter = KNOB_MID, pan = KNOB_MID;
    bool        sendPost = false;
    // A newer build's number keys on a type this one does not know: saved as they were loaded.
    std::vector<std::pair<std::string, int>> unknown;
};
inline bool operator==(const BusSlot& a, const BusSlot& b) {
    return a.type == b.type && a.reverb == b.reverb && a.delay == b.delay && a.wet == b.wet &&
           a.inputEq == b.inputEq && a.mute == b.mute && a.preset == b.preset && a.send == b.send &&
           a.fx == b.fx && a.drive == b.drive && a.insert == b.insert && a.eqSlot == b.eqSlot &&
           a.filter == b.filter && a.pan == b.pan && a.sendPost == b.sendPost && a.unknown == b.unknown;
}
inline bool operator!=(const BusSlot& a, const BusSlot& b) { return !(a == b); }

// ─── MIDI FEEL: the timing of a hardware MIDI rig (midi_feel.h, docs/MIDI-FEEL.md) ──────────────
constexpr int HUMANISE_MS_MAX   = 50;
// The amounts HUMANISE offers, OFF first.
constexpr std::array<int, 5> HUMANISE_MS = {0, 5, 10, 20, 30};
constexpr int FEEL_DEVICES      = 8;
constexpr int FEEL_OUTPUTS      = 4;      // the sequencer's MIDI OUT sockets, A to D
constexpr int FEEL_JITTER_MAX   = 200;    // tenths of a ms
constexpr int FEEL_RESPONSE_MAX = 250;    // tenths of a ms
constexpr int FEEL_THRU_MAX     = 2000;   // µs for each THRU hop

// One patched box: it plays one instrument.
struct FeelDevice {
    int instrument = 0;
    int output     = 0;    // which OUT socket its cable comes from
    int response   = 30;   // MIDI in to sound out, tenths of a ms

    bool operator==(const FeelDevice& o) const {
        return instrument == o.instrument && output == o.output && response == o.response;
    }
    bool operator!=(const FeelDevice& o) const { return !(*this == o); }
};

struct MidiFeel {
    bool on            = false;
    bool runningStatus = true;
    int  jitter        = 5;   // the most a note can be late at random, tenths of a ms
    int  thru          = 3;   // µs for each THRU hop
    int  seed          = 0;   // 00-FF
    std::array<bool, FEEL_OUTPUTS> parallel{};   // false = a daisy chain, true = a THRU box
    // At most FEEL_DEVICES, sorted by `output`. Within one output the order is the cable order and
    // the order the notes of one tick are sent in.
    std::vector<FeelDevice> devices;

    bool operator==(const MidiFeel& o) const {
        return on == o.on && runningStatus == o.runningStatus && jitter == o.jitter && thru == o.thru &&
               seed == o.seed && parallel == o.parallel && devices == o.devices;
    }
    bool operator!=(const MidiFeel& o) const { return !(*this == o); }
};

// TABLETOP (native/tabletop/): the devices on the table and their cables. The engine never reads it.
constexpr int TABLE_DEVICES = 8;
constexpr int TABLE_PADS = 8;   // CRATE's

// A device's macro knob: where it stands, and the knobs it moves as triples of knob, from, to.
struct TableMacro {
    int value = 0;
    std::vector<int> knobs;

    bool operator==(const TableMacro& o) const { return value == o.value && knobs == o.knobs; }
};
constexpr int TABLE_MACROS = 2, TABLE_MACRO_KNOBS = 8;

struct TableDevice {
    std::string type;              // the stored name of the instrument type it plays
    int instrument = -1;
    std::vector<int> tracks;       // 0-7
    std::vector<int> pads;         // CRATE: the instrument of each pad, -1 none
    std::vector<TableMacro> macros;   // its macro knobs; empty: neither is made

    bool operator==(const TableDevice& o) const {
        return type == o.type && instrument == o.instrument && tracks == o.tracks && pads == o.pads &&
               macros == o.macros;
    }
};

constexpr int TABLE_SEQS = 4, TABLE_PARTS = 4;

struct TableSeq {
    std::string type;              // "MINIKEY", "QUADKEY", "ORBIT" or "KNOB ROW"
    std::vector<int> parts;        // the index in `devices` each part's cable goes to; -1: none
    std::vector<int> voices;       // ORBIT: the drum of each lane, when not the first three

    bool operator==(const TableSeq& o) const { return type == o.type && parts == o.parts && voices == o.voices; }
};

// An instrument's own filter, while the LIVE 4 mixer's FILTER knob has it.
struct TableFilter {
    int instrument = -1;
    std::string type = "off";
    int cut = 0;

    bool operator==(const TableFilter& o) const {
        return instrument == o.instrument && type == o.type && cut == o.cut;
    }
};

// One of the three faders on the case, and the parameter it moves (ui/dispatch/sliders.cpp).
// ⚠️ A project file stores the numbers: append only. What a, b, c and key mean is each kind's own.
enum class SliderKind {
    NONE,
    DEST,        // a: MapDestId, b: track or instrument
    PANEL,       // a: instrument, key: the synth panel's control (param_lock.h)
    INSTRUMENT,  // a: instrument, b: row, c: column of INSTRUMENT, key: the instrument's type
    MIXER,       // a: row, b: column of MIXER
    EFFECT,      // a: row of EFFECTS, b: instrument
    MODS,        // a: instrument, b: row, c: modulator
    EQ,          // a: preset, b: row of the EQ editor
    DRUM,        // a: instrument, b: row, c: column of BOOM's panel
    TT_KNOB,     // TABLETOP. a: device, b: knob (tabletop/front.h)
    TT_DESK,     // a: track, or 8 for MIX; b: DeskRow
    TT_LIVE,     // a: channel, or 4 for MIX; b: LiveRow, or MixRow
    TT_BOX,      // a: bus, b: 0 knob or 1 send, c: knob or device
};
inline constexpr int SLIDERS = 3;
struct SliderMap {
    SliderKind  kind = SliderKind::NONE;
    int         a = 0, b = 0, c = 0;
    std::string key;
    bool        operator==(const SliderMap& o) const {
        return kind == o.kind && a == o.a && b == o.b && c == o.c && key == o.key;
    }
    bool operator!=(const SliderMap& o) const { return !(*this == o); }
};

struct TableLayout {
    bool present = false;          // false: the table is read from the song
    std::vector<TableDevice> devices;
    std::vector<int> inputs;       // the track on each mixer input; empty: input n takes track n
    std::vector<TableSeq> seqs;
    std::string mixer;             // "LIVE 4"; empty: DESK 8
    std::vector<int> channels;     // LIVE 4: the channel each track is cabled to, -1 by its sound
    std::vector<int> filters;      // LIVE 4: its four FILTER knobs; empty: all in the middle
    std::vector<int> drives;       // LIVE 4: its four DRIVE knobs; empty: all off
    std::vector<Insert> inserts;   // LIVE 4: the four boxes; empty: none
    std::vector<TableFilter> kept; // and the filters its instruments had before

    bool operator==(const TableLayout& o) const {
        return present == o.present && devices == o.devices && inputs == o.inputs && seqs == o.seqs &&
               mixer == o.mixer && channels == o.channels && filters == o.filters && drives == o.drives &&
               inserts == o.inserts && kept == o.kept;
    }
    bool operator!=(const TableLayout& o) const { return !(*this == o); }
};

// A TABLETOP device's knob automation in one pattern (songcore/knob_lane.h): the knob changes of each
// step, keyed as PhraseStep::locks. Locked, its step is the pattern's step; else it loops on `length`
// steps of its own. Upstream ignores the key in a file.
struct KnobLane {
    int  track = 0, pattern = 0;   // the pattern is a SONG row
    bool lock   = true;
    int  length = 0;               // unlocked: 1..64; 0: never set
    std::map<int, std::map<std::string, int>> steps;
};

struct Project {
    int version = 0;
    std::string name = "UNTITLED";
    int tempo = 128;
    // ⚠️ RUNTIME ONLY, never saved: an incoming MIDI clock's tempo while it leads (SYNC IN); 0 = none.
    // A playback path reads `tempo_in_force()`, not `tempo`; an export plays `tempo`.
    int clockTempo = 0;
    int transpose = 0;
    int masterVolume = 0xFF;
    int masterDrive  = 0;   // DESK DRIVE on the mix sum, 00 off
    // MIX's insert. LIMIT is the master limiter, at the end of the chain; every song starts with it. The
    // limiter also runs while LIM (limiterPreGain) is above 00.
    Insert masterInsert = insert_box(INSERT_LIMIT);
    int masterFilter = KNOB_MID, masterPan = KNOB_MID;   // the MIX strip's; its EQ is masterEqSlot
    int ottDepth = 0, masterBusFx = 0, dustDepth = 0, limiterPreGain = 0;
    std::vector<EqPreset> eqPresets;              // 128, filled by the factory
    // The sends' cells (send_cells.h); the level, input EQ and preset name sit beside them.
    ReverbCells reverb;
    int reverbWet = 0x80, reverbInputEq = -1;
    DelayCells delay;
    int delayWet = 0x80, delayInputEq = -1;
    // The names the preset rows show — labels only. Empty = matched against the built-ins.
    std::string reverbPreset, delayPreset;
    // The two send RETURNS are mixer channels with a mute each. ⚠️ `dryMute` silences the tracks' own
    // sound but NOT what they feed the returns: muting the tracks instead would starve a return heard alone.
    bool reverbMute = false, delayMute = false, dryMute = false;
    int masterEqSlot = -1;
    // Per bus: an optional bus's effect (3..8), and every bus's sends to the others. REV's and DEL's
    // own cells are the fields above; of their slots only `send` is read.
    std::array<BusSlot, BUS_COUNT> fxSlots{};
    std::vector<Phrase>     phrases;              // 256
    std::vector<Chain>      chains;               // 256
    std::vector<Track>      tracks;               // 8
    std::vector<Instrument> instruments;          // 128; an instrument's engine slot is its id
    std::vector<Table>      tables;               // 128
    std::vector<Groove>     grooves;              // 128
    std::vector<Scale>      scales;               // 16 — slot 00 is every track's default

    // The default scale's root, 0-11 (0 = C). SCA moves a track off it during playback, unsaved.
    int scaleKey = 0;

    // ── MIDI intent travels with the song; the device picks are in settings.json ──
    int  midiSyncOut = 0;               // 0 OFF | 1 CLOCK | 2 TRANSPORT | 3 CLOCK+TRANSPORT
    bool midiSendProgramChange = true;

    // Which knob moves which parameter — song content; the knobs' channel is in settings.json.
    std::vector<MidiMapping> midiMappings;
    SliderMap                sliders[SLIDERS];

    // HUMANISE: the most a note comes late by chance, in ms. 0 is off. It needs no rig.
    int      humanise = 0;
    MidiFeel midiFeel;

    TableLayout tabletop;
    std::vector<KnobLane> knobLanes;
};

/** Is there a bus at this number? REV and DEL always. */
inline bool bus_exists(const Project& p, int bus) {
    if (bus == BUS_REV || bus == BUS_DEL) return true;
    if (bus < 0 || bus >= BUS_COUNT) return false;
    const int type = p.fxSlots[static_cast<size_t>(bus)].type;
    return type >= BUS_REVERB && type <= BUS_TYPE_LAST;
}

/** The sends between buses that exist, DEL → REV (the delay's `reverbSend`) among them. */
inline BusMatrix bus_matrix(const Project& p) {
    BusMatrix m{};
    for (int i = 0; i < BUS_COUNT; ++i) {
        for (int j = 0; j < BUS_COUNT; ++j) {
            if (i == j || !bus_exists(p, i) || !bus_exists(p, j)) continue;
            const int level = (i == BUS_DEL && j == BUS_REV)
                                  ? p.delay.reverbSend
                                  : p.fxSlots[static_cast<size_t>(i)].send[static_cast<size_t>(j)];
            m[static_cast<size_t>(i)][static_cast<size_t>(j)] =
                static_cast<uint8_t>(level < 0 ? 0 : (level > 255 ? 255 : level));
        }
    }
    return m;
}

/** Sets a send; false, changing nothing, when it would close a loop. */
inline bool set_bus_send(Project& p, int from, int to, int level) {
    if (from == to || !bus_exists(p, from) || !bus_exists(p, to)) return false;
    if (level > 0 && bus_send_makes_loop(bus_matrix(p), from, to)) return false;
    if (from == BUS_DEL && to == BUS_REV) p.delay.reverbSend = level;
    else p.fxSlots[static_cast<size_t>(from)].send[static_cast<size_t>(to)] = level;
    return true;
}

/** Turns off every send that is on a loop, and no other: for a file no editor wrote. */
inline void cut_bus_loops(Project& p) {
    const BusMatrix m = bus_matrix(p);   // as loaded, so every send of a loop is found
    for (int i = 0; i < BUS_COUNT; ++i)
        for (int j = 0; j < BUS_COUNT; ++j)
            if (m[static_cast<size_t>(i)][static_cast<size_t>(j)] != 0 && bus_send_makes_loop(m, i, j))
                set_bus_send(p, i, j, 0);
}

/** Takes an optional bus away, with every send to and from it. The other numbers do not move. */
inline void remove_bus(Project& p, int bus) {
    if (bus < BUS_EXTRA_FIRST || bus >= BUS_COUNT) return;
    p.fxSlots[static_cast<size_t>(bus)] = BusSlot{};
    for (BusSlot& s : p.fxSlots) s.send[static_cast<size_t>(bus)] = 0;
    for (Instrument& i : p.instruments) i.fxSends[static_cast<size_t>(bus - BUS_EXTRA_FIRST)] = 0;
}

/** A new bus of `type` on an optional slot, its cells at the type's defaults. */
inline void init_bus(Project& p, int bus, int type) {
    if (bus < BUS_EXTRA_FIRST || bus >= BUS_COUNT) return;
    remove_bus(p, bus);   // nothing a file left on the empty slot carries over
    BusSlot& s = p.fxSlots[static_cast<size_t>(bus)];
    s.type = type;
    s.fx   = bus_fx_defaults(type);
}

/** Units the running optional buses before `end` take: each in number order, if it still fits.
 *  REV and DEL always run and are not counted. */
inline int bus_budget_used(const Project& p, int budget, int end = BUS_COUNT) {
    int used = 0;
    for (int bus = BUS_EXTRA_FIRST; bus < end && bus < BUS_COUNT; ++bus) {
        if (!bus_exists(p, bus)) continue;
        const int cost = bus_cost(p.fxSlots[static_cast<size_t>(bus)].type);
        if (used + cost <= budget) used += cost;
    }
    return used;
}

/** Does this bus run under `budget`? A bus that does not keeps all its data. */
inline bool bus_runs(const Project& p, int bus, int budget) {
    if (!bus_exists(p, bus)) return false;
    if (bus < BUS_EXTRA_FIRST) return true;
    return bus_budget_used(p, budget, bus) + bus_cost(p.fxSlots[static_cast<size_t>(bus)].type) <= budget;
}

// The tempo the app plays at: a leading clock's, else the song's TEMPO.
inline int tempo_in_force(const Project& p) { return p.clockTempo > 0 ? p.clockTempo : p.tempo; }

inline bool track_audible(const Project& p, int trackId) {
    if (trackId < 0 || trackId >= static_cast<int>(p.tracks.size())) return false;
    return !p.tracks[static_cast<size_t>(trackId)].mute;
}

// A track's sends (REV, DEL, added buses): PRE leaves them alone when the track's volume moves;
// POST, a new song's default, turns them down with it. MUTE stops them in both. A screen that sets it then pushes the
// mixer, as a mute does (`SongcoreHost::push_globals`).
inline bool track_send_post(const Project& p, int trackId) {
    if (trackId < 0 || trackId >= static_cast<int>(p.tracks.size())) return false;
    return p.tracks[static_cast<size_t>(trackId)].sendPost;
}
inline void set_track_send_post(Project& p, int trackId, bool post) {
    if (trackId < 0 || trackId >= static_cast<int>(p.tracks.size())) return;
    p.tracks[static_cast<size_t>(trackId)].sendPost = post;
}

// The mixer's channels: 0-7 the tracks, then one per send return in bus order (8 reverb, 9 delay,
// 10-15 the optional buses).
constexpr int MIX_CH_REVERB = 8;
constexpr int MIX_CH_DELAY  = 9;
constexpr int MIX_CH_COUNT  = MIX_CH_REVERB + BUS_COUNT;

// Null for a channel the project does not have.
inline bool* mix_channel_mute(Project& p, int ch) {
    if (ch == MIX_CH_REVERB) return &p.reverbMute;
    if (ch == MIX_CH_DELAY)  return &p.delayMute;
    if (ch > MIX_CH_DELAY && ch < MIX_CH_COUNT)   // an empty slot takes no mute
        return bus_exists(p, ch - MIX_CH_REVERB) ? &p.fxSlots[static_cast<size_t>(ch - MIX_CH_REVERB)].mute
                                                 : nullptr;
    if (ch >= 0 && ch < static_cast<int>(p.tracks.size())) return &p.tracks[static_cast<size_t>(ch)].mute;
    return nullptr;
}

struct InstrumentPreset {
    int version = PRESET_FORMAT_VERSION;
    Instrument instrument;
    std::optional<std::vector<TableRow>> tableRows;
};

// A table worth putting in a .pti: any row that transposes, sets a volume or runs an FX in any slot.
inline bool table_rows_have_content(const std::vector<TableRow>& rows) {
    for (const TableRow& r : rows) {
        if (r.transpose != 0 || r.volume != -1) return true;
        for (const FxSlot& f : r.fx) if (f.type != 0x00) return true;
    }
    return false;
}

// A fresh default Project.
inline Project make_default_project() {
    Project p;
    p.eqPresets.reserve(POOL_EQPRESETS);
    for (int i = 0; i < POOL_EQPRESETS; ++i) p.eqPresets.emplace_back(i);
    p.phrases.reserve(POOL_PHRASES);
    for (int i = 0; i < POOL_PHRASES; ++i) p.phrases.emplace_back(i);
    p.chains.reserve(POOL_CHAINS);
    for (int i = 0; i < POOL_CHAINS; ++i) p.chains.emplace_back(i);
    p.tracks.reserve(POOL_TRACKS);
    for (int i = 0; i < POOL_TRACKS; ++i) p.tracks.emplace_back(i);
    p.instruments.reserve(POOL_INSTRUMENTS);
    for (int i = 0; i < POOL_INSTRUMENTS; ++i) p.instruments.emplace_back(i);
    p.tables.reserve(POOL_TABLES);
    for (int i = 0; i < POOL_TABLES; ++i) p.tables.emplace_back(i);
    p.grooves.reserve(POOL_GROOVES);
    for (int i = 0; i < POOL_GROOVES; ++i) p.grooves.emplace_back(i);
    p.scales.reserve(POOL_SCALES);
    for (int i = 0; i < POOL_SCALES; ++i) p.scales.emplace_back(i);
    return p;
}

}  // namespace songcore

#endif  // POCKETTRACKER_SONGCORE_MODEL_H
