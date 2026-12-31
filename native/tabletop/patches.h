#pragma once

// Patches of the TABLETOP synths. Only a unit with patch memory gets the PATCH control: the Juno-106
// (POLY) has 128 patches (docs/TABLETOP-AUDIT.md, [J106 "I. Memory Functions"]). The patches are the
// engine's own list (synths/va/poly), written for this project.

#include "songcore/model.h"
#include "tabletop/rig.h"

namespace pt::tabletop {

inline bool has_patches(DeviceKind kind) { return kind == DeviceKind::POLY; }

// The plain sound of an engine, for a RESET of the whole synth (ticket #77): one saw, the filter open
// enough to hear it, no extra oscillator. The engine's own defaults stay as they are: a saved song holds
// only the values that differ from them.
inline void plain_sound(songcore::Instrument& ins, const synth::va::Engine& e) {
    struct PlainValue { const char* engine; const char* param; int value; };
    static constexpr PlainValue CHANGES[] = {
        {"POLY", "SWITCH", 0x10}, {"POLY", "SUS", 0xFF},
        {"MONO", "SUB", 0x00},
        {"HOOVER", "WAVE", 0x01}, {"HOOVER", "SUB", 0x00},  {"HOOVER", "HPF.NS", 0x01},
        {"HOOVER", "PWM", 0x00},  {"HOOVER", "DEPTH", 0x00}, {"HOOVER", "L2", 0x7F},
        {"HOOVER", "L3", 0x7F}};
    ins.va.erase(e.key());
    for (const PlainValue& c : CHANGES)
        for (int i = 0; std::string(e.key()) == c.engine && i < e.paramCount; ++i)
            if (std::string(e.params[i].name) == c.param) songcore::va_set(ins, e, i, c.value);
}

}  // namespace pt::tabletop
