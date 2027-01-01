#pragma once

// Every help topic, and the cursor → topic lookup (`help_topic.cpp`); the text is `help_text.h`.
// A cell table names its cell's topic here, so the lookup asks the table instead of restating it.

namespace pt::ui {

// ⚠️ Append only — the value indexes HELP_ENTRIES.
enum class HelpTopic {
    NONE = 0,

    // One per screen — the fallback for a cell with no entry of its own.
    SCREEN_SONG,
    SCREEN_CHAIN,
    SCREEN_PHRASE,
    SCREEN_INSTRUMENT,
    SCREEN_TABLE,
    SCREEN_PROJECT,
    SCREEN_GROOVE,
    SCREEN_SCALE,
    SCREEN_MODS,
    SCREEN_INST_POOL,
    SCREEN_MIXER,
    SCREEN_EFFECTS,
    SCREEN_FILE_BROWSER,
    SCREEN_SETTINGS,
    SCREEN_SAMPLE_EDITOR,
    SCREEN_MIDI,
    SCREEN_MIDI_MAP,
    SCREEN_MIDI_FEEL,

    // SONG
    SONG_CELL,

    // CHAIN
    CHAIN_PHRASE,
    CHAIN_TRANSPOSE,

    // PHRASE
    PHRASE_NOTE,
    PHRASE_VOLUME,
    PHRASE_INSTRUMENT,
    PHRASE_FX_TYPE,
    PHRASE_FX_VALUE,

    // TABLE
    TABLE_TRANSPOSE,
    TABLE_VOLUME,
    TABLE_FX_TYPE,
    TABLE_FX_VALUE,

    // INSTRUMENT — on every type
    INST_TYPE,
    INST_SOURCE_LOAD,
    INST_SOURCE_EDIT,
    INST_NAME,
    INST_ROOT,
    INST_DETUNE,
    INST_TIC,
    INST_VOLUME,
    INST_PAN,
    INST_PRESET_SAVE,
    INST_PRESET_LOAD,
    INST_DRIVE,
    INST_FILTER,
    INST_CRUSH,
    INST_FILTER_FREQ,
    INST_DOWNSAMPLE,
    INST_FILTER_RES,
    INST_REVERB_SEND,
    INST_DELAY_SEND,
    INST_EQ,

    // INSTRUMENT — sampler only
    INST_SLICE,
    INST_LOOP_MODE,
    INST_SAMPLE_START,
    INST_LOOP_START,
    INST_SAMPLE_END,
    INST_LOOP_END,
    INST_REVERSE,

    // INSTRUMENT — SoundFont only
    INST_PATCH,

    // INSTRUMENT — external MIDI only
    INST_MIDI_CHANNEL,
    INST_MIDI_BANK,
    INST_MIDI_PROGRAM,
    INST_MIDI_LENGTH,
    INST_MIDI_CC_NUMBER,
    INST_MIDI_CC_VALUE,

    // Appended, never inserted — HELP_ENTRIES is indexed by these values.
    INST_TRANSPOSE,

    // PROJECT
    PROJECT_TEMPO,
    PROJECT_TRANSPOSE,
    PROJECT_NAME,
    PROJECT_SAVE,
    PROJECT_LOAD,
    PROJECT_NEW,
    PROJECT_EXPORT_MIX,
    PROJECT_EXPORT_STEMS,
    PROJECT_COMPACT_SEQ,
    PROJECT_COMPACT_INST,
    PROJECT_SYSTEM,
    PROJECT_FEEL,
    PROJECT_HUMANISE,
    PROJECT_MIDI,
    PROJECT_EXIT,

    // GROOVE — one editable column, so one entry
    GROOVE_TIC,

    // SCALE
    SCALE_NAME,
    SCALE_SAVE,
    SCALE_LOAD,
    SCALE_KEY,
    SCALE_DEGREE,

    // MODS — the row's meaning follows the slot's TYPE, so these are named after the parameter
    MOD_TYPE,
    MOD_DEST,
    MOD_AMOUNT,
    MOD_ATTACK,
    MOD_HOLD,
    MOD_DECAY,
    MOD_SUSTAIN,
    MOD_RELEASE,
    MOD_OSC,
    MOD_TRIG,
    MOD_FREQ,

    // INST.POOL — its value columns reuse the INST_* entries
    POOL_SLOT,

