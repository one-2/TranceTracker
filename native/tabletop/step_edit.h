#pragma once

// What a sequencer on the tabletop writes on a step: the gate is `KIL` (part of a step) or an OFF on a
// later row, the shift `LAT`, the chance a `CHA` that stands first and so gates the note. A command
// switched off plays as nothing: it is not read here, and never written over.

#include <array>

#include "songcore/effect_codes.h"
#include "songcore/model.h"
#include "tabletop/pattern_view.h"

namespace pt::tabletop {

inline constexpr int STEP_TICS  = 12;
inline constexpr int GATE_HOLD  = -1;   // no KIL and no OFF: the note goes on to the next
inline constexpr int CHANCE_ALL = 15;

// The column of the command of `type` that plays, or -1.
inline int fx_at(const songcore::PhraseStep& s, int type) {
    for (int i = 0; i < songcore::FX_SLOTS; ++i) {
        const songcore::FxSlot& f = s.fx[static_cast<size_t>(i)];
        if (f.type == type && !f.off) return i;
    }
    return -1;
}

// The first column with a command that plays, or -1.
inline int first_filled(const songcore::PhraseStep& s) {
    for (int i = 0; i < songcore::FX_SLOTS; ++i) {
        const songcore::FxSlot& f = s.fx[static_cast<size_t>(i)];
        if (f.type != songcore::FX_NONE && !f.off) return i;
    }
    return -1;
}

inline int fx_count(const songcore::PhraseStep& s) {
    int n = 0;
    for (const songcore::FxSlot& f : s.fx) n += f.type != songcore::FX_NONE;
    return n;
}

// A column for a new command, or -1. Never one left of a CHA that gates the note: it would gate the
// new command instead.
inline int free_fx(const songcore::PhraseStep& s) {
    const int first = first_filled(s);
    int       i     = first >= 0 && s.fx[static_cast<size_t>(first)].type == songcore::FX_CHA ? first + 1 : 0;
    for (; i < songcore::FX_SLOTS; ++i)
        if (s.fx[static_cast<size_t>(i)].type == songcore::FX_NONE) return i;
    return -1;
}

inline void clear_fx(songcore::PhraseStep& s, int type) {
    for (songcore::FxSlot& f : s.fx)
        if (f.type == type && !f.off) f = songcore::FxSlot{};
}

// The command of `type` set to `value`, in its own column or a free one. False, with `s` as it was,
// when none is free.
inline bool set_fx(songcore::PhraseStep& s, int type, int value) {
    int at = fx_at(s, type);
    if (at < 0) at = free_fx(s);
    if (at < 0) return false;
    s.fx[static_cast<size_t>(at)] = songcore::FxSlot{type, value, false};
    return true;
}

// ─── Gate ────────────────────────────────────────────────────────────────────────────────────────

// The row of the OFF that ends the note on `at`: the first row after it with a note or an OFF, when
// that is an OFF. -1: none.
inline int off_row(const songcore::Project& p, int track, int pattern, int at, int length) {
    for (int row = at + 1; row < length; ++row) {
        const songcore::PhraseStep* s = find_step(p, track, pattern, row);
        if (s && s->note != songcore::Note::EMPTY()) return songcore::note_is_off(s->note) ? row : -1;
    }
    return -1;
}

// The note's length in tics, or GATE_HOLD.
inline int gate_of(const songcore::Project& p, int track, int pattern, int at, int length) {
    const songcore::PhraseStep* s = find_step(p, track, pattern, at);
    if (!s) return GATE_HOLD;
    const int kill = fx_at(*s, songcore::FX_KILL);
    if (kill >= 0) return s->fx[static_cast<size_t>(kill)].value;
    const int off = off_row(p, track, pattern, at, length);
    return off < 0 ? GATE_HOLD : (off - at) * STEP_TICS;
}

// The most whole steps an OFF can give: it goes before the next note, inside the pattern.
inline int gate_steps(const songcore::Project& p, int track, int pattern, int at, int length) {
    const int own = off_row(p, track, pattern, at, length);
    int       row = at + 1;
    for (; row < length; ++row) {
        const songcore::PhraseStep* s = find_step(p, track, pattern, row);
        if (row != own && s && s->note != songcore::Note::EMPTY()) break;
    }
    return row - 1 - at;
}

// The next gate above (`by` > 0) or below `gate`: 1 to 11 tics, then whole steps, then HOLD.
inline int gate_next(int gate, int by, int steps) {
    const int top = steps > 0 ? steps * STEP_TICS : STEP_TICS - 1;
    if (by > 0) {
        if (gate == GATE_HOLD || gate >= top) return GATE_HOLD;
        return gate < STEP_TICS - 1 ? gate + 1 : (gate / STEP_TICS + 1) * STEP_TICS;
    }
    if (gate == GATE_HOLD || gate > top) return top;
    if (gate > STEP_TICS) return (gate - 1) / STEP_TICS * STEP_TICS;
    return gate > 1 ? gate - 1 : gate;
}

// Writes the gate of the note on `at`. `gate` is GATE_HOLD, under 12, or whole steps no more than
// gate_steps. False, with nothing written, when the step has no column for KIL.
inline bool set_gate(songcore::Project& p, int track, int pattern, int at, int length, int gate) {
    songcore::PhraseStep* s = make_step(p, track, pattern, at);
    if (!s) return false;
    const bool kills = gate >= 0 && gate < STEP_TICS;
    if (kills && fx_at(*s, songcore::FX_KILL) < 0 && free_fx(*s) < 0) return false;
    const int off = off_row(p, track, pattern, at, length);
    if (off >= 0) make_step(p, track, pattern, off)->note = songcore::Note::EMPTY();
    if (kills) return set_fx(*s, songcore::FX_KILL, gate);
    clear_fx(*s, songcore::FX_KILL);
    if (gate >= STEP_TICS) {
        songcore::PhraseStep* end = make_step(p, track, pattern, at + gate / STEP_TICS);
        if (!end) return false;
        end->note = songcore::Note::OFF();
    }
    return true;
}

// ─── Rests ───────────────────────────────────────────────────────────────────────────────────────
// A rest is silent on a TB-303 (ACID), an SH-101 (MONO) and an SQ-1 (KNOB ROW): docs/TABLETOP-AUDIT.md,
// ticket #87. An empty step lets a note ring, which is the tie. So the OFF that starts a rest is written
// with the edit that makes the rest, and playback stays the tracker's. The pattern loops, so the row
// after the last is the first.

inline bool kind_rests(DeviceKind kind) { return kind == DeviceKind::ACID || kind == DeviceKind::MONO; }

// An OFF on `row`, when the step holds no note and no OFF.
inline void put_off(songcore::Project& p, int track, int pattern, int row) {
    const songcore::PhraseStep* has = find_step(p, track, pattern, row);
    if (has && has->note != songcore::Note::EMPTY()) return;
    if (songcore::PhraseStep* s = make_step(p, track, pattern, row)) s->note = songcore::Note::OFF();
}

// A note was written on `at`: the step after it is a rest. A KIL has ended the note already.
inline void rest_after(songcore::Project& p, int track, int pattern, int at, int length) {
    const songcore::PhraseStep* s = find_step(p, track, pattern, at);
    if (s && fx_at(*s, songcore::FX_KILL) < 0 && length > 1) put_off(p, track, pattern, (at + 1) % length);
}

// The note on `at` was taken away, and its OFF goes with it. A note still ringing there ends there.
inline void rest_at(songcore::Project& p, int track, int pattern, int at, int length) {
    if (at >= length) return;
    const int own = off_row(p, track, pattern, at, length);
    for (const int row : {own, (at + 1) % length}) {
        const songcore::PhraseStep* s = row < 0 ? nullptr : find_step(p, track, pattern, row);
        if (s && songcore::note_is_off(s->note)) make_step(p, track, pattern, row)->note = songcore::Note::EMPTY();
    }
    for (int back = 1; back < length; ++back) {
        const songcore::PhraseStep* s = find_step(p, track, pattern, (at - back + length) % length);
        if (!s || s->note == songcore::Note::EMPTY()) continue;
        if (!songcore::note_is_off(s->note) && fx_at(*s, songcore::FX_KILL) < 0) put_off(p, track, pattern, at);
        return;
    }
}

// ─── Shift and chance ────────────────────────────────────────────────────────────────────────────

inline int shift_of(const songcore::PhraseStep& s) {
    const int at = fx_at(s, songcore::FX_LAT);
    return at < 0 ? 0 : s.fx[static_cast<size_t>(at)].value;
}

inline bool set_shift(songcore::PhraseStep& s, int tics) {
    if (tics > 0) return set_fx(s, songcore::FX_LAT, tics);
    clear_fx(s, songcore::FX_LAT);
    return true;
}

// The CHA that gates the note, or -1.
inline int chance_at(const songcore::PhraseStep& s) {
    const int at = first_filled(s);
    return at >= 0 && s.fx[static_cast<size_t>(at)].type == songcore::FX_CHA ? at : -1;
}

// 0 (never) to 15 (always).
inline int chance_of(const songcore::PhraseStep& s) {
    const int at = chance_at(s);
    return at < 0 ? CHANCE_ALL : s.fx[static_cast<size_t>(at)].value >> 4 & 0xF;
}

// The right digit of a CHA gates the command after it: a new one has F there. False, with `s` as it
// was, when FX1 holds what cannot move.
inline bool set_chance(songcore::PhraseStep& s, int chance) {
    const int at = chance_at(s);
    if (at >= 0) {
        songcore::FxSlot& f = s.fx[static_cast<size_t>(at)];
        const int right = f.value & 0xF;
        if (chance == CHANCE_ALL && right == CHANCE_ALL) f = songcore::FxSlot{};
        else f.value = chance << 4 | right;
        return true;
    }
    if (chance == CHANCE_ALL) return true;
    if (fx_at(s, songcore::FX_CHA) >= 0) return false;
    songcore::FxSlot& first = s.fx[0];
    if (first.type != songcore::FX_NONE) {
        // Only a command the tabletop shows moves over: a slide, a gate or a shift.
        const bool slide = first.type == songcore::FX_LEG && first.value == 0;
        if (first.off || (!slide && first.type != songcore::FX_KILL && first.type != songcore::FX_LAT))
            return false;
        int to = 1;
        while (to < songcore::FX_SLOTS && s.fx[static_cast<size_t>(to)].type != songcore::FX_NONE) ++to;
        if (to == songcore::FX_SLOTS) return false;
        s.fx[static_cast<size_t>(to)] = first;
    }
    first = songcore::FxSlot{songcore::FX_CHA, chance << 4 | CHANCE_ALL, false};
    return true;
}

// ─── Chord ───────────────────────────────────────────────────────────────────────────────────────

inline constexpr int CHORD_NONE = -1, CHORD_TOP = 15;   // and 0..15, the shapes of songcore/chords.h

inline int chord_of(const songcore::PhraseStep& s) {
    const int at = fx_at(s, songcore::FX_CHD);
    return at < 0 ? CHORD_NONE : s.fx[static_cast<size_t>(at)].value >> 4 & 0xF;
}

// Keeps the layout (inversion) a CHD already has. False, with `s` as it was, when no column is free.
inline bool set_chord(songcore::PhraseStep& s, int shape) {
    if (shape == CHORD_NONE) {
        clear_fx(s, songcore::FX_CHD);
        return true;
    }
    const int at     = fx_at(s, songcore::FX_CHD);
    const int layout = at < 0 ? 0 : s.fx[static_cast<size_t>(at)].value & 0xF;
    return set_fx(s, songcore::FX_CHD, shape << 4 | layout);
}

// A command a sequencer writes. The arpeggio writes over a step only when it holds no other.
inline bool sequencer_writes(const songcore::FxSlot& f) {
    if (f.off) return false;
    for (const int mine : {songcore::FX_NONE, songcore::FX_LEG, songcore::FX_KILL, songcore::FX_LAT,
                           songcore::FX_CHA, songcore::FX_CHD, songcore::FX_ARC, songcore::FX_ARPEGGIO, songcore::FX_REPEAT})
        if (f.type == mine) return true;
    return false;
}

}  // namespace pt::tabletop
