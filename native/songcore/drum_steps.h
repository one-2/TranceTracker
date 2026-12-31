#pragma once

// Which drums a phrase step holds, for one BOOM instrument, and how the panel changes that. The note
// picks one voice (C = BD … A# = CH); HIT commands name the others (effect_codes.h).

#include "effects.h"
#include "model.h"

namespace songcore {

// The voices `step` plays on instrument `id`, bit v.
inline int drum_step_mask(const PhraseStep& step, int id) {
    if (!step_has_note(step) || step.instrument != id) return 0;
    int mask = step.note.pitch < synth::drums::VOICES ? 1 << step.note.pitch : 0;
    for (const FxSlot& f : step.fx)
        if (f.type == FX_HIT && !f.off) mask |= drum_hit_mask(f.value);
    return mask;
}

// The step holds another instrument's note: the panel leaves it alone.
inline bool drum_step_taken(const PhraseStep& step, int id) { return step_has_note(step) && step.instrument != id; }

// Makes `step` play `mask` on instrument `id`. An empty step that gets drums is not accented. False,
// with the step unchanged, when the other drums need more HIT commands than the step has room for.
inline bool drum_step_set(PhraseStep& step, int id, int mask) {
    if (drum_step_taken(step, id)) return false;
    PhraseStep next = step;
    const bool had = step_has_note(step);
    for (FxSlot& f : next.fx)
        if (f.type == FX_HIT && !f.off) f = FxSlot{};
    if (mask == 0) {
        if (had) {
            next.note = Note::EMPTY();
            next.instrument = 0x00;
            next.volume = 0x7F;
        }
        step = next;
        return true;
    }
    // The note keeps its voice while that still plays; otherwise the lowest one takes it.
    int first = had ? step.note.pitch : -1;
    if (first < 0 || !(mask >> first & 1))
        for (first = 0; !(mask >> first & 1); ++first) {}
    next.note = Note{first, had ? step.note.octave : 4};
    next.instrument = id;
    if (!had) next.volume = BOOM_PLAIN_VOLUME;

    int digits[2 * FX_SLOTS], count = 0;
    for (int v = 0; v < synth::drums::VOICES; ++v)
        if (v != first && (mask >> v & 1)) {
            if (count == 2 * FX_SLOTS) return false;
            digits[count++] = v + 1;
        }
    int used = 0;
    for (FxSlot& f : next.fx) {
        if (used == count) break;
        if (f.type != FX_NONE) continue;
        const int high = digits[used++];
        const int low = used < count ? digits[used++] : 0;
        f = FxSlot{FX_HIT, high << 4 | low, false};
    }
    if (used < count) return false;
    step = next;
    return true;
}

}  // namespace songcore