    // MIXER
    MIXER_TRACK_VOL,
    MIXER_MASTER_VOL,
    MIXER_REVERB_RETURN,
    MIXER_DELAY_RETURN,
    MIXER_MASTER_EQ,
    MIXER_MASTER_FX,
    MIXER_LIMITER,

    // EFFECTS
    FX_MASTER_TYPE,
    FX_REVERB_SIZE,
    FX_REVERB_DAMP,
    FX_REVERB_EQ,
    FX_DELAY_TIME,
    FX_DELAY_FEEDBACK,
    FX_DELAY_TO_REVERB,
    FX_DELAY_EQ,

    // SETTINGS
    SET_LAYOUT,
    SET_SKIN,
    SET_SCALING,
    SET_OVERLAY,
    SET_OVERLAY_STRENGTH,
    SET_BTN_SOUND,
    SET_BTN_SOUND_VOL,
    SET_BTN_VIBRO,
    SET_BTN_VIBRO_POW,
    SET_ABXY,
    SET_KB_INSERT,
    SET_CURSOR,
    SET_NAV,
    SET_FOLDER,
    SET_NOTE_PREVIEW,
    SET_VISUALIZER,
    SET_THEME,
    SET_TEMPLATE_SAVE,
    SET_TEMPLATE_CLEAR,
    SET_RESUME,
    SET_TRACE,

    // MIDI
    MIDI_OUTPUT,
    MIDI_INPUT,
    MIDI_OFFSET,
    MIDI_SYNC,
    MIDI_PROG_CHG,
    MIDI_KEYS,
    MIDI_PANIC,
    MIDI_TEST,
    MIDI_CTL_CH,
    MIDI_MAPPING,

    // MIDI MAPPING — one topic per column of a mapping row, plus the row that adds one
    MAP_CC,
    MAP_MIN,
    MAP_MAX,
    MAP_DEST,
    MAP_SCOPE,
    MAP_ADD,

    // MIDI FEEL — the settings, a socket, and the three cells of a patched box
    FEEL_ON,
    FEEL_RUNNING,
    FEEL_SEED,
    FEEL_JITTER,
    FEEL_THRU,
    FEEL_OUTPUT,
    FEEL_CABLE,
    FEEL_INSTRUMENT,
    FEEL_RESPONSE,
    FEEL_ADD,

    // ── The two in-place overlays (not a `ScreenType`, so their screen topics sit here) ──────────
    SCREEN_EQ,
    EQ_TYPE,
    EQ_FREQ,
    EQ_GAIN,
    EQ_Q,

    SCREEN_THEME,
    THEME_NAME,
    THEME_SAVE,
    THEME_LOAD,
    THEME_SCHEME,
    THEME_ROLL,
    THEME_BACKGROUND,
    THEME_ROW_4TH,
    THEME_ROW_CURSOR,
    THEME_ROW_SELECT,
    THEME_TXT_TITLE,
    THEME_TXT_PARAM,
    THEME_TXT_VALUE,
    THEME_TXT_EMPTY,
    THEME_TXT_PLAY,
    THEME_VIZ_BG,
    THEME_VIZ_LINE,
    THEME_VIZ_WAVE,
    THEME_MTR_BG,
    THEME_MTR_LOW,
    THEME_MTR_MID,
    THEME_MTR_HIGH,
    THEME_EQ_FILL,
    THEME_EQ_BORDER,
    THEME_EQ_TXT,
    THEME_EQ_BG,

    // ── The sample editor — the one full-screen module with help (its waveform panel is the strip) ──
    SE_ZOOM,
    SE_SOURCE,
    SE_RATE,
    SE_PITCH,
    SE_DURATION,
    SE_SNAP,   // no cell; the slot stays because the value indexes HELP_ENTRIES
    SE_SEL_START,
    SE_SEL_END,
    SE_SLICE_METHOD,
    SE_SLICE_SENS,
    SE_SLICE_BY,
    SE_SLICE_INDEX,
    SE_SLICE_POS,
    SE_OP_CROP,
    SE_OP_COPY,
    SE_OP_CUT,
    SE_OP_DUPL,
    SE_OP_PASTE,
    SE_OP_DEL,
    SE_OP_NORM,
    SE_OP_FADE_IN,
    SE_OP_FADE_OUT,
    SE_OP_SILENCE,
    SE_OP_REVERSE,
    SE_OP_UNDO,
    SE_FX_TYPE,
    SE_FX_VALUE,
    SE_FX_APPLY,
    SE_NAME,
    SE_LOAD,
    SE_SAVE,
    SE_OVERWRITE,
    SE_CHOP,

