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
    mask |= step.hits & ((1 << synth::drums::VOICES) - 1);
    for (const FxSlot& f : step.fx)
        if (f.type == FX_HIT && !f.off) mask |= drum_hit_mask(f.value);
    return mask;
}

// The step holds another instrument's note: the panel leaves it alone.
inline bool drum_step_taken(const PhraseStep& step, int id) { return step_has_note(step) && step.instrument != id; }

// The accent track of the TR-808 lives in the steps: V 7F on a step with drums, and this bit of `hits`
// on a step that has none yet, so the accent may be written first.
inline constexpr int DRUM_ACCENT_WAITS = 1 << synth::drums::VOICES;

inline bool drum_step_accent(const PhraseStep& step, int id) {
    if (step_has_note(step)) return step.instrument == id && step.volume >= BOOM_ACCENT_VOLUME;
    return (step.hits & DRUM_ACCENT_WAITS) != 0;
}

// Not on a step another instrument's note holds.
inline void drum_step_set_accent(PhraseStep& step, int id, bool on) {
    if (!step_has_note(step))
        step.hits = on ? step.hits | DRUM_ACCENT_WAITS : step.hits & ~DRUM_ACCENT_WAITS;
    else if (step.instrument == id)
        step.volume = on ? BOOM_ACCENT_VOLUME : BOOM_PLAIN_VOLUME;
}

// Makes `step` play `mask` on instrument `id`. An empty step that gets drums is not accented. Drums
// that no free column holds go into `step.hits`, so a step takes every drum. False, with the step
// unchanged, when it holds another instrument's note.
inline bool drum_step_set(PhraseStep& step, int id, int mask) {
    if (drum_step_taken(step, id)) return false;
    PhraseStep next = step;
    const bool had = step_has_note(step);
    const bool accent = drum_step_accent(step, id);   // it stays while drums come and go
    for (FxSlot& f : next.fx)
        if (f.type == FX_HIT && !f.off) f = FxSlot{};
    if (mask == 0) {
        if (had) {
            next.note = Note::EMPTY();
            next.instrument = 0x00;
            next.volume = 0x7F;
        }
        next.hits = accent ? DRUM_ACCENT_WAITS : 0;
        step = next;
        return true;
    }
    // The note keeps its voice while that still plays; otherwise the lowest one takes it.
    int first = had ? step.note.pitch : -1;
    if (first < 0 || !(mask >> first & 1))
        for (first = 0; !(mask >> first & 1); ++first) {}
    next.note = Note{first, had ? step.note.octave : 4};
    next.instrument = id;
    if (!had) next.volume = accent ? BOOM_ACCENT_VOLUME : BOOM_PLAIN_VOLUME;

    int digits[synth::drums::VOICES], count = 0;
    for (int v = 0; v < synth::drums::VOICES; ++v)
        if (v != first && (mask >> v & 1)) digits[count++] = v + 1;
    int used = 0;
    for (FxSlot& f : next.fx) {
        if (used == count) break;
        if (f.type != FX_NONE) continue;
        const int high = digits[used++];
        const int low = used < count ? digits[used++] : 0;
        f = FxSlot{FX_HIT, high << 4 | low, false};
    }
    next.hits = 0;
    for (; used < count; ++used) next.hits |= 1 << (digits[used] - 1);
    step = next;
    return true;
}

}  // namespace songcore
