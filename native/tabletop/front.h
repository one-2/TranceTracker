#pragma once

// A device's knobs by number, as a fader on the case names them: a synth's by their place on its panel,
// then its two macro knobs; CRATE's by pad, then place. BOOM has none.
//
// And the macro knobs: each moves some of its device's knobs together.

#include <algorithm>
#include <string>
#include <vector>

#include "songcore/model.h"
#include "tabletop/crate.h"
#include "tabletop/rig.h"
#include "tabletop/synth.h"
#include "ui/modules/instrument_editor.h"   // filter_types

namespace pt::tabletop {

inline constexpr int KNOB_PER_PAD = 8;   // a CRATE knob is pad * this + its place
inline constexpr int KNOB_MACRO = 100;   // and macro knob m is this + m

// ─── Macro knobs ─────────────────────────────────────────────────────────────────────────────────

inline int knob_low(const Knob& k) { return std::min(k.def, 0); }   // -1 where a CC can send nothing

// What a target's knob stands at when its macro is at `at`, 0..255.
inline int macro_value(const MacroTarget& t, int at) {
    return t.from + ((t.to - t.from) * at + (t.to >= t.from ? 127 : -127)) / 255;
}

// The targets a saved table may hold that are no knob of the device.
inline void check_macros(Rig& rig) {
    for (int k = 0; k < rig.count; ++k) {
        Device& d = rig.device[k];
        for (Macro& m : d.macro) {
            int kept = 0;
            for (int i = 0; i < m.count; ++i)
                if (has_macros(d.kind) && m.target[i].knob >= 0 && m.target[i].knob < knob_count(d.kind))
                    m.target[kept++] = m.target[i];
            m.count = kept;
        }
    }
}

// Sets the macro's knobs on the device's instrument. A CC knob with no CC picked stays as it is.
inline void apply_macro(songcore::Instrument& ins, DeviceKind kind, const Macro& m) {
    for (int i = 0; i < m.count; ++i) {
        const MacroTarget& t = m.target[i];
        const Knob         k = knob_at(ins, kind, t.knob);
        if (k.field >= Field::CC_A && knob_cc(ins, k.field) < 0) continue;
        int want = std::clamp(macro_value(t, m.value), knob_low(k), k.top);
        if (want != k.value && k.field == Field::VA)
            want = synth::va::snap(k.value, want, static_cast<uint8_t>(k.top));
        if (want != k.value) set_knob(ins, kind, t.knob, want);
    }
}

// A knob's value as the panel writes it.
inline std::string knob_words(const Knob& k, int value) {
    if (k.field == Field::FILTER)
        return pt::ui::filter_types()[static_cast<size_t>(std::clamp(value, 0, k.top))];
    return value < 0 ? std::string("--") : songcore::hex2(value);
}

// ─── A device's knobs ────────────────────────────────────────────────────────────────────────────

inline std::vector<int> device_knobs(const Device& d) {
    std::vector<int> out;
    if (d.kind == DeviceKind::CRATE) {
        for (int pad = 0; pad < CRATE_PADS; ++pad)
            for (int k = 0; k < static_cast<int>(CrateKnob::SAMPLE); ++k) out.push_back(pad * KNOB_PER_PAD + k);
    } else if (d.kind != DeviceKind::DRUM) {
        for (int i = 0; i < knob_count(d.kind); ++i) out.push_back(i);
        for (int m = 0; m < MACROS; ++m) out.push_back(KNOB_MACRO + m);
    }
    return out;
}

inline bool has_knob(const Device& d, int knob) {
    const std::vector<int> all = device_knobs(d);
    return std::find(all.begin(), all.end(), knob) != all.end();
}

}  // namespace pt::tabletop