    // ── Appended, because the value indexes HELP_ENTRIES ──────────────────────────────────────────
    SET_METRONOME,
    SET_METRONOME_VOL,
    PROJECT_TAP,
    FX_DELAY_TYPE,
    FX_DELAY_TONE,
    FX_DELAY_WOBBLE,
    FX_DELAY_PONG,
    FX_REVERB_TYPE,
    FX_REVERB_PRE,
    FX_REVERB_WIDE,
    FX_REVERB_MOD,
    FX_REVERB_DECAY,
    SE_BIT,
    FX_REVERB_ALGO,
    SET_HELP,   // no cell (the HELP row is retired); the slot stays because the value indexes HELP_ENTRIES
    GROOVE_NAME,
    GROOVE_SAVE,
    GROOVE_LOAD,
    GROOVE_QNT,
    GROOVE_SWG,

    MIDI_VELOCITY,
    SET_AUDIO_OUT,
    GROOVE_PPQ,
    FX_REVERB_SAVE,
    FX_REVERB_LOAD,
    FX_DELAY_SAVE,
    FX_DELAY_LOAD,
    SE_STRETCH_BPM,
    SE_STRETCH_PITCH,
    SE_STRETCH_GRAIN,
    SE_STRETCH_PREVIEW,
    SE_STRETCH_APPLY,
    INST_MIDI_BEND,
    MIDI_SYNC_IN,
    PROJECT_COLLECT,
    SET_ONE_HAND,
    SET_ONE_HAND_HOLD,
    INST_MACRO_MODEL,
    INST_MACRO_TIMBRE,
    INST_MACRO_COLOR,
    MOD_POLARITY,
    MOD_CURVE,
    MOD_TRK_AMOUNT,
    SET_FONT,
    SET_FONT_CASE,
    INST_FM_MODE,
    INST_FM_ALGO,
    INST_FM_PATCH,
    INST_FM_BRIGHT,
    INST_FM_ENV,
    THEME_TONE,
    THEME_MTR_BORDER,

    // The optional buses: appended.
    MIXER_BUS_RETURN,
    MIXER_BUS_ADD,
    FX_BUS_SEND,
    FX_BUS_INST_SEND,
    FX_BUS_REMOVE,

    // The virtual-analog engines: appended.
    INST_VA_PRESET,
    INST_VA_PARAM,
    FX_BUS_FILTER,
    FX_BUS_COMP,
    FX_BUS_CHORUS,
    FX_BUS_FLANGER,
    FX_BUS_PREAMP,
    FX_BUS_MVERB,

    // The synth drawing's SETTINGS row: appended.
    SET_SYNTH_ART,
    // ARP, the arpeggio generator: appended.
    SCREEN_ARP,
    ARP_NOTE,
    ARP_VOLUME,
    ARP_INSTRUMENT,
    ARP_MODE,
    ARP_TYPE,
    ARP_RHYTHM,
    ARP_SHUFFLE,
    ARP_SWING,
    ARP_SHUFFLE_RES,
    ARP_OCT,
    ARP_OCTAVES,
    ARP_TRANSPOSE,
    ARP_DURATION,
    ARP_GATE,
    ARP_RATE,
    ARP_SYNC,
    ARP_VELOCITY,
    ARP_VEL_MODE,
    ARP_CHANCE,
    ARP_SEED,
    ARP_START,
    ARP_WRITE,
    SET_ARP,

