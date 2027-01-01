#include "ui/help_topic.h"

#include "tabletop/front.h"
#include "ui/modules/rack.h"

#include <cstddef>

#include "tabletop/crate.h"
#include "ui/app_state.h"
#include "ui/effects_row_layout.h"
#include "ui/fx_columns.h"
#include "ui/instrument_row_layout.h"
#include "ui/mixer_cell_layout.h"
#include "ui/modules/file_browser.h"
#include "ui/modules/groove_editor.h"
#include "ui/modules/midi_feel_editor.h"
#include "ui/modules/midi_map_editor.h"
#include "ui/modules/modulation.h"
#include "ui/modules/sample_editor.h"
#include "ui/modules/scale_editor.h"
#include "ui/modules/theme_editor.h"
#include "ui/modules/arp_editor.h"
#include "ui/screen.h"
#include "ui/settings_row_layout.h"

namespace pt::ui {

namespace {

// The screen-level fallback.
HelpTopic help_screen_topic(ScreenType screen) {
    switch (screen) {
        case ScreenType::SONG:          return HelpTopic::SCREEN_SONG;
        case ScreenType::CHAIN:         return HelpTopic::SCREEN_CHAIN;
        case ScreenType::PHRASE:        return HelpTopic::SCREEN_PHRASE;
        case ScreenType::INSTRUMENT:    return HelpTopic::SCREEN_INSTRUMENT;
        case ScreenType::TABLE:         return HelpTopic::SCREEN_TABLE;
        case ScreenType::PROJECT:       return HelpTopic::SCREEN_PROJECT;
        case ScreenType::GROOVE:        return HelpTopic::SCREEN_GROOVE;
        case ScreenType::SCALE:         return HelpTopic::SCREEN_SCALE;
        case ScreenType::MODS:          return HelpTopic::SCREEN_MODS;
        case ScreenType::INST_POOL:     return HelpTopic::SCREEN_INST_POOL;
        case ScreenType::MIXER:         return HelpTopic::SCREEN_MIXER;
        case ScreenType::EFFECTS:       return HelpTopic::SCREEN_EFFECTS;
        case ScreenType::FILE_BROWSER:  return HelpTopic::SCREEN_FILE_BROWSER;
        case ScreenType::RACK:          return HelpTopic::SCREEN_RACK;
        case ScreenType::SETTINGS:      return HelpTopic::SCREEN_SETTINGS;
        case ScreenType::SAMPLE_EDITOR: return HelpTopic::SCREEN_SAMPLE_EDITOR;
        case ScreenType::MIDI:          return HelpTopic::SCREEN_MIDI;
        case ScreenType::MIDI_MAP:      return HelpTopic::SCREEN_MIDI_MAP;
        case ScreenType::PARAM:         return HelpTopic::SCREEN_PARAM;
        case ScreenType::MIDI_FEEL:     return HelpTopic::SCREEN_MIDI_FEEL;
        case ScreenType::BOOM:          return HelpTopic::SCREEN_BOOM;
    }
    return HelpTopic::NONE;
}

// PHRASE: note, volume, instrument, then the commands (column 0, the step number, is unreachable).
HelpTopic phrase_cell_topic(int column) {
    if (fx_slot_of_column(column, PHRASE_FX_COLUMN) != 0)
        return is_fx_type_column(column, PHRASE_FX_COLUMN) ? HelpTopic::PHRASE_FX_TYPE
                                                           : HelpTopic::PHRASE_FX_VALUE;
    switch (column) {
        case 1:  return HelpTopic::PHRASE_NOTE;
        case 2:  return HelpTopic::PHRASE_VOLUME;
        case 3:  return HelpTopic::PHRASE_INSTRUMENT;
        default: return HelpTopic::NONE;
    }
}

// BOOM's panel: the accent row, a drum's name and knobs, the steps.
HelpTopic drum_cell_topic(const DrumPanelCursor& c) {
    const bool step = c.column >= DRUM_COL_STEP;
    if (c.row == 0) {
        if (step) return HelpTopic::BOOM_ACCENT_STEP;
        return c.column == DRUM_COL_LEVEL ? HelpTopic::BOOM_ACCENT : HelpTopic::NONE;
    }
    if (step) return HelpTopic::BOOM_STEP;
    if (c.column == DRUM_COL_NAME) return HelpTopic::BOOM_NAME;
    int k = 0;
    switch (drum_knob_at(c.row - 1, c.column, k)) {
        case DrumKnob::LEVEL:  return HelpTopic::BOOM_LEVEL;
        case DrumKnob::TONE:   return HelpTopic::BOOM_KNOB;
        case DrumKnob::SWITCH: return HelpTopic::BOOM_SWITCH;
        case DrumKnob::NONE:   break;
    }
    return HelpTopic::NONE;
}

// TABLE: transpose, volume, then the commands — no instrument cell.
HelpTopic table_cell_topic(int column) {
    if (fx_slot_of_column(column, TABLE_FX_COLUMN) != 0)
        return is_fx_type_column(column, TABLE_FX_COLUMN) ? HelpTopic::TABLE_FX_TYPE
                                                          : HelpTopic::TABLE_FX_VALUE;
    switch (column) {
        case 1:  return HelpTopic::TABLE_TRANSPOSE;
        case 2:  return HelpTopic::TABLE_VOLUME;
        default: return HelpTopic::NONE;
    }
}

// ARP's rows; the two models name some differently.
HelpTopic arp_topic(ArpRow row, songcore::ArpModel model) {
    const bool jd = model == songcore::ArpModel::JD08;
    switch (row) {
        case ArpRow::NOTES1:
        case ArpRow::NOTES2:      return HelpTopic::ARP_NOTE;
        case ArpRow::VEL1:
        case ArpRow::VEL2:        return HelpTopic::ARP_VOLUME;
        case ArpRow::INSTRUMENT:  return HelpTopic::ARP_INSTRUMENT;
        case ArpRow::TYPE:        return jd ? HelpTopic::ARP_MODE : HelpTopic::ARP_TYPE;
        case ArpRow::RHYTHM:      return HelpTopic::ARP_RHYTHM;
        case ArpRow::SHUFFLE:     return jd ? HelpTopic::ARP_SHUFFLE : HelpTopic::ARP_SWING;
        case ArpRow::SHUFFLE_RES: return HelpTopic::ARP_SHUFFLE_RES;
        case ArpRow::OCTAVE:      return jd ? HelpTopic::ARP_OCT : HelpTopic::ARP_OCTAVES;
        case ArpRow::TRANSPOSE:   return HelpTopic::ARP_TRANSPOSE;
        case ArpRow::GATE:        return jd ? HelpTopic::ARP_DURATION : HelpTopic::ARP_GATE;
        case ArpRow::RATE:        return jd ? HelpTopic::ARP_RATE : HelpTopic::ARP_SYNC;
        case ArpRow::VELOCITY:    return jd ? HelpTopic::ARP_VELOCITY : HelpTopic::ARP_VEL_MODE;
        case ArpRow::CHANCE:      return HelpTopic::ARP_CHANCE;
        case ArpRow::SEED:        return HelpTopic::ARP_SEED;
        case ArpRow::START:       return HelpTopic::ARP_START;
        case ArpRow::WRITE:       return HelpTopic::ARP_WRITE;
        case ArpRow::COUNT:       break;
    }
    return HelpTopic::SCREEN_ARP;
}

// INSTRUMENT, every type: the cell the type's table puts at (row, column).
HelpTopic instrument_topic(songcore::InstrumentType type, int row, int column) {
    using Cell = InstrumentCell;
    switch (instrument_cell_at(type, row, column)) {
        case Cell::NONE:         return HelpTopic::NONE;
        case Cell::TYPE:         return HelpTopic::INST_TYPE;
        case Cell::SOURCE_LOAD:  return HelpTopic::INST_SOURCE_LOAD;
        case Cell::SOURCE_EDIT:
            return type == songcore::InstrumentType::BOOM ? HelpTopic::INST_BOOM_PANEL : HelpTopic::INST_SOURCE_EDIT;
        case Cell::NAME:         return HelpTopic::INST_NAME;
        case Cell::PRESET_SAVE:  return HelpTopic::INST_PRESET_SAVE;
        case Cell::PRESET_LOAD:  return HelpTopic::INST_PRESET_LOAD;
        case Cell::VOL:          return HelpTopic::INST_VOLUME;
        case Cell::PAN:          return HelpTopic::INST_PAN;
        case Cell::TSP:          return HelpTopic::INST_TRANSPOSE;
        case Cell::TIC:          return HelpTopic::INST_TIC;
        case Cell::ROOT:         return HelpTopic::INST_ROOT;
        case Cell::DETUNE:       return HelpTopic::INST_DETUNE;
        case Cell::DRIVE:        return HelpTopic::INST_DRIVE;
        case Cell::FILTER:       return HelpTopic::INST_FILTER;
        case Cell::CRUSH:        return HelpTopic::INST_CRUSH;
        case Cell::FREQ:         return HelpTopic::INST_FILTER_FREQ;
        case Cell::DOWNSAMPLE:   return HelpTopic::INST_DOWNSAMPLE;
        case Cell::RES:          return HelpTopic::INST_FILTER_RES;
        case Cell::REV:          return HelpTopic::INST_REVERB_SEND;
        case Cell::DEL:          return HelpTopic::INST_DELAY_SEND;
        case Cell::EQ:           return HelpTopic::INST_EQ;
        case Cell::PATCH:        return HelpTopic::INST_PATCH;
        case Cell::SLICE:        return HelpTopic::INST_SLICE;
        case Cell::LOOP:         return HelpTopic::INST_LOOP_MODE;
        case Cell::START:        return HelpTopic::INST_SAMPLE_START;
        case Cell::LOOP_START:   return HelpTopic::INST_LOOP_START;
        case Cell::END:          return HelpTopic::INST_SAMPLE_END;
        case Cell::LOOP_END:     return HelpTopic::INST_LOOP_END;
        case Cell::REVERSE:      return HelpTopic::INST_REVERSE;
        case Cell::MIDI_CHANNEL: return HelpTopic::INST_MIDI_CHANNEL;
        case Cell::MIDI_BANK:    return HelpTopic::INST_MIDI_BANK;
        case Cell::MIDI_PROGRAM: return HelpTopic::INST_MIDI_PROGRAM;
        case Cell::MIDI_LENGTH:  return HelpTopic::INST_MIDI_LENGTH;
        case Cell::CC_NUMBER:    return HelpTopic::INST_MIDI_CC_NUMBER;
        case Cell::CC_VALUE:     return HelpTopic::INST_MIDI_CC_VALUE;
        case Cell::MIDI_BEND:    return HelpTopic::INST_MIDI_BEND;
        case Cell::FM_MODE:      return HelpTopic::INST_FM_MODE;
        case Cell::FM_ALGO:      return HelpTopic::INST_FM_ALGO;
        case Cell::FM_PATCH:     return HelpTopic::INST_FM_PATCH;
        case Cell::FM_BRIGHT:    return HelpTopic::INST_FM_BRIGHT;
        case Cell::FM_ENV:       return HelpTopic::INST_FM_ENV;
        case Cell::MACRO_MODEL:  return HelpTopic::INST_MACRO_MODEL;
        case Cell::MACRO_TIMBRE: return HelpTopic::INST_MACRO_TIMBRE;
        case Cell::MACRO_COLOR:  return HelpTopic::INST_MACRO_COLOR;
        case Cell::VA_PRESET:    return HelpTopic::INST_VA_PRESET;
        case Cell::VA_PARAM:     return HelpTopic::INST_VA_PARAM;
        case Cell::RACK:         return HelpTopic::INST_RACK;
    }
    return HelpTopic::NONE;
}

// PROJECT: two values, a name, then rows of buttons, read by column in the draw order
// (`project_editor.cpp`).
HelpTopic project_cell_topic(int row, int column) {
    if (row < 0 || row >= PROJECT_ROW_COUNT) return HelpTopic::NONE;
    switch (static_cast<ProjectRow>(row)) {
        case ProjectRow::TEMPO:
            return column == 2 ? HelpTopic::PROJECT_TAP : HelpTopic::PROJECT_TEMPO;
        case ProjectRow::TRANSPOSE: return HelpTopic::PROJECT_TRANSPOSE;
        case ProjectRow::NAME:      return HelpTopic::PROJECT_NAME;
        case ProjectRow::PROJECT:
            return column == 1   ? HelpTopic::PROJECT_SAVE
                   : column == 2 ? HelpTopic::PROJECT_LOAD
                                 : HelpTopic::PROJECT_NEW;
        case ProjectRow::EXPORT:
            return column == 1   ? HelpTopic::PROJECT_EXPORT_MIX
                   : column == 2 ? HelpTopic::PROJECT_EXPORT_STEMS
                                 : HelpTopic::PROJECT_EXPORT_TAPE;
        case ProjectRow::COMPACT:
            return column == 1 ? HelpTopic::PROJECT_COMPACT_SEQ : HelpTopic::PROJECT_COMPACT_INST;
        case ProjectRow::SYSTEM:    return HelpTopic::PROJECT_SYSTEM;
        case ProjectRow::FEEL:      return HelpTopic::PROJECT_FEEL;
        case ProjectRow::TABLETOP:  return HelpTopic::PROJECT_TABLETOP;
        case ProjectRow::HUMANISE:  return HelpTopic::PROJECT_HUMANISE;
        case ProjectRow::MIDI:      return HelpTopic::PROJECT_MIDI;
        case ProjectRow::EXIT:      return HelpTopic::PROJECT_EXIT;
        case ProjectRow::COLLECT:   return HelpTopic::PROJECT_COLLECT;
    }
    return HelpTopic::NONE;
}

// GROOVE: the tick column, and the panel beside it.
HelpTopic groove_cell_topic(int column, int panel_row, int panel_column) {
    if (column != GROOVE_COL_PANEL) return HelpTopic::GROOVE_TIC;
    switch (panel_row) {
        case GROOVE_PANEL_NAME: return HelpTopic::GROOVE_NAME;
        case GROOVE_PANEL_FILE:
            return panel_column == 0 ? HelpTopic::GROOVE_SAVE : HelpTopic::GROOVE_LOAD;
        case GROOVE_PANEL_QNT:  return HelpTopic::GROOVE_QNT;
        case GROOVE_PANEL_SWG:  return HelpTopic::GROOVE_SWG;
        case GROOVE_PANEL_PPQ:  return HelpTopic::GROOVE_PPQ;
        default:                return HelpTopic::NONE;
    }
}

// SCALE: the NAME row has three cells; the rows below are degrees.
HelpTopic scale_cell_topic(int row, int column) {
    if (row == SCALE_NAME_ROW) {
        if (column == SCALE_NAME_COL_SAVE) return HelpTopic::SCALE_SAVE;
        if (column == SCALE_NAME_COL_LOAD) return HelpTopic::SCALE_LOAD;
        return HelpTopic::SCALE_NAME;
    }
    if (row == SCALE_KEY_ROW) return HelpTopic::SCALE_KEY;
    return (scale_row_degree(row) >= 0) ? HelpTopic::SCALE_DEGREE : HelpTopic::NONE;
}

// MODS: a row's meaning follows the slot's type (`mod_rows`).
HelpTopic mod_cell_topic(songcore::ModType type, int row) {
    if (row < 0 || row >= static_cast<int>(mod_rows(type).size())) return HelpTopic::NONE;
    switch (mod_row_at(type, row)) {
        case ModRow::TYPE: return HelpTopic::MOD_TYPE;
        case ModRow::DEST: return HelpTopic::MOD_DEST;
        case ModRow::AMT:
            return type == songcore::ModType::TRACKING ? HelpTopic::MOD_TRK_AMOUNT : HelpTopic::MOD_AMOUNT;
        case ModRow::ATK:  return HelpTopic::MOD_ATTACK;
        case ModRow::HOLD: return HelpTopic::MOD_HOLD;
        case ModRow::DEC:  return HelpTopic::MOD_DECAY;
        case ModRow::SUS:  return HelpTopic::MOD_SUSTAIN;
        case ModRow::REL:  return HelpTopic::MOD_RELEASE;
        case ModRow::CRV:  return HelpTopic::MOD_CURVE;
        case ModRow::OSC:  return HelpTopic::MOD_OSC;
        case ModRow::TRIG: return HelpTopic::MOD_TRIG;
        case ModRow::FREQ: return HelpTopic::MOD_FREQ;
        case ModRow::POL:  return HelpTopic::MOD_POLARITY;
    }
    return HelpTopic::NONE;
}

// INST.POOL: the value columns are the instrument's own fields and take INSTRUMENT's entries; only the
// name column has text of its own.
HelpTopic pool_cell_topic(int column) {
    switch (column) {
        case 1:  return HelpTopic::INST_VOLUME;
        case 2:  return HelpTopic::INST_REVERB_SEND;
        case 3:  return HelpTopic::INST_DELAY_SEND;
        case 4:  return HelpTopic::INST_EQ;
        default: return HelpTopic::POOL_SLOT;
    }
}

// MIXER: rows 2 and 3 exist only on the master strip (column 8).
HelpTopic mixer_cell_topic(int master_row, int column) {
    switch (mixer_cell_at(master_row, column)) {
        case MixerCell::TRACK_VOL:  return HelpTopic::MIXER_TRACK_VOL;
        case MixerCell::MASTER_VOL: return HelpTopic::MIXER_MASTER_VOL;
        case MixerCell::REV_WET:    return HelpTopic::MIXER_REVERB_RETURN;
        case MixerCell::DLY_WET:    return HelpTopic::MIXER_DELAY_RETURN;
        case MixerCell::MASTER_EQ:  return HelpTopic::MIXER_MASTER_EQ;
        case MixerCell::MASTER_FX:  return HelpTopic::MIXER_MASTER_FX;
        case MixerCell::LIMITER:    return HelpTopic::MIXER_LIMITER;
        case MixerCell::BUS_WET:    return HelpTopic::MIXER_BUS_RETURN;   // or `+`: see the caller
        case MixerCell::NONE:       break;
    }
    return HelpTopic::NONE;
}

// A cell of a bus type after DELAY reads its type's page.
HelpTopic bus_fx_topic(const songcore::Project& p, int row, HelpTopic otherwise) {
    if (!effects_is_bus_row(row) || effects_row_field(row) < EFFECTS_FIELD_FX) return otherwise;
    switch (p.fxSlots[static_cast<size_t>(effects_row_bus(row))].type) {
        case songcore::BUS_FILTER: return HelpTopic::FX_BUS_FILTER;
        case songcore::BUS_COMP: return HelpTopic::FX_BUS_COMP;
        case songcore::BUS_CHORUS: return HelpTopic::FX_BUS_CHORUS;
        case songcore::BUS_FLANGER: return HelpTopic::FX_BUS_FLANGER;
        case songcore::BUS_PREAMP: return HelpTopic::FX_BUS_PREAMP;
        case songcore::BUS_MVERB: return HelpTopic::FX_BUS_MVERB;
        case songcore::BUS_BBD: return HelpTopic::FX_BUS_BBD;
        default:                   return otherwise;
    }
}

// EFFECTS, and the send editor, which shows EFFECTS' own cells.
HelpTopic effects_cell_topic(int row) {
    // An optional bus's cell reads as REV's or DEL's own.
    if (effects_is_bus_row(row)) {
        const int field = effects_row_field(row);
        if (field >= EFFECTS_FIELD_FX) return HelpTopic::NONE;   // the caller knows the bus's type
        if (field == EFFECTS_FIELD_INST_SEND) return HelpTopic::FX_BUS_INST_SEND;
        if (field == EFFECTS_FIELD_REMOVE) return HelpTopic::FX_BUS_REMOVE;
        if (field >= EFFECTS_FIELD_SEND) return HelpTopic::FX_BUS_SEND;
        row = field;
    }
    if (row < 0 || row >= EFFECTS_ROW_COUNT) return HelpTopic::NONE;
    switch (static_cast<EffectsRow>(row)) {
        case EffectsRow::MASTER_TYPE: return HelpTopic::FX_MASTER_TYPE;
        case EffectsRow::REV_DECAY:   return HelpTopic::FX_REVERB_DECAY;
        case EffectsRow::REV_SIZE:    return HelpTopic::FX_REVERB_SIZE;
        case EffectsRow::REV_DAMP:    return HelpTopic::FX_REVERB_DAMP;
        case EffectsRow::REV_EQ:      return HelpTopic::FX_REVERB_EQ;
        case EffectsRow::DLY_TIME:    return HelpTopic::FX_DELAY_TIME;
        case EffectsRow::DLY_FDBK:    return HelpTopic::FX_DELAY_FEEDBACK;
        case EffectsRow::DLY_REV:     return HelpTopic::FX_DELAY_TO_REVERB;
        case EffectsRow::DLY_EQ:      return HelpTopic::FX_DELAY_EQ;
        case EffectsRow::DLY_TYPE:    return HelpTopic::FX_DELAY_TYPE;
        case EffectsRow::DLY_TONE:    return HelpTopic::FX_DELAY_TONE;
        case EffectsRow::DLY_WOBBLE:  return HelpTopic::FX_DELAY_WOBBLE;
        case EffectsRow::DLY_PONG:    return HelpTopic::FX_DELAY_PONG;
        case EffectsRow::REV_TYPE:    return HelpTopic::FX_REVERB_TYPE;
        case EffectsRow::REV_PRE:     return HelpTopic::FX_REVERB_PRE;
        case EffectsRow::REV_WIDE:    return HelpTopic::FX_REVERB_WIDE;
        case EffectsRow::REV_MOD:     return HelpTopic::FX_REVERB_MOD;
        case EffectsRow::REV_ALGO:    return HelpTopic::FX_REVERB_ALGO;
        case EffectsRow::REV_SAVE:    return HelpTopic::FX_REVERB_SAVE;
        case EffectsRow::REV_LOAD:    return HelpTopic::FX_REVERB_LOAD;
        case EffectsRow::DLY_SAVE:    return HelpTopic::FX_DELAY_SAVE;
        case EffectsRow::DLY_LOAD:    return HelpTopic::FX_DELAY_LOAD;
    }
    return HelpTopic::NONE;
}

// SETTINGS: column 2 is the row's second cell where it has one (the skin, STR, VOL, POW, TEMPLATE's
// second button, FONT's letter case).
HelpTopic settings_cell_topic(int row, int column) {
    if (row < 0 || row >= SETTINGS_ROW_COUNT) return HelpTopic::NONE;
    const bool second = (column == 2);
    switch (static_cast<SettingsRow>(row)) {
        case SettingsRow::LAYOUT:     return second ? HelpTopic::SET_SKIN : HelpTopic::SET_LAYOUT;
        case SettingsRow::SCALING:    return HelpTopic::SET_SCALING;
        case SettingsRow::OVERLAY:
            return second ? HelpTopic::SET_OVERLAY_STRENGTH : HelpTopic::SET_OVERLAY;
        case SettingsRow::BTN_SOUND:
            return second ? HelpTopic::SET_BTN_SOUND_VOL : HelpTopic::SET_BTN_SOUND;
        case SettingsRow::BTN_VIBRO:
            return second ? HelpTopic::SET_BTN_VIBRO_POW : HelpTopic::SET_BTN_VIBRO;
        case SettingsRow::ABXY:       return HelpTopic::SET_ABXY;
        case SettingsRow::AUDIO_OUT:  return HelpTopic::SET_AUDIO_OUT;
        case SettingsRow::BUFFER:     return HelpTopic::SET_BUFFER;
        case SettingsRow::PLAY_FROM:  return HelpTopic::SET_PLAY_FROM;
        case SettingsRow::METRONOME:
            return second ? HelpTopic::SET_METRONOME_VOL : HelpTopic::SET_METRONOME;
        case SettingsRow::KB_INSERT:  return HelpTopic::SET_KB_INSERT;
        case SettingsRow::CURSOR:     return HelpTopic::SET_CURSOR;
        case SettingsRow::NAV:        return HelpTopic::SET_NAV;
        case SettingsRow::ONE_HAND:
            return second ? HelpTopic::SET_ONE_HAND_HOLD : HelpTopic::SET_ONE_HAND;
        case SettingsRow::FOLDER:     return HelpTopic::SET_FOLDER;
        case SettingsRow::GET_ROW:    return HelpTopic::SET_GET_ROW;
        case SettingsRow::NOTE_PREV:  return HelpTopic::SET_NOTE_PREVIEW;
        case SettingsRow::ARP:        return HelpTopic::SET_ARP;
        case SettingsRow::VISUALIZER: return HelpTopic::SET_VISUALIZER;
        case SettingsRow::FONT:       return second ? HelpTopic::SET_FONT_CASE : HelpTopic::SET_FONT;
        case SettingsRow::THEME:      return HelpTopic::SET_THEME;
        case SettingsRow::SYNTH_ART:  return HelpTopic::SET_SYNTH_ART;
        case SettingsRow::TEMPLATE:
            return second ? HelpTopic::SET_TEMPLATE_CLEAR : HelpTopic::SET_TEMPLATE_SAVE;
        case SettingsRow::RESUME:     return HelpTopic::SET_RESUME;
        case SettingsRow::TRACE:      return HelpTopic::SET_TRACE;
        case SettingsRow::PERF_LOG:   return HelpTopic::SET_PERF_LOG;
        case SettingsRow::LOAD_VIEW:  return HelpTopic::SET_LOAD_VIEW;
        case SettingsRow::HELP:       return HelpTopic::NONE;   // retired row, never on screen
        case SettingsRow::BUILD:      return HelpTopic::SET_BUILD;
        case SettingsRow::AGE_ACID:   return second ? HelpTopic::SET_UNIT_BATTERY : HelpTopic::SET_UNIT_AGE;
        case SettingsRow::AGE_BOOM:
        case SettingsRow::AGE_POLY:
        case SettingsRow::AGE_MONO:
        case SettingsRow::AGE_SUCKER: return HelpTopic::SET_UNIT_AGE;
    }
    return HelpTopic::NONE;
}

// MIDI: one topic per row.
HelpTopic midi_cell_topic(int row) {
    if (row < 0 || row >= MIDI_ROW_COUNT) return HelpTopic::NONE;
    switch (static_cast<MidiRow>(row)) {
        case MidiRow::OUTPUT:   return HelpTopic::MIDI_OUTPUT;
        case MidiRow::INPUT:    return HelpTopic::MIDI_INPUT;
        case MidiRow::OFFSET:   return HelpTopic::MIDI_OFFSET;
        case MidiRow::SYNC:     return HelpTopic::MIDI_SYNC;
        case MidiRow::SYNC_IN:  return HelpTopic::MIDI_SYNC_IN;
        case MidiRow::CTL_CH:   return HelpTopic::MIDI_CTL_CH;
        case MidiRow::KEYS:     return HelpTopic::MIDI_KEYS;
        case MidiRow::PROG_CHG: return HelpTopic::MIDI_PROG_CHG;
        case MidiRow::VELOCITY: return HelpTopic::MIDI_VELOCITY;
        case MidiRow::MAPPING:  return HelpTopic::MIDI_MAPPING;
        case MidiRow::PANIC:    return HelpTopic::MIDI_PANIC;
        case MidiRow::TEST:     return HelpTopic::MIDI_TEST;
    }
    return HelpTopic::NONE;
}

// MIDI FEEL: by the row under the cursor, then its column.
HelpTopic midi_feel_cell_topic(const songcore::MidiFeel& f, int row, int column) {
    const std::vector<FeelRow> rows = feel_rows(f);
    if (row < 0 || row >= static_cast<int>(rows.size())) return HelpTopic::NONE;
    switch (rows[static_cast<size_t>(row)].kind) {
        case FeelRow::Kind::SETTINGS:
            return column == FEEL_COL_ON ? HelpTopic::FEEL_ON
                 : column == FEEL_COL_RUNNING ? HelpTopic::FEEL_RUNNING : HelpTopic::FEEL_SEED;
        case FeelRow::Kind::TIMES:
            return column == FEEL_COL_JITTER ? HelpTopic::FEEL_JITTER : HelpTopic::FEEL_THRU;
        case FeelRow::Kind::OUTPUT: return HelpTopic::FEEL_OUTPUT;
        case FeelRow::Kind::DEVICE:
            return column == FEEL_COL_PLUG ? HelpTopic::FEEL_CABLE
                 : column == FEEL_COL_INST ? HelpTopic::FEEL_INSTRUMENT : HelpTopic::FEEL_RESPONSE;
        case FeelRow::Kind::ADD: return HelpTopic::FEEL_ADD;
    }
    return HelpTopic::NONE;
}

// A mapping row's columns. The ADD row has none; `help_topic` asks about it first.
HelpTopic midi_map_cell_topic(int column) {
    switch (static_cast<MapCol>(column)) {
        case MapCol::CC:    return HelpTopic::MAP_CC;
        case MapCol::MIN:   return HelpTopic::MAP_MIN;
        case MapCol::MAX:   return HelpTopic::MAP_MAX;
        case MapCol::GROUP:
        case MapCol::PARAM: return HelpTopic::MAP_DEST;
        case MapCol::SCOPE: return HelpTopic::MAP_SCOPE;
    }
    return HelpTopic::NONE;
}

// The EQ editor's cursor is one int over 3×4: band = row / 4, parameter = row % 4.
HelpTopic eq_cell_topic(int cursor_row) {
    if (cursor_row < 0) return HelpTopic::NONE;
    switch (cursor_row % 4) {
        case EQ_PARAM_TYPE: return HelpTopic::EQ_TYPE;
        case EQ_PARAM_FREQ: return HelpTopic::EQ_FREQ;
        case EQ_PARAM_GAIN: return HelpTopic::EQ_GAIN;
        default:            return HelpTopic::EQ_Q;
    }
}

// The theme editor: THEME (name, SAVE, LOAD), RANDOMIZE (scheme, tone, ROLL), then one row per colour.
HelpTopic theme_cell_topic(int row, int channel) {
    if (row == THEME_ROW_THEME) {
        if (channel == 1) return HelpTopic::THEME_SAVE;
        if (channel == 2) return HelpTopic::THEME_LOAD;
        return HelpTopic::THEME_NAME;
    }
    if (row == THEME_ROW_RANDOM) {
        if (channel == 1) return HelpTopic::THEME_TONE;
        return (channel == 2) ? HelpTopic::THEME_ROLL : HelpTopic::THEME_SCHEME;
    }
    const int index = theme_color_index(row);
    return (index >= 0) ? theme_color_rows()[static_cast<size_t>(index)].help : HelpTopic::NONE;
}


// A sequencer's screen on a part with no cable, or the MIDI page with no sequencer: most of their
// buttons have nothing to act on, so they have entries of their own. NONE elsewhere.
HelpTopic tabletop_unwired(const pt::tabletop::State& t) {
    namespace tt = pt::tabletop;
    if (t.screen == tt::Screen::CABLES && t.cablePage == 1 && tt::seq_count(t.rig) == 0)
        return HelpTopic::TT_MIDI_NONE;
    if (t.screen == tt::Screen::SEQ && t.rig.seq[t.seq].part[t.seqView[t.seq].part] < 0)
        return t.seq == static_cast<int>(tt::SeqKind::MINIKEY) ||
                       t.seq == static_cast<int>(tt::SeqKind::KNOB_ROW) ? HelpTopic::TT_MINI_NO_CABLE
               : t.seq == static_cast<int>(tt::SeqKind::ORBIT) ? HelpTopic::TT_ORBIT_NO_CABLE
                                                              : HelpTopic::TT_SEQ_NO_CABLE;
    return HelpTopic::NONE;
}

// TABLETOP: the shelf of an insert jack and the screen of the box in one. Without a song, only the shelf.
HelpTopic tabletop_insert(const pt::tabletop::State& t, const songcore::Project* project) {
    namespace tt = pt::tabletop;
    if (t.screen == tt::Screen::SHELF && t.insertFor >= 0) return HelpTopic::TT_SHELF_INSERT;
    if (t.screen != tt::Screen::INSERT || !project) return HelpTopic::NONE;
    const int type = tt::insert_at(*project, t.rig, t.insertAt).type;
    if (!songcore::insert_type(type)) return HelpTopic::NONE;
    return static_cast<HelpTopic>(static_cast<int>(HelpTopic::TT_INS_COMP) + type - songcore::INSERT_COMP);
}

// TABLETOP: the place under the table's cursor, or the row of a panel.
HelpTopic tabletop_topic(const pt::tabletop::State& t, const songcore::Project* project) {
    namespace tt = pt::tabletop;
    if (t.screen == tt::Screen::RACK) {
        if (t.rack < songcore::BUS_EXTRA_FIRST) return HelpTopic::TT_RACK_FIXED;
        return project && songcore::bus_exists(*project, t.rack) ? HelpTopic::TT_RACK_BOX
                                                                 : HelpTopic::TT_RACK_EMPTY;
    }
    if (const HelpTopic insert = tabletop_insert(t, project); insert != HelpTopic::NONE) return insert;
    if (t.screen == tt::Screen::BOX) {
        if (t.boxRow != 0) return HelpTopic::TT_BOX_SEND;
        if (project && tt::box_is_defeat(*project, t.rack, t.boxKnob)) return HelpTopic::TT_BOX_DEFEAT;
        if (project && songcore::bus_exists(*project, t.rack) && tt::box_eq_band(*project, t.rack, t.boxKnob) >= 0)
            return HelpTopic::TT_BOX_EQ;
        return project && songcore::bus_exists(*project, t.rack) && tt::box_is_drive(*project, t.rack, t.boxKnob)
                   ? HelpTopic::TT_BOX_DRIVE
                   : HelpTopic::TT_BOX_KNOB;
    }
    if (t.screen == tt::Screen::MACRO && t.device < t.rig.count) {
        const int count = t.rig.device[t.device].macro[t.view[t.device].macro].count;
        if (t.macroRow == 0) return HelpTopic::TT_MACRO_TURN;
        if (t.macroRow > count) return HelpTopic::TT_MACRO_ADD;
        return t.macroCol == 0 ? HelpTopic::TT_MACRO_KNOB : HelpTopic::TT_MACRO_RANGE;
    }
    if (t.screen == tt::Screen::SHELF)
        return t.tab == tt::SHELF_BOXES ? HelpTopic::TT_SHELF_BOXES : HelpTopic::SCREEN_TT_SHELF;
    if (const HelpTopic unwired = tabletop_unwired(t); unwired != HelpTopic::NONE) return unwired;
    if (t.screen == tt::Screen::CABLES && t.cablePage == 1)
        return t.midiHeld < 0 ? HelpTopic::SCREEN_TT_MIDI : HelpTopic::TT_MIDI_HELD;
    if (t.screen == tt::Screen::CABLES && t.live())
        return t.held < 0 ? HelpTopic::SCREEN_TT_LIVE_CABLES : HelpTopic::TT_LIVE_CABLE_HELD;
    if (t.screen == tt::Screen::CABLES) return t.held < 0 ? HelpTopic::SCREEN_TT_CABLES : HelpTopic::TT_CABLE_HELD;
    if (t.screen == tt::Screen::SEQ) {
        const tt::SeqView& sv     = t.seqView[t.seq];
        const int          device = t.rig.seq[t.seq].part[sv.part];
        switch (sv.row) {
            case tt::SeqRow::PATTERN:
                if (device >= 0 && t.view[device].slot == tt::SLOT_REC) return HelpTopic::TT_REC;
                if (device >= 0 && t.view[device].slot == tt::SLOT_SWING) return HelpTopic::TT_SWING;
                if (device >= 0 && t.view[device].slot == tt::SLOT_CLICK) return HelpTopic::TT_CLICK;
                return device >= 0 && t.view[device].slot == tt::SLOT_LENGTH ? HelpTopic::TT_SEQ_LENGTH
                                                                             : HelpTopic::TT_SEQ_PATTERN;
            case tt::SeqRow::PARTS: return HelpTopic::TT_SEQ_PART;
            case tt::SeqRow::KNOBS:
                if (t.seq == static_cast<int>(tt::SeqKind::ORBIT))
                    return sv.knob == static_cast<int>(tt::OrbitColumn::VOICE) ? HelpTopic::TT_ORBIT_VOICE
                                                                              : HelpTopic::TT_ORBIT_KNOB;
                if (t.seq != static_cast<int>(tt::SeqKind::MINIKEY)) return HelpTopic::TT_SEQ_KNOB;
                if (sv.knob == static_cast<int>(tt::MiniKnob::TYPE)) return HelpTopic::TT_MINI_TYPE;
                return t.arp ? HelpTopic::TT_ARP_KNOB : HelpTopic::TT_SEQ_KNOB;
            case tt::SeqRow::KEYS:
                if (!t.arp) return HelpTopic::TT_MINI_KEY;
                return sv.key == tt::KEY_WRITE ? HelpTopic::TT_ARP_WRITE : HelpTopic::TT_ARP_KEY;
            case tt::SeqRow::CHORD: return HelpTopic::TT_SEQ_CHORD;
            case tt::SeqRow::STEPS:
                return t.seq == static_cast<int>(tt::SeqKind::KNOB_ROW) ? HelpTopic::TT_KNOBROW_STEP
                                                                       : HelpTopic::TT_SEQ_STEP;
        }
    }
    if (t.screen == tt::Screen::TABLE || (t.screen == tt::Screen::DEVICE && !t.panel())) {
        switch (tt::table_item(t.rig, t.cell)) {
            case tt::Item::DEVICE: return HelpTopic::TT_TABLE_DEVICE;
            case tt::Item::SEQ:    return HelpTopic::TT_TABLE_SEQ;
            case tt::Item::MIXER:  return t.live() ? HelpTopic::TT_TABLE_LIVE : HelpTopic::TT_TABLE_MIXER;
            case tt::Item::ADD:    break;
        }
        return HelpTopic::TT_TABLE_ADD;
    }
    // The insert jack of a strip, on either mixer.
    if (t.desk() && project && t.on_insert_row())
        return tt::insert_at(*project, t.rig, t.insert_here()).type == songcore::INSERT_NONE ? HelpTopic::TT_JACK_EMPTY
                                                                                            : HelpTopic::TT_JACK_BOX;
    // A return's strip or MIX (tabletop/returns.h), on either mixer.
    if (t.desk() && project && (tt::on_returns_page(t.strip) || (!t.live() && t.strip == tt::STRIP_MIX))) {
        const int         bus = tt::strip_bus(t.strip);
        const tt::DeskRow row = t.desk_row();
        switch (row) {
            case tt::DeskRow::HI:
            case tt::DeskRow::MID:
            case tt::DeskRow::LOW:
                return tt::eq_locked(*project, tt::EqRefs{tt::strip_eq_ref(*project, bus)}) < 0
                           ? HelpTopic::TT_STRIP_EQ
                           : HelpTopic::TT_STRIP_NONE;
            case tt::DeskRow::REV:
            case tt::DeskRow::DEL:
                return tt::strip_send(*project, bus, row == tt::DeskRow::REV ? songcore::BUS_REV : songcore::BUS_DEL) < 0
                           ? HelpTopic::TT_STRIP_NONE
                           : HelpTopic::TT_STRIP_SEND;
            case tt::DeskRow::DRIVE:  return bus < 0 ? HelpTopic::TT_DESK_MIX_DRIVE : HelpTopic::TT_STRIP_DRIVE;
            case tt::DeskRow::PAN:    return HelpTopic::TT_STRIP_PAN;
            case tt::DeskRow::FILTER: return HelpTopic::TT_STRIP_FILTER;
            case tt::DeskRow::FADER:  return bus < 0 ? HelpTopic::TT_STRIP_MIX_FADER : HelpTopic::TT_STRIP_FADER;
            case tt::DeskRow::SEND:   return HelpTopic::TT_STRIP_POST;
            case tt::DeskRow::MUTE:   return bus < 0 ? HelpTopic::TT_DESK_TAPE : HelpTopic::TT_STRIP_MUTE;
            case tt::DeskRow::TRIM:   break;   // desk_row gives no TRIM here
            case tt::DeskRow::INSERT: break;   // above
        }
    }
    // A knob's place with no knob: most of its buttons would have nothing to turn.
    if (t.desk() && project) {
        const int row = t.live() ? static_cast<int>(t.liveRow) : static_cast<int>(t.desk_row());
        if (t.live() && t.channel < tt::LIVE_MIX && row <= static_cast<int>(tt::LiveRow::FILTER)) {
            const bool held = t.liveRow == tt::LiveRow::FILTER && t.rig.filter[t.channel] != tt::FILTER_MID;
            if (!held && !tt::has_knob(*project, tt::channel_instruments(*project, t.rig, t.channel),
                                       tt::live_knob(t.liveRow)))
                return HelpTopic::TT_LIVE_NO_KNOB;
        }
        if (!t.live() && t.strip < tt::STRIPS && row < tt::KNOB_COUNT &&
            !tt::has_knob(*project, tt::strip_sounds(*project, t.rig, t.strip_track()), tt::desk_knob(t.desk_row())))
            return HelpTopic::TT_DESK_NO_KNOB;
    }
    if (t.desk() && t.live()) {
        if (t.channel == tt::LIVE_MIX) {
            switch (t.mixRow) {
                case tt::MixRow::TYPE:  return HelpTopic::TT_LIVE_TYPE;
                case tt::MixRow::DEPTH: return HelpTopic::TT_LIVE_DEPTH;
                case tt::MixRow::ECHO:  return HelpTopic::TT_LIVE_ECHO;
                case tt::MixRow::FADER: return HelpTopic::TT_LIVE_MASTER;
                case tt::MixRow::TAPE:  return HelpTopic::TT_LIVE_TAPE;
                case tt::MixRow::DRIVE: return HelpTopic::TT_LIVE_MIX_DRIVE;
                case tt::MixRow::INSERT: break;   // above
            }
        }
        switch (t.liveRow) {
            case tt::LiveRow::TRIM:   return HelpTopic::TT_LIVE_TRIM;
            case tt::LiveRow::HI:
            case tt::LiveRow::MID:
            case tt::LiveRow::LOW:    return HelpTopic::TT_LIVE_EQ;
            case tt::LiveRow::REV:
            case tt::LiveRow::DEL:    return HelpTopic::TT_LIVE_REV;
            case tt::LiveRow::FILTER: return HelpTopic::TT_LIVE_FILTER;
            case tt::LiveRow::FADER:  return HelpTopic::TT_LIVE_FADER;
            case tt::LiveRow::SEND:   return HelpTopic::TT_LIVE_SEND;
            case tt::LiveRow::MUTE:   return HelpTopic::TT_LIVE_MUTE;
            case tt::LiveRow::DRIVE:  return HelpTopic::TT_LIVE_DRIVE;
            case tt::LiveRow::INSERT: break;   // above
        }
    }
    if (t.desk()) {
        switch (t.desk_row()) {
            case tt::DeskRow::TRIM:   return HelpTopic::TT_DESK_TRIM;
            case tt::DeskRow::HI:
            case tt::DeskRow::MID:
            case tt::DeskRow::LOW:    return HelpTopic::TT_DESK_EQ;
            case tt::DeskRow::REV:
            case tt::DeskRow::DEL:
            case tt::DeskRow::PAN:    return HelpTopic::TT_DESK_KNOB;
            case tt::DeskRow::FILTER: return HelpTopic::TT_DESK_FILTER;
            case tt::DeskRow::FADER:  return HelpTopic::TT_DESK_FADER;
            case tt::DeskRow::SEND:   return HelpTopic::TT_DESK_SEND;
            case tt::DeskRow::DRIVE:
                return t.strip == tt::STRIP_MIX ? HelpTopic::TT_DESK_MIX_DRIVE : HelpTopic::TT_DESK_DRIVE;
            case tt::DeskRow::MUTE:
                return t.strip == tt::STRIP_MIX ? HelpTopic::TT_DESK_TAPE : HelpTopic::TT_DESK_MUTE;
            case tt::DeskRow::INSERT: break;   // above
        }
    }
    if (t.cursor().row == tt::Row::RESET) return HelpTopic::TT_RESET;
    if (t.rig.device[t.device].kind == tt::DeviceKind::CRATE) {
        switch (t.cursor().row) {
            case tt::Row::PADS:   return HelpTopic::TT_CRATE_PAD;
            case tt::Row::STEPS:  return HelpTopic::TT_CRATE_STEP;
            case tt::Row::ACCENT: return HelpTopic::TT_CRATE_ACCENT;
            case tt::Row::KNOBS: {
                const auto knob = static_cast<tt::CrateKnob>(t.cursor().knob);
                return knob == tt::CrateKnob::TUNE     ? HelpTopic::TT_CRATE_TUNE
                       : knob == tt::CrateKnob::SAMPLE ? HelpTopic::TT_CRATE_SAMPLE
                       : knob == tt::CrateKnob::KIT    ? HelpTopic::TT_CRATE_KIT
                                                       : HelpTopic::TT_CRATE_KNOB;
            }
            default: break;   // the pattern and its length, as on every panel
        }
    }
    switch (t.cursor().row) {
        case tt::Row::RESET:  return HelpTopic::TT_RESET;
        case tt::Row::PATCH:  return HelpTopic::TT_PATCH;
        case tt::Row::PATTERN:
            if (t.cursor().slot == tt::SLOT_REC) return HelpTopic::TT_REC;
            if (t.cursor().slot == tt::SLOT_OVERDUB) return HelpTopic::TT_OVERDUB;
            if (t.cursor().slot == tt::SLOT_SWING) return HelpTopic::TT_SWING;
            if (t.cursor().slot == tt::SLOT_CLICK) return HelpTopic::TT_CLICK;
            return t.cursor().slot == tt::SLOT_LENGTH ? HelpTopic::TT_LENGTH : HelpTopic::TT_PATTERN;
        case tt::Row::PADS:   return t.cursor().ac ? HelpTopic::TT_DRUM_ACCENT : HelpTopic::TT_DRUM_PAD;
        case tt::Row::KNOBS: {
            if (t.rig.device[t.device].kind != tt::DeviceKind::DRUM) return HelpTopic::TT_KNOB;
            int index = 0;
            switch (tt::boom_knob(tt::boom_column(t.cursor()), t.cursor().knob, index)) {
                case DrumKnob::TONE:   return HelpTopic::TT_DRUM_TONE;
                case DrumKnob::SWITCH: return HelpTopic::TT_DRUM_SWITCH;
                default:               return t.cursor().ac ? HelpTopic::TT_DRUM_ACCENT_LEVEL : HelpTopic::TT_DRUM_LEVEL;
            }
        }
        case tt::Row::MACRO:  return HelpTopic::TT_MACRO;
        case tt::Row::CHORD:  return HelpTopic::TT_CHORD;
        case tt::Row::ACCENT: return HelpTopic::TT_ACCENT;
        case tt::Row::SLIDE:  return HelpTopic::TT_SLIDE;
        case tt::Row::LANE:   return HelpTopic::TT_LANE_LEN;
        case tt::Row::AUTO:   return t.editing_lane() ? HelpTopic::TT_AUTO_EDIT : HelpTopic::TT_AUTO;
        case tt::Row::STEPS:  break;
    }
    if (t.rig.device[t.device].kind != tt::DeviceKind::DRUM) return HelpTopic::TT_NOTE_STEP;
    return t.cursor().ac ? HelpTopic::TT_DRUM_ACCENT_STEP : HelpTopic::TT_DRUM_STEP;
}

HelpTopic tabletop_screen(const pt::tabletop::State& t) {
    namespace tt = pt::tabletop;
    if (t.screen == tt::Screen::RACK) return HelpTopic::SCREEN_TT_RACK;
    if (const HelpTopic insert = tabletop_insert(t, nullptr); insert != HelpTopic::NONE) return insert;
    if (t.screen == tt::Screen::BOX) return HelpTopic::SCREEN_TT_BOX;
    if (t.screen == tt::Screen::SHELF)
        return t.tab == tt::SHELF_BOXES ? HelpTopic::TT_SHELF_BOXES : HelpTopic::SCREEN_TT_SHELF;
    if (const HelpTopic unwired = tabletop_unwired(t); unwired != HelpTopic::NONE) return unwired;
    if (t.screen == tt::Screen::CABLES)
        return t.cablePage == 1 ? HelpTopic::SCREEN_TT_MIDI
               : t.live()       ? HelpTopic::SCREEN_TT_LIVE_CABLES
                                : HelpTopic::SCREEN_TT_CABLES;
    if (t.screen == tt::Screen::SEQ && t.seq == static_cast<int>(tt::SeqKind::ORBIT))
        return HelpTopic::SCREEN_TT_ORBIT;
    if (t.screen == tt::Screen::SEQ && t.seq == static_cast<int>(tt::SeqKind::KNOB_ROW))
        return HelpTopic::SCREEN_TT_KNOBROW;
    if (t.screen == tt::Screen::SEQ)
        return t.seq == static_cast<int>(tt::SeqKind::MINIKEY) ? HelpTopic::SCREEN_TT_MINIKEY
                                                              : HelpTopic::SCREEN_TT_QUADKEY;
    if (t.desk() && tt::on_returns_page(t.strip)) return HelpTopic::SCREEN_TT_RETURNS;
    if (t.desk()) return t.live() ? HelpTopic::SCREEN_TT_LIVE : HelpTopic::SCREEN_TT_DESK;
    if (!t.panel()) return HelpTopic::SCREEN_TT_TABLE;
    if (t.rig.device[t.device].kind == tt::DeviceKind::CRATE) return HelpTopic::SCREEN_TT_CRATE;
    return t.rig.device[t.device].kind == tt::DeviceKind::DRUM ? HelpTopic::SCREEN_TT_DRUM
                                                              : HelpTopic::SCREEN_TT_SYNTH;
}

// The sample editor. SLICE's second cell is SENS or BY by slice method; FILE's CHOP exists only with
// slices.
HelpTopic sample_editor_cell_topic(SampleRow row, int column, int slice_method) {
    switch (row) {
        case SampleRow::VIEW:
            if (column == 0) return HelpTopic::SE_ZOOM;
            if (column == 1) return HelpTopic::SE_SOURCE;
            return (column == 2) ? HelpTopic::SE_RATE : HelpTopic::NONE;
        case SampleRow::EDIT:
            if (column == 0) return HelpTopic::SE_PITCH;
            if (column == 1) return HelpTopic::SE_DURATION;
            return (column == 2) ? HelpTopic::SE_BIT : HelpTopic::NONE;

        case SampleRow::SELECTION:   // the column is which edge
            return (column == 1) ? HelpTopic::SE_SEL_END : HelpTopic::SE_SEL_START;

        case SampleRow::SLICE:
            if (column == 0) return HelpTopic::SE_SLICE_METHOD;
            if (column != 1) return HelpTopic::NONE;
            if (slice_method == SampleEditorModule::SLICE_TRANSIENT) return HelpTopic::SE_SLICE_SENS;
            if (slice_method == SampleEditorModule::SLICE_DIVIDE)    return HelpTopic::SE_SLICE_BY;
            return HelpTopic::NONE;
        case SampleRow::SLICE_AT:
            return (column == 1) ? HelpTopic::SE_SLICE_POS : HelpTopic::SE_SLICE_INDEX;

        case SampleRow::OPS1:
        case SampleRow::OPS2: {
            const SampleOpCell* op = sample_op_at(row, column);
            return op ? op->help : HelpTopic::NONE;
        }

        case SampleRow::FX:
            if (column == 0) return HelpTopic::SE_FX_TYPE;
            if (column == 1) return HelpTopic::SE_FX_VALUE;
            return (column == 2) ? HelpTopic::SE_FX_APPLY : HelpTopic::NONE;

        case SampleRow::NAME: return HelpTopic::SE_NAME;
        case SampleRow::FILE:
            if (column == 0) return HelpTopic::SE_LOAD;
            if (column == 1) return HelpTopic::SE_SAVE;
            if (column == 2) return HelpTopic::SE_OVERWRITE;
            return (column == 3) ? HelpTopic::SE_CHOP : HelpTopic::NONE;
    }
    return HelpTopic::NONE;
}

// The TSTRETCH box. DURATION is the editor's own cell, shown again.
HelpTopic stretch_cell_topic(StretchCell cell) {
    switch (cell) {
        case StretchCell::DURATION: return HelpTopic::SE_DURATION;
        case StretchCell::BPM:      return HelpTopic::SE_STRETCH_BPM;
        case StretchCell::PITCH:    return HelpTopic::SE_STRETCH_PITCH;
        case StretchCell::GRAIN:    return HelpTopic::SE_STRETCH_GRAIN;
        case StretchCell::PREVIEW:  return HelpTopic::SE_STRETCH_PREVIEW;
        case StretchCell::APPLY:    return HelpTopic::SE_STRETCH_APPLY;
    }
    return HelpTopic::SCREEN_SAMPLE_EDITOR;
}


}  // namespace

// The arms read the same cursor fields each module's `cursor_context()` does.
HelpTopic help_topic(const AppState& s) {
    // TABLETOP covers the screen, and has rows of its own.
    if (s.tabletop.open) return tabletop_topic(s.tabletop, s.project);

    // ⚠️ The overlays first: neither changes `currentScreen`, and the screen under them is not on the
    // canvas. The EQ editor first of those — it can be up over the sample editor.
    if (s.eq.isOpen) {
        const HelpTopic eq = eq_cell_topic(s.eq.cursorRow);
        return (eq == HelpTopic::NONE) ? HelpTopic::SCREEN_EQ : eq;
    }
    if (theme_editor_up(s)) {
        const HelpTopic th = theme_cell_topic(s.themeEditor.cursorRow, s.themeEditor.cursorChannel);
        return (th == HelpTopic::NONE) ? HelpTopic::SCREEN_THEME : th;
    }
    // The send editor's cells are EFFECTS' own. Asked after the EQ editor, which opens over it.
    if (send_editor_up(s)) {
        HelpTopic fx = effects_cell_topic(s.sendEditor.cursorRow);
        if (s.project != nullptr) fx = bus_fx_topic(*s.project, s.sendEditor.cursorRow, fx);
        return (fx == HelpTopic::NONE) ? HelpTopic::SCREEN_EFFECTS : fx;
    }

    // The FX list on a grey command: why it is grey.
    if (s.fxHelper.isOpen && s.fxHelper.onPanel != songcore::FX_NONE &&
        s.fxHelper.selected_effect_code() == s.fxHelper.onPanel)
        return HelpTopic::FX_ON_PANEL;

    if (s.arp.isOpen) return arp_topic(s.arp.row, static_cast<songcore::ArpModel>(s.settings.arpModel));

    // The TSTRETCH box covers the sample editor's own cells.
    if (stretch_editor_up(s)) return stretch_cell_topic(s.sampleEditor.stretchCursor);

    HelpTopic cell = HelpTopic::NONE;

    switch (s.currentScreen) {
        case ScreenType::SONG:
            // Every reachable column is a track cell.
            cell = HelpTopic::SONG_CELL;
            break;
        case ScreenType::CHAIN:
            cell = (s.chainCursor.column == 1) ? HelpTopic::CHAIN_PHRASE : HelpTopic::CHAIN_TRANSPOSE;
            break;
        case ScreenType::PHRASE:
            cell = phrase_cell_topic(s.phraseCursor.column);
            break;
        case ScreenType::TABLE:
            cell = table_cell_topic(s.tableCursor.column);
            break;
        case ScreenType::BOOM:
            cell = drum_cell_topic(s.drumCursor);
            break;
        case ScreenType::INSTRUMENT:
            // ⚠️ Guarded: the tools build an AppState with no project.
            if (s.project != nullptr) {
                const songcore::Instrument& ins =
                    s.project->instruments[static_cast<size_t>(s.currentInstrument)];
                cell = instrument_topic(ins.instrumentType, s.instrumentCursor.row,
                                        s.instrumentCursor.column);
            }
            break;
        case ScreenType::RACK:
            if (s.project != nullptr) {
                const songcore::Instrument& ins =
                    s.project->instruments[static_cast<size_t>(s.currentInstrument)];
                const int va = songcore::va_engine_index(ins.instrumentType);
                if (va >= 0) cell = rack_topic(ins, s.rackCursor[va]);
                if (s.rack.step < 0 && s.rack.button >= 0) cell = rack_button_topic(s.rack.button);
            }
            break;
        case ScreenType::PROJECT:
            cell = project_cell_topic(s.projectCursor.row, s.projectCursor.column);
            break;
        case ScreenType::GROOVE:
            cell = groove_cell_topic(s.grooveCursor.column, s.groovePanel.row, s.groovePanel.column);
            break;
        case ScreenType::SCALE:
            cell = scale_cell_topic(s.scaleCursor.row, s.scaleCursor.column);
            break;
        case ScreenType::MODS:
            // Guarded like INSTRUMENT.
            if (s.project != nullptr) {
                const songcore::Instrument& ins =
                    s.project->instruments[static_cast<size_t>(s.currentInstrument)];
                // The cursor is (pair, side, row); the slot is which half of which pair.
                const size_t slot = static_cast<size_t>(s.modCursorPair * 2 + s.modCursorSide);
                if (slot < ins.modSlots.size())
                    cell = mod_cell_topic(ins.modSlots[slot].type, s.modCursorRow);
            }
            break;
        case ScreenType::INST_POOL:
            cell = pool_cell_topic(s.poolCursorColumn);
            break;
        case ScreenType::MIXER:
            cell = mixer_cell_topic(s.mixerMasterRow, s.mixerCursorColumn);
            if (cell == HelpTopic::MIXER_BUS_RETURN && s.project != nullptr &&
                !songcore::bus_exists(*s.project, s.mixerCursorColumn))
                cell = HelpTopic::MIXER_BUS_ADD;
            break;
        case ScreenType::EFFECTS:
            cell = effects_cell_topic(s.effectsCursorRow);
            if (s.project != nullptr) cell = bus_fx_topic(*s.project, s.effectsCursorRow, cell);
            break;
        case ScreenType::SETTINGS:
            cell = settings_cell_topic(s.settingsCursor.row, s.settingsCursor.column);
            break;
        case ScreenType::SAMPLE_EDITOR:
            cell = sample_editor_cell_topic(s.sampleEditor.cursorRow, s.sampleEditor.cursorCol,
                                            s.sampleEditor.sliceMethod);
            break;
        case ScreenType::MIDI:
            cell = midi_cell_topic(s.midiCursor.row);
            break;

        case ScreenType::MIDI_FEEL:
            if (s.project != nullptr)
                cell = midi_feel_cell_topic(s.project->midiFeel, s.feelCursor.row, s.feelCursor.column);
            break;

        // The ADD row, one past the end of the list, is a button with its own topic.
        case ScreenType::MIDI_MAP:
            cell = (s.project && s.midiMapCursor.row >=
                                     static_cast<int>(s.project->midiMappings.size()))
                       ? HelpTopic::MAP_ADD
                       : midi_map_cell_topic(s.midiMapCursor.column);
            break;
        case ScreenType::FILE_BROWSER:
            if (s.fileBrowser.current() && s.fileBrowser.current()->path == GET_ROW_PATH)
                cell = HelpTopic::FILE_GET;
            break;
        default:
            break;
    }

    return (cell == HelpTopic::NONE) ? help_screen_topic(s.currentScreen) : cell;
}

HelpTopic help_screen(const AppState& s) {
    if (s.tabletop.open)       return tabletop_screen(s.tabletop);
    if (s.eq.isOpen)           return HelpTopic::SCREEN_EQ;
    if (theme_editor_up(s))    return HelpTopic::SCREEN_THEME;
    if (send_editor_up(s))     return HelpTopic::SCREEN_EFFECTS;
    if (s.arp.isOpen)          return HelpTopic::SCREEN_ARP;
    if (s.currentScreen == ScreenType::RACK && s.rack.step >= 0) return HelpTopic::SCREEN_STEP;
    return help_screen_topic(s.currentScreen);
}

}  // namespace pt::ui
