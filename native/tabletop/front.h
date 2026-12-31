#pragma once

// The knobs on the table's front: each turns one knob of a device. A synth's knobs are numbered by
// their place on its panel; CRATE's by pad, then place. BOOM has none.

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

inline std::vector<int> device_knobs(const Device& d) {
    std::vector<int> out;
    if (d.kind == DeviceKind::CRATE) {
        for (int pad = 0; pad < CRATE_PADS; ++pad)
            for (int k = 0; k < static_cast<int>(CrateKnob::SAMPLE); ++k) out.push_back(pad * KNOB_PER_PAD + k);
    } else if (d.kind != DeviceKind::DRUM) {
        for (int i = 0; i < knob_count(d.kind); ++i) out.push_back(i);
    }
    return out;
}

inline bool has_knob(const Device& d, int knob) {
    const std::vector<int> all = device_knobs(d);
    return std::find(all.begin(), all.end(), knob) != all.end();
}

inline bool front_connected(const Rig& rig, const FrontKnob& f) {
    return f.device >= 0 && f.device < rig.count && has_knob(rig.device[f.device], f.knob);
}

// What a front knob shows of the knob it turns.
struct KnobFace {
    std::string owner;   // the device: "POLY"; "CRATE PAD1"; with its track when there are two
    std::string name;    // "CUT"
    std::string value;   // "80"
    double      turn = 0;   // of the knob drawn, 0..1
};

inline KnobFace knob_face_of(const songcore::Project& p, const Rig& rig, const FrontKnob& f) {
    KnobFace    out;
    const Device& d = rig.device[f.device];
    out.owner = kind_def(d.kind).name;
    const songcore::Instrument fresh;
    const auto instrument = [&](int id) -> const songcore::Instrument& {
        return id >= 0 ? p.instruments[static_cast<size_t>(id)] : fresh;
    };
    if (d.kind == DeviceKind::CRATE) {
        const int       pad  = f.knob / KNOB_PER_PAD;
        const CrateKnob knob = static_cast<CrateKnob>(f.knob % KNOB_PER_PAD);
        const int       v    = crate_value(instrument(d.pads[pad]), knob);
        out.owner += " PAD" + std::to_string(pad + 1);
        out.name  = CRATE_KNOB_NAMES[static_cast<int>(knob)];
        out.value = knob != CrateKnob::TUNE ? songcore::hex2(v) : (v > 0 ? "+" : "") + std::to_string(v);
        out.turn  = knob == CrateKnob::TUNE ? (v + CRATE_TUNE) / (2.0 * CRATE_TUNE) : v / 255.0;
        return out;
    }
    for (int k = 0; k < rig.count; ++k)
        if (k != f.device && rig.device[k].kind == d.kind) {
            out.owner += d.trackCount > 0 ? " T" + std::to_string(d.tracks[0] + 1) : "";
            break;
        }
    const Knob k = knob_at(instrument(d.instrument), d.kind, f.knob);
    out.name  = k.name;
    out.value = k.field == Field::FILTER ? pt::ui::filter_types()[static_cast<size_t>(k.value)]
                : k.value < 0            ? std::string("--")
                                         : songcore::hex2(k.value);
    out.turn  = static_cast<double>(std::max(k.value, 0)) / k.top;
    return out;
}

}  // namespace pt::tabletop