    // INSTRUMENT's way into the rack, the rack's screen and each of its controls (ui/modules/rack.h): appended.
    INST_RACK, SCREEN_RACK, RACK_ACID_WAVE, RACK_TUNE, RACK_CUTOFF, RACK_RESO, RACK_ACID_ENVMOD,
    RACK_ACID_DECAY, RACK_ACID_ACCENT, RACK_ACID_SLIDE, RACK_ACID_DIST, RACK_LFO_RATE,
    RACK_LFO_DELAY, RACK_LFO_PITCH, RACK_POLY_PWM, RACK_POLY_PULSE, RACK_POLY_SAW, RACK_POLY_SUB,
    RACK_NOISE, RACK_POLY_HPF, RACK_POLY_ENV, RACK_POLY_LFOVCF, RACK_KYBD, RACK_VCA, RACK_ATTACK,
    RACK_DECAY, RACK_SUSTAIN, RACK_RELEASE, RACK_MONO_WAVE, RACK_MONO_MOD, RACK_MONO_PWM,
    RACK_MONO_PW, RACK_MONO_PULSE, RACK_MONO_SAW, RACK_MONO_SUB, RACK_MONO_SUBTYPE, RACK_MONO_ENV,
    RACK_MONO_TRIG, RACK_MONO_PORTA, RACK_HV_DCOENV, RACK_HV_INV, RACK_HV_PW, RACK_HV_PWM,
    RACK_HV_PULSE, RACK_HV_SAW, RACK_HV_SUB, RACK_HV_SUBLEVEL, RACK_HV_NOISE, RACK_HV_HPF,
    RACK_HV_VCFENV, RACK_HV_T1, RACK_HV_L1, RACK_HV_T2, RACK_HV_L2, RACK_HV_T3, RACK_HV_L3,
    RACK_HV_T4,
    SET_GET_ROW,   // appended
    FILE_GET,      // the sample browser's GET row
    // BOOM, the drum machine: appended.
    SCREEN_BOOM,
    BOOM_NAME,
    BOOM_LEVEL,
    BOOM_KNOB,
    BOOM_SWITCH,
    BOOM_STEP,
    BOOM_ACCENT,
    BOOM_ACCENT_STEP,
    INST_BOOM_PANEL,
    // TABLETOP (native/tabletop/): PROJECT's row, the drum machine's screen and its rows. Appended.
    PROJECT_TABLETOP,
    SCREEN_TT_DRUM,
    TT_DRUM_PAD,
    TT_DRUM_STEP,
    TT_PATTERN,
    TT_LENGTH,
    SCREEN_TT_SYNTH,
    TT_NOTE_STEP,
    TT_ACCENT,
    TT_SLIDE,
    TT_KNOB,
    SCREEN_TT_DESK,
    TT_DESK_KNOB,
    TT_DESK_MUTE,
    TT_DESK_FADER,
    // The table and the shelf.
    SCREEN_TT_TABLE,
    TT_TABLE_DEVICE,
    TT_TABLE_MIXER,
    TT_TABLE_ADD,
    SCREEN_TT_SHELF,
    // The cables: with a free hand, and holding one.
    SCREEN_TT_CABLES,
    TT_CABLE_HELD,
    SCREEN_TT_QUADKEY, SCREEN_TT_MINIKEY, TT_SEQ_PATTERN, TT_SEQ_LENGTH, TT_SEQ_PART, TT_SEQ_KNOB, TT_SEQ_STEP,
    TT_MINI_TYPE, TT_ARP_KNOB, TT_MINI_KEY, TT_ARP_KEY, TT_ARP_WRITE, TT_TABLE_SEQ, SCREEN_TT_MIDI, TT_MIDI_HELD,
    TT_SEQ_NO_CABLE, TT_MINI_NO_CABLE, TT_MIDI_NONE,
    // LIVE 4: its place on the table, its controls and its cables.
    TT_TABLE_LIVE, SCREEN_TT_LIVE, TT_LIVE_FILTER, TT_LIVE_REV, TT_LIVE_FADER, TT_LIVE_MUTE, TT_LIVE_TYPE,
    TT_LIVE_DEPTH, TT_LIVE_ECHO, TT_LIVE_MASTER, SCREEN_TT_LIVE_CABLES, TT_LIVE_CABLE_HELD,
    // CRATE, the pad sampler.
    SCREEN_TT_CRATE, TT_CRATE_PAD, TT_CRATE_STEP, TT_CRATE_ACCENT, TT_CRATE_TUNE, TT_CRATE_KNOB, TT_CRATE_SAMPLE,
    // The REC button of a device's panel.
    TT_REC,
    // The rack of effect boxes, and one box.
    SCREEN_TT_RACK, TT_RACK_BOX, TT_RACK_FIXED, TT_RACK_EMPTY, SCREEN_TT_BOX, TT_BOX_KNOB, TT_BOX_SEND,
    // ORBIT, the ring sequencer.
    SCREEN_TT_ORBIT, TT_ORBIT_VOICE, TT_ORBIT_KNOB, TT_ORBIT_NO_CABLE,
    // KNOB ROW. With no cable it shows MINIKEY's entry.
    SCREEN_TT_KNOBROW, TT_KNOBROW_STEP,
    // The mixers' TRIM, EQ and FILT knobs.
    TT_DESK_TRIM, TT_DESK_EQ, TT_DESK_FILTER, TT_LIVE_TRIM, TT_LIVE_EQ, TT_DESK_NO_KNOB, TT_LIVE_NO_KNOB,
    // The mixers' PRE / POST switch.
    TT_DESK_SEND, TT_LIVE_SEND,
    // The CHORD control of a step, on a panel and on a sequencer.
    TT_CHORD, TT_SEQ_CHORD,
    // A panel's macro knob, and its screen: the knob, a knob it moves, FROM or TO, and ADD.
    TT_MACRO, TT_MACRO_TURN, TT_MACRO_KNOB, TT_MACRO_RANGE, TT_MACRO_ADD,

