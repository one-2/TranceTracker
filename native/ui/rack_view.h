#pragma once

// The panel's instrument with a phrase's parameter changes at one step over its own settings, for what
// the panel shows and edits while a step is on it (PARAM's, or the one a take is at).

#include <cstdint>

#include "songcore/param_lock.h"
#include "ui/modules/rack.h"

namespace pt::ui {

inline songcore::Instrument rack_view(const songcore::Instrument& ins, const songcore::Phrase& phrase, int step) {
    songcore::Instrument         view = ins;
    const songcore::StepParams   sp   = songcore::step_params(ins, phrase, step);
    if (sp.engine < 0) return view;
    const synth::va::Engine& e = synth::va::engine(sp.engine);
    for (int i = 0; i < e.paramCount && i < synth::va::PARAMS; ++i)
        if (sp.mask >> i & 1) view.va[e.key()].params[e.params[i].name] = sp.value[i];
    return view;
}

// A bit per control of the instrument's panel that row `step` changes.
inline uint64_t rack_marks(const songcore::Instrument& ins, const songcore::Phrase& phrase, int step) {
    const int va = songcore::va_engine_index(ins.instrumentType);
    uint64_t  out = 0;
    if (va < 0) return out;
    const auto& locks = phrase.steps[static_cast<size_t>(step)].locks;
    for (int i = 0; !locks.empty() && i < rack_panel(va).controlCount && i < 64; ++i)
        if (locks.count(rack_key(va, i))) out |= uint64_t{1} << i;
    return out;
}

}  // namespace pt::ui
