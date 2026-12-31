#pragma once

// SWING: how late every second 16th of a device comes. The song holds it as the track groove: a `GRV`
// on step 1 of each pattern, pointing at a groove with the tracker's own 16TH steps. 50 is straight.

#include "songcore/groove_bank.h"
#include "tabletop/pattern_view.h"
#include "tabletop/rig.h"
#include "tabletop/step_edit.h"

namespace pt::tabletop {

// The knob's places, as the factory bank orders them: rung 0 is STRAIGHT, then 16TH 54 to 16TH 75.
inline constexpr int SWING_PERCENT[] = {50, 54, 58, 62, 66, 71, 75};
inline constexpr int SWING_RUNGS     = 7;

// The rung of a groove, or -1: a groove of the user's own.
inline int swing_rung(const songcore::Groove& g) {
    const int i = songcore::groove_bank_index_by_steps(g);
    return i < SWING_RUNGS ? i : -1;
}

// The GRV on step 1 of (track, pattern), or -1.
inline int swing_groove_at(const songcore::Project& p, int track, int pattern) {
    const songcore::PhraseStep* s = find_step(p, track, pattern, 0);
    const int at = s ? fx_at(*s, songcore::FX_GRV) : -1;
    return at < 0 ? -1 : s->fx[static_cast<size_t>(at)].value;
}

// The swing of the device on `pattern`: a rung, or -1 for another groove.
inline int device_swing(const songcore::Project& p, const Device& d, int pattern) {
    for (int i = 0; i < d.trackCount; ++i) {
        const int id = swing_groove_at(p, d.tracks[i], pattern);
        if (id >= 0 && id < static_cast<int>(p.grooves.size())) return swing_rung(p.grooves[static_cast<size_t>(id)]);
    }
    return 0;
}

// A groove slot that plays `rung`: one that does already, else an unused one, filled. -1: none.
// Groove 0 is every track's start, so it is taken only when it is straight and straight is wanted.
inline int swing_slot(songcore::Project& p, int rung) {
    const int n = std::min(static_cast<int>(p.grooves.size()), 128);
    for (int i = rung == 0 ? 0 : 1; i < n; ++i)
        if (swing_rung(p.grooves[static_cast<size_t>(i)]) == rung) return i;
    std::vector<bool> used(static_cast<size_t>(n), false);
    const auto mark = [&](const songcore::FxSlots& fx) {
        for (const songcore::FxSlot& f : fx)
            if (f.type == songcore::FX_GRV && f.value >= 0 && f.value < n) used[static_cast<size_t>(f.value)] = true;
    };
    for (const songcore::Phrase& ph : p.phrases)
        for (const songcore::PhraseStep& s : ph.steps) mark(s.fx);
    for (const songcore::Table& t : p.tables)
        for (const songcore::TableRow& r : t.rows) mark(r.fx);
    for (int i = n - 1; i > 0; --i) {
        songcore::Groove& g = p.grooves[static_cast<size_t>(i)];
        if (used[static_cast<size_t>(i)] || !g.name.empty() || g.steps != songcore::Groove(i).steps) continue;
        songcore::groove_apply_bank(g, rung);
        return i;
    }
    return -1;
}

// The GRV on a step 1: where it is, else in the last column, which leaves FX1 for a chance.
inline void put_swing(songcore::PhraseStep& s, int slot) {
    if (fx_at(s, songcore::FX_GRV) < 0 && s.fx.back().type == songcore::FX_NONE)
        s.fx.back() = songcore::FxSlot{songcore::FX_GRV, slot, false};
    else
        set_fx(s, songcore::FX_GRV, slot);
}

enum class SwingError { NONE, NO_TRACK, STEP_FULL, NO_GROOVE, NO_PHRASE };

// Every pattern of the device's tracks gets `rung`, so a pattern change keeps it. `pattern` is the one
// on the panel: it gets the command even while it is empty. All or nothing.
inline SwingError set_device_swing(songcore::Project& p, const Device& d, int pattern, int rung) {
    if (d.trackCount == 0) return SwingError::NO_TRACK;
    bool shown = false;
    for (int i = 0; i < d.trackCount; ++i) shown = shown || songcore::chain_at(p, d.tracks[i], pattern) >= 0;
    if (!shown && (free_chain(p) < 0 || free_phrase(p) < 0)) return SwingError::NO_PHRASE;
    for (int i = 0; i < d.trackCount; ++i)
        for (int k = 0; k < PATTERNS; ++k)
            if (const songcore::PhraseStep* s = find_step(p, d.tracks[i], k, 0))
                if (fx_at(*s, songcore::FX_GRV) < 0 && s->fx.back().type != songcore::FX_NONE && free_fx(*s) < 0)
                    return SwingError::STEP_FULL;
    const int slot = swing_slot(p, rung);
    if (slot < 0) return SwingError::NO_GROOVE;
    if (!shown) make_step(p, d.tracks[0], pattern, 0);
    for (int i = 0; i < d.trackCount; ++i)
        for (int k = 0; k < PATTERNS; ++k)
            if (songcore::chain_at(p, d.tracks[i], k) >= 0 && step_phrase(p, d.tracks[i], k, 0) >= 0)
                put_swing(*make_step(p, d.tracks[i], k, 0), slot);
    return SwingError::NONE;
}

}  // namespace pt::tabletop