    // PARAM, the panel on one of its steps, the panel's transport and FIN on a panel that has TUNE: appended.
    SCREEN_PARAM, SCREEN_STEP, RACK_PLAY, RACK_STOP, RACK_REC, RACK_LOOP, RACK_UNDO, RACK_REDO,
    RACK_UNDO_TAKE, RACK_REDO_TAKE, FX_ON_PANEL,
    FX_BUS_BBD,
    SET_PERF_LOG, SET_LOAD_VIEW,   // appended
    // The tape (PROJECT, and TAPE on either mixer): appended.
    PROJECT_EXPORT_TAPE, TT_DESK_TAPE, TT_LIVE_TAPE,
    TT_DRUM_ACCENT, TT_DRUM_ACCENT_STEP, TT_DRUM_ACCENT_LEVEL, TT_DRUM_LEVEL, TT_DRUM_TONE, TT_DRUM_SWITCH,
    // SWING on the PATTERN row, on every device and sequencer.
    TT_SWING,
    SET_UNIT_AGE, SET_UNIT_BATTERY,   // SETTINGS, the user's own synths: appended
    TT_CLICK,
    // DRIVE: a mixer channel, MIX and a box: appended.
    TT_DESK_DRIVE, TT_LIVE_DRIVE, TT_DESK_MIX_DRIVE, TT_LIVE_MIX_DRIVE, TT_BOX_DRIVE,
    TT_PATCH, TT_CRATE_KIT,   // POLY's PATCH and CRATE's KIT: appended
    TT_RESET,                 // a device panel's RESET
    // The mixers' page of the returns, and the MIX strip: appended.
    SCREEN_TT_RETURNS, TT_STRIP_DRIVE, TT_STRIP_EQ, TT_STRIP_SEND, TT_STRIP_PAN, TT_STRIP_FILTER, TT_STRIP_FADER,
    TT_STRIP_POST, TT_STRIP_MUTE, TT_STRIP_MIX_FADER, TT_STRIP_NONE,
    // The insert jacks, their boxes (in INSERT_TYPES order), and the input EQ of REV and DEL: appended.
    TT_JACK_EMPTY, TT_JACK_BOX, TT_SHELF_INSERT,
    TT_INS_COMP, TT_INS_LIMIT, TT_INS_CRUSH, TT_INS_DIST, TT_INS_OTT, TT_INS_DUST, TT_BOX_EQ,
    SET_BUFFER,
    SET_PLAY_FROM,
    TT_SHELF_BOXES,   // the shelf's BOXES tab
    SET_BUILD,   // SETTINGS: appended
    // A synth's knob automation: the OVERDUB switch, the length box, the AUTO row and a step being set.
    TT_OVERDUB, TT_LANE_LEN, TT_AUTO, TT_AUTO_EDIT,
    TT_BOX_DEFEAT,   // MVERB I's button
    COUNT
};

struct AppState;

// What the cursor is on, overlays first. Never NONE: a cell with no entry falls back to its screen.
HelpTopic help_topic(const AppState& s);

// The screen it is on — the in-place editors count as screens. Its entry lists the screen's gestures.
HelpTopic help_screen(const AppState& s);

}  // namespace pt::ui
