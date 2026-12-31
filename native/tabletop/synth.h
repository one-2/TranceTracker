#pragma once

// The synths on the tabletop: what a step and a knob are in the song. A slide is `LEG 00` on the step,
// an accent a V of 64 (hex) or more, a knob a value of the instrument.

#include <algorithm>
#include <string>

#include "songcore/effect_codes.h"
#include "songcore/model.h"
#include "tabletop/rig.h"
#include "ui/modules/instrument_editor.h"   // filter_types

namespace pt::tabletop {

inline constexpr int ACCENT_FROM = 0x64;   // the engine accents from here (synths/va/acid)
inline constexpr int ACCENT_ON   = 0x7F;
inline constexpr int ACCENT_OFF  = songcore::ACID_NEW_NOTE_VOLUME;
inline constexpr int LOW_NOTE = 12, HIGH_NOTE = 119;   // C-0 to B-8

inline bool has_slide(const songcore::PhraseStep& s) {
    for (const songcore::FxSlot& f : s.fx)
        if (f.type == songcore::FX_LEG) return true;
    return false;
}

// False, with `s` as it was, when no command column is free.
inline bool set_slide(songcore::PhraseStep& s, bool on) {
    if (on == has_slide(s)) return true;
    for (songcore::FxSlot& f : s.fx) {
        if (!on && f.type == songcore::FX_LEG) f = songcore::FxSlot{};
        if (on && f.type == songcore::FX_NONE) {
            f = songcore::FxSlot{songcore::FX_LEG, 0, false};
            return true;
        }
    }
    return !on;
}

// ─── Knobs ───────────────────────────────────────────────────────────────────────────────────────
// ACID, MONO, POLY and SUCKER have their engine's parameters. The others have the instrument's own
// values: the ones INSTRUMENT shows.

enum class Field {
    VA, FM_BRIGHT, FM_ENV, TIMBRE, COLOR, START, END, DRIVE, FILTER, CUT, RES, CC_A, CC_B, CC_C, CC_D
};

struct Knob {
    const char* name  = "";
    Field       field = Field::VA;
    int         value = 0;     // -1: a CC that sends nothing
    int         def   = 0;
    int         top   = 0xFF;
};

struct FieldDef {
    const char* name;
    Field       field;
};

inline constexpr FieldDef FM_KNOBS[] = {{"BRIGHT", Field::FM_BRIGHT}, {"ENV", Field::FM_ENV},
                                        {"FILT", Field::FILTER}, {"CUT", Field::CUT}, {"RES", Field::RES}};
inline constexpr FieldDef MACRO_KNOBS[] = {{"TIMB", Field::TIMBRE}, {"COLR", Field::COLOR},
                                           {"FILT", Field::FILTER}, {"CUT", Field::CUT}, {"RES", Field::RES}};
inline constexpr FieldDef SAMPLER_KNOBS[] = {{"START", Field::START}, {"END", Field::END},
                                             {"DRIVE", Field::DRIVE}, {"FILT", Field::FILTER},
                                             {"CUT", Field::CUT},     {"RES", Field::RES}};
inline constexpr FieldDef SOUNDFONT_KNOBS[] = {{"FILT", Field::FILTER}, {"CUT", Field::CUT}, {"RES", Field::RES}};
inline constexpr FieldDef MIDI_KNOBS[] = {{"CC A", Field::CC_A}, {"CC B", Field::CC_B},
                                          {"CC C", Field::CC_C}, {"CC D", Field::CC_D}};

struct FieldList {
    const FieldDef* at    = nullptr;
    int             count = 0;
};
template <int N>
constexpr FieldList field_list(const FieldDef (&list)[N]) { return {list, N}; }

// The kind's own knobs; none for an engine, whose parameters are its knobs.
inline FieldList fields_of(DeviceKind kind) {
    switch (kind) {
        case DeviceKind::FM:        return field_list(FM_KNOBS);
        case DeviceKind::MACRO:     return field_list(MACRO_KNOBS);
        case DeviceKind::SAMPLER:   return field_list(SAMPLER_KNOBS);
        case DeviceKind::SOUNDFONT: return field_list(SOUNDFONT_KNOBS);
        case DeviceKind::MIDI:      return field_list(MIDI_KNOBS);
        default:                    return {};
    }
}

inline const synth::va::Engine* engine_of(DeviceKind kind) {
    const int va = songcore::va_engine_index(kind_def(kind).type);
    return va < 0 ? nullptr : &synth::va::engine(va);
}

inline int knob_count(DeviceKind kind) {
    const synth::va::Engine* e = engine_of(kind);
    return e ? e->paramCount : fields_of(kind).count;
}

// Six knobs or fewer stand in one row; more in two.
inline int knobs_per_row(int count) { return count <= 6 ? std::max(count, 1) : (count + 1) / 2; }

inline int filter_index(const std::string& type) {
    const std::vector<std::string>& all = pt::ui::filter_types();
    for (size_t i = 0; i < all.size(); ++i)
        if (all[i] == type) return static_cast<int>(i);
    return 0;
}

// Knob `i` of a device of `kind` on the instrument `ins`.
inline Knob knob_at(const songcore::Instrument& ins, DeviceKind kind, int i) {
    if (const synth::va::Engine* e = engine_of(kind))
        return {e->params[i].name, Field::VA, songcore::va_value(ins, *e, i), e->params[i].def, e->params[i].top};
    const FieldDef& f = fields_of(kind).at[i];
    Knob            k{f.name, f.field, 0, 0, 0xFF};
    switch (f.field) {
        case Field::FM_BRIGHT: k.value = ins.fm.bright; k.def = songcore::FM_KNOB_CENTRE; break;
        case Field::FM_ENV:    k.value = ins.fm.env; k.def = songcore::FM_KNOB_CENTRE; break;
        case Field::TIMBRE:    k.value = ins.macroTimbre; k.def = 0x80; break;
        case Field::COLOR:     k.value = ins.macroColor; k.def = 0x80; break;
        case Field::START:     k.value = ins.sampleStart; break;
        case Field::END:       k.value = ins.sampleEnd; k.def = 0xFF; break;
        case Field::DRIVE:     k.value = ins.drive; break;
        case Field::FILTER:
            k.value = filter_index(ins.filterType);
            k.top   = static_cast<int>(pt::ui::filter_types().size()) - 1;
            break;
        case Field::CUT:       k.value = ins.filterCut; break;
        case Field::RES:       k.value = ins.filterRes; break;
        case Field::CC_A: case Field::CC_B: case Field::CC_C: case Field::CC_D: {
            const size_t slot = static_cast<size_t>(f.field) - static_cast<size_t>(Field::CC_A);
            k.value = slot < ins.midiCC.size() ? ins.midiCC[slot].value : -1;
            k.def   = -1;
            k.top   = 127;
            break;
        }
        case Field::VA: break;
    }
    return k;
}

inline void set_knob(songcore::Instrument& ins, DeviceKind kind, int i, int value) {
    if (const synth::va::Engine* e = engine_of(kind)) {
        songcore::va_set(ins, *e, i, value);
        return;
    }
    switch (fields_of(kind).at[i].field) {
        case Field::FM_BRIGHT: ins.fm.bright = value; break;
        case Field::FM_ENV:    ins.fm.env = value; break;
        case Field::TIMBRE:    ins.macroTimbre = value; break;
        case Field::COLOR:     ins.macroColor = value; break;
        case Field::START:     ins.sampleStart = value; break;
        case Field::END:       ins.sampleEnd = value; break;
        case Field::DRIVE:     ins.drive = value; break;
        case Field::FILTER:    ins.filterType = pt::ui::filter_types()[static_cast<size_t>(value)]; break;
        case Field::CUT:       ins.filterCut = value; break;
        case Field::RES:       ins.filterRes = value; break;
        case Field::CC_A: case Field::CC_B: case Field::CC_C: case Field::CC_D: {
            const size_t slot = static_cast<size_t>(fields_of(kind).at[i].field) - static_cast<size_t>(Field::CC_A);
            if (slot < ins.midiCC.size()) ins.midiCC[slot].value = value;
            break;
        }
        case Field::VA: break;
    }
}

// The controller a CC knob sends, or -1: INSTRUMENT sets it.
inline int knob_cc(const songcore::Instrument& ins, Field field) {
    const int slot = static_cast<int>(field) - static_cast<int>(Field::CC_A);
    return slot >= 0 && slot < static_cast<int>(ins.midiCC.size()) ? ins.midiCC[static_cast<size_t>(slot)].cc : -1;
}

}  // namespace pt::tabletop
