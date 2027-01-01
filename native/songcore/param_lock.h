#pragma once

// Parameter changes on a phrase step: what a synth's panel controls are set to from that step on.
//
// A change is keyed by the engine, the parameter and, for a control that is only a part of the
// parameter's byte (a hex digit, a pulse switch), which part:
//   "ACID:CUTOFF"            the whole byte
//   "POLY:SWITCH:0.4.1.4"    field.shift.unit.count of a part (ParamField, ParamPart)
// The value is what the control shows. So turning one switch on a step leaves the others in the same
// byte with the instrument.
//
// A value holds until a later step of the phrase changes the same control. Each phrase starts from the
// instrument's own settings. A phrase with no changes plays and saves as it did before.

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <string>

#include "songcore/model.h"

namespace songcore {

// ⚠️ A project file stores the numbers: append only.
enum class ParamField {
    BITS,        // ((byte >> shift) & mask) / unit, modulo count; mask FF = the whole byte
    SAW,         // POLY SWITCH's waveform number as two controls: saw off/on …
    PULSE,       // … and pulse OFF / MAN / LFO / ENV
    PW_SOURCE,   // MONO PW: 00-7F by hand, 80-BF by the LFO, C0-FF by the envelope
    PW_AMOUNT,
    SUB_TYPE,    // MONO SUB: three bands of 85, one per sub wave, the level rising inside each
    SUB_LEVEL,
};

// One control's part of a parameter byte.
struct ParamPart {
    ParamField field = ParamField::BITS;
    int        shift = 0, mask = 0xFF, unit = 1;
    int        count = 0;   // values of a part; 0 = the whole byte, 00..top
};

// What the part shows for the parameter byte `byte`, of a parameter whose highest value is `top`.
inline int part_get(const ParamPart& c, uint8_t byte, uint8_t top) {
    const int low  = byte & 15;
    const int code = byte & 7;   // POLY's waveform number
    switch (c.field) {
        case ParamField::BITS: {
            if (c.mask == 0xFF) return std::min(byte, top);
            const int d = std::min((byte >> c.shift) & c.mask, (top >> c.shift) & c.mask);
            return (d / c.unit) % c.count;
        }
        case ParamField::SAW:       return (low & 1) == 0 ? 1 : 0;   // 0 2 4 6
        case ParamField::PULSE:     return code == 0 || code == 7 ? 0 : (code + 1) / 2;
        case ParamField::PW_SOURCE: return byte < 0x80 ? 0 : byte < 0xC0 ? 1 : 2;
        case ParamField::PW_AMOUNT: return byte < 0x80 ? byte : byte & 0x3F;
        case ParamField::SUB_TYPE:  return std::min(byte / 85, 2);
        case ParamField::SUB_LEVEL: return byte - 85 * std::min(byte / 85, 2);
    }
    return 0;
}

// How many values the part has now (MONO's amounts depend on their switch).
inline int part_count(const ParamPart& c, uint8_t byte, uint8_t top) {
    switch (c.field) {
        case ParamField::PW_AMOUNT: return byte < 0x80 ? 0x80 : 0x40;
        case ParamField::SUB_LEVEL: return byte < 170 ? 85 : 86;
        default:                    return c.count > 0 ? c.count : top + 1;
    }
}

// The byte with that part set to `value`.
inline uint8_t part_set(const ParamPart& c, uint8_t byte, uint8_t top, int value) {
    value = std::max(0, std::min(value, part_count(c, byte, top) - 1));
    const auto waveform = [byte](int saw, int pulse) {
        const int code = pulse == 0 ? (saw ? 0 : 7) : 2 * pulse - 1 + saw;
        return static_cast<uint8_t>((byte & ~7) | code);
    };
    const ParamPart sawOf{ParamField::SAW, 0, 0xFF, 1, 2};
    const ParamPart pulseOf{ParamField::PULSE, 0, 0xFF, 1, 4};
    switch (c.field) {
        case ParamField::BITS: {
            if (c.mask == 0xFF) return static_cast<uint8_t>(value);
            int d = std::min((byte >> c.shift) & c.mask, (top >> c.shift) & c.mask);
            d += (value - (d / c.unit) % c.count) * c.unit;
            return static_cast<uint8_t>((byte & ~(c.mask << c.shift)) | (d << c.shift));
        }
        case ParamField::SAW:   return waveform(value, part_get(pulseOf, byte, top));
        case ParamField::PULSE: return waveform(part_get(sawOf, byte, top), value);
        case ParamField::PW_SOURCE: {
            // The slider stays where it stands: by hand it has 80 steps, by the LFO or envelope 40.
            const bool byHand = byte < 0x80;
            if (value == 0) return static_cast<uint8_t>(byHand ? byte : (byte & 0x3F) << 1);
            return static_cast<uint8_t>((value == 1 ? 0x80 : 0xC0) | (byHand ? byte >> 1 : byte & 0x3F));
        }
        case ParamField::PW_AMOUNT:
            return static_cast<uint8_t>(byte < 0x80 ? value : (byte & 0xC0) | value);
        case ParamField::SUB_TYPE:
            return static_cast<uint8_t>(85 * value + std::min(byte - 85 * std::min(byte / 85, 2), value < 2 ? 84 : 85));
        case ParamField::SUB_LEVEL:
            return static_cast<uint8_t>(85 * std::min(byte / 85, 2) + value);
    }
    return byte;
}

// ─── Keys ────────────────────────────────────────────────────────────────────────────────────────

inline bool part_is_whole(const ParamPart& p) { return p.field == ParamField::BITS && p.mask == 0xFF; }

inline std::string lock_key(const synth::va::Engine& e, int param, const ParamPart& p) {
    std::string key = std::string(e.key()) + ":" + e.params[param].name;
    if (!part_is_whole(p))
        key += ":" + std::to_string(static_cast<int>(p.field)) + "." + std::to_string(p.shift) + "." +
               std::to_string(p.unit) + "." + std::to_string(p.count);
    return key;
}

// The parameter and part `key` names on engine `e`; false for another engine's key, or one this build
// does not know (it is kept in the project all the same).
inline bool lock_parse(const std::string& key, const synth::va::Engine& e, int& param, ParamPart& part) {
    const std::string engine = std::string(e.key()) + ":";
    if (key.compare(0, engine.size(), engine) != 0) return false;
    const size_t      colon = key.find(':', engine.size());
    const std::string name  = key.substr(engine.size(), colon == std::string::npos ? std::string::npos
                                                                                   : colon - engine.size());
    part  = ParamPart{};
    param = -1;
    for (int i = 0; i < e.paramCount && i < synth::va::PARAMS; ++i)
        if (name == e.params[i].name) param = i;
    if (param < 0) return false;
    if (colon == std::string::npos) return true;
    int field = 0, shift = 0, unit = 0, count = 0;
    if (std::sscanf(key.c_str() + colon + 1, "%d.%d.%d.%d", &field, &shift, &unit, &count) != 4) return false;
    if (field < 0 || field > static_cast<int>(ParamField::SUB_LEVEL) || shift < 0 || shift > 4 || unit < 1 ||
        unit > 16 || count < 0 || count > 16)
        return false;
    part = ParamPart{static_cast<ParamField>(field), shift, field == 0 ? 0xF : 0xFF, unit, count};
    return part.field != ParamField::BITS || count > 0;
}

// ─── What a step plays ───────────────────────────────────────────────────────────────────────────

// The engine bytes the changes set; a parameter outside `mask` is the instrument's.
struct StepParams {
    int      engine = -1;   // songcore::va_engine_index, or -1: no synth with a panel
    uint16_t mask   = 0;
    uint8_t  value[synth::va::PARAMS] = {};
};

inline bool phrase_has_locks(const Phrase& p) {
    for (const PhraseStep& s : p.steps)
        if (!s.locks.empty()) return true;
    return false;
}

// One step's changes on top of `out`; out.engine says which keys count.
inline void apply_locks(StepParams& out, const std::map<std::string, int>& locks) {
    const synth::va::Engine& e = synth::va::engine(out.engine);
    // Switches first: MONO's amounts read the switch beside them.
    for (const bool switches : {true, false})
        for (const auto& [key, v] : locks) {
            int       param = 0;
            ParamPart part;
            if (!lock_parse(key, e, param, part)) continue;
            const bool isSwitch = part.field != ParamField::BITS && part.field != ParamField::PW_AMOUNT &&
                                  part.field != ParamField::SUB_LEVEL;
            if (isSwitch != switches) continue;
            const uint8_t top = e.params[param].top;
            uint8_t       byte = part_set(part, out.value[param], top, v);
            if (part_is_whole(part)) byte = static_cast<uint8_t>(synth::va::snap(out.value[param], byte, top));
            out.value[param] = byte;
            out.mask |= static_cast<uint16_t>(1u << param);
        }
}

// The instrument's parameters as they are at row `step` of the phrase: every change on rows 0..step
// that is in `rows` (a bit per row that plays), over the instrument's own settings.
inline StepParams step_params(const Instrument& ins, const Phrase& phrase, int step, uint16_t rows = 0xFFFF) {
    StepParams out;
    out.engine = va_engine_index(ins.instrumentType);
    if (out.engine < 0) return out;
    const synth::va::Engine& e = synth::va::engine(out.engine);
    for (int i = 0; i < e.paramCount && i < synth::va::PARAMS; ++i)
        out.value[i] = static_cast<uint8_t>(va_value(ins, e, i));
    for (int r = 0; r <= step && r < static_cast<int>(phrase.steps.size()); ++r)
        if (rows >> r & 1) apply_locks(out, phrase.steps[static_cast<size_t>(r)].locks);
    return out;
}

// The instrument a row plays: the one of the last note at or above it, else (the phrase comes round) of
// the last note below it; -1 in a phrase with no note.
inline int step_instrument(const Phrase& phrase, int step) {
    const int n = static_cast<int>(phrase.steps.size());
    for (int i = 0; i < n; ++i) {
        const PhraseStep& s = phrase.steps[static_cast<size_t>(((step - i) % n + n) % n)];
        if (step_has_note(s)) return s.instrument;
    }
    return -1;
}

}  // namespace songcore
