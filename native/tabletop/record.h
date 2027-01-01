#pragma once

// Recording on the tabletop: what a take wrote, so that undo can put it back, and the rows a take to
// SONG goes into. Nothing here draws or plays.

#include <algorithm>
#include <cstdint>
#include <vector>

#include "songcore/effect_codes.h"
#include "songcore/knob_lane.h"
#include "songcore/model.h"
#include "tabletop/pattern_view.h"

namespace pt::tabletop {

// One thing a take wrote: a step of a phrase, a row of a chain, a SONG cell, a longer SONG column, or a
// step of a knob lane.
struct Change {
    enum Kind : uint8_t { STEP, CHAIN, CELL, COLUMN, LANE };
    Kind                 kind = STEP;
    int                  at   = 0;   // the phrase, the chain or the track (LANE: `from` is the pattern)
    int                  row  = 0;   // the step, the chain row or the SONG row
    songcore::PhraseStep before, after;   // STEP
    int                  from = -1, to = -1;   // a chain row's phrase, a SONG cell's chain; COLUMN: its length
    std::map<std::string, int> knobsBefore{}, knobsAfter{};   // LANE
};
using Take = std::vector<Change>;

inline constexpr int MAX_TAKES = 32;
inline constexpr int SONG_ROWS = 256;   // 00-FF, what SONG shows

inline bool same_step(const songcore::PhraseStep& a, const songcore::PhraseStep& b) {
    return a.note == b.note && a.instrument == b.instrument && a.volume == b.volume && a.fx == b.fx &&
           a.more == b.more && a.hits == b.hits && a.ownLane == b.ownLane && a.locks == b.locks;
}

// The song's notes before a write.
struct Snapshot {
    std::vector<songcore::Phrase> phrases;
    std::vector<std::vector<int>> chains, cells;
};

inline Snapshot snapshot(const songcore::Project& p) {
    Snapshot s;
    s.phrases = p.phrases;
    for (const songcore::Chain& c : p.chains) s.chains.push_back(c.phraseRefs);
    for (const songcore::Track& t : p.tracks) s.cells.push_back(t.chainRefs);
    return s;
}

// What differs from `was`, added to `out`.
inline void changes_since(const songcore::Project& p, const Snapshot& was, Take& out) {
    for (size_t i = 0; i < p.phrases.size() && i < was.phrases.size(); ++i)
        for (size_t row = 0; row < p.phrases[i].steps.size(); ++row) {
            const songcore::PhraseStep &a = was.phrases[i].steps[row], &b = p.phrases[i].steps[row];
            if (same_step(a, b)) continue;
            Change c;
            c.at     = static_cast<int>(i);
            c.row    = static_cast<int>(row);
            c.before = a;
            c.after  = b;
            out.push_back(c);
        }
    const auto refs = [&](Change::Kind kind, int at, const std::vector<int>& a, const std::vector<int>& b) {
        for (size_t row = 0; row < std::max(a.size(), b.size()); ++row) {
            const int from = row < a.size() ? a[row] : -1, to = row < b.size() ? b[row] : -1;
            if (from == to) continue;
            Change c;
            c.kind = kind;
            c.at   = at;
            c.row  = static_cast<int>(row);
            c.from = from;
            c.to   = to;
            out.push_back(c);
        }
    };
    for (size_t i = 0; i < p.chains.size() && i < was.chains.size(); ++i)
        refs(Change::CHAIN, static_cast<int>(i), was.chains[i], p.chains[i].phraseRefs);
    for (size_t i = 0; i < p.tracks.size() && i < was.cells.size(); ++i) {
        // Ahead of its cells, so that undo shortens the column once they are empty again.
        if (p.tracks[i].chainRefs.size() > was.cells[i].size()) {
            Change c;
            c.kind = Change::COLUMN;
            c.at   = static_cast<int>(i);
            c.from = static_cast<int>(was.cells[i].size());
            c.to   = static_cast<int>(p.tracks[i].chainRefs.size());
            out.push_back(c);
        }
        refs(Change::CELL, static_cast<int>(i), was.cells[i], p.tracks[i].chainRefs);
    }
}

// A note or an OFF anywhere in the phrase.
inline bool phrase_has_note(const songcore::Project& p, int id) {
    if (id < 0 || id >= static_cast<int>(p.phrases.size())) return false;
    for (const songcore::PhraseStep& s : p.phrases[static_cast<size_t>(id)].steps)
        if (s.note != songcore::Note::EMPTY()) return true;
    return false;
}

inline bool chain_has_note(const songcore::Project& p, int chain) {
    if (chain < 0 || chain >= static_cast<int>(p.chains.size())) return false;
    for (const int id : p.chains[static_cast<size_t>(chain)].phraseRefs)
        if (phrase_has_note(p, id)) return true;
    return false;
}

// Puts back what the take replaced, last write first. What was changed again since stays, and so does
// a chain or a phrase the take brought in that has notes from somewhere else by now.
inline void undo_take(songcore::Project& p, const Take& take) {
    for (auto c = take.rbegin(); c != take.rend(); ++c) {
        const size_t at = static_cast<size_t>(c->at), row = static_cast<size_t>(c->row);
        if (c->kind == Change::LANE) {
            songcore::KnobLane& lane = songcore::make_lane(p, c->at, c->from);
            if (lane.steps[c->row] == c->knobsAfter) lane.steps[c->row] = c->knobsBefore;
            if (lane.steps[c->row].empty()) lane.steps.erase(c->row);
            songcore::prune_lanes(p);
            continue;
        }
        if (c->kind != Change::STEP || at >= p.phrases.size() || row >= p.phrases[at].steps.size()) continue;
        if (same_step(p.phrases[at].steps[row], c->after)) p.phrases[at].steps[row] = c->before;
    }
    // The steps first: then a chain or a cell the take made is known to be empty.
    for (auto c = take.rbegin(); c != take.rend(); ++c) {
        const size_t at = static_cast<size_t>(c->at), row = static_cast<size_t>(c->row);
        if (c->kind == Change::STEP || c->kind == Change::LANE) continue;
        if (at >= (c->kind == Change::CHAIN ? p.chains.size() : p.tracks.size())) continue;
        if (c->kind == Change::COLUMN) {
            std::vector<int>& column = p.tracks[at].chainRefs;
            while (static_cast<int>(column.size()) > c->from && column.back() < 0) column.pop_back();
            continue;
        }
        std::vector<int>& refs = c->kind == Change::CHAIN ? p.chains[at].phraseRefs : p.tracks[at].chainRefs;
        if (row >= refs.size() || refs[row] != c->to) continue;
        // A take to SONG names a pattern's chain: taking the name away loses nothing.
        const bool made = c->from < 0 && row < static_cast<size_t>(PATTERNS);
        // A chain ends at its first empty row: one under a row that stays, stays too.
        const bool under = row + 1 < refs.size() && refs[row + 1] >= 0;
        if (c->kind == Change::CHAIN ? c->from < 0 && (under || phrase_has_note(p, c->to))
                                     : made && chain_has_note(p, c->to))
            continue;
        refs[row] = c->from;
    }
    // A chain the take made that now holds no note and stands in no cell is emptied whole, with the rows
    // a longer length gave it since.
    for (const Change& c : take) {
        if (c.kind != Change::CHAIN || c.row != 0 || c.from >= 0 || chain_has_note(p, c.at)) continue;
        bool used = false;
        for (const songcore::Track& t : p.tracks)
            used = used || std::count(t.chainRefs.begin(), t.chainRefs.end(), c.at) > 0;
        if (!used && c.at < static_cast<int>(p.chains.size()))
            for (int& ref : p.chains[static_cast<size_t>(c.at)].phraseRefs) ref = -1;
    }
}

// ─── The take to SONG ────────────────────────────────────────────────────────────────────────────

inline int cell_at(const songcore::Project& p, int track, int row) {
    const std::vector<int>& refs = p.tracks[static_cast<size_t>(track)].chainRefs;
    return row >= 0 && row < static_cast<int>(refs.size()) ? refs[static_cast<size_t>(row)] : -1;
}

// The row a take starts on: below the patterns and below everything in these tracks, after an empty
// row. It can be SONG_ROWS or more: then there is no room.
inline int take_row(const songcore::Project& p, const int* tracks, int count) {
    int row = PATTERNS + 1;
    for (int i = 0; i < count; ++i) {
        const std::vector<int>& refs = p.tracks[static_cast<size_t>(tracks[i])].chainRefs;
        for (int r = static_cast<int>(refs.size()) - 1; r + 2 > row; --r)
            if (refs[static_cast<size_t>(r)] >= 0) {
                row = r + 2;
                break;
            }
    }
    return row;
}

// The phrase of a muted bar: an OFF that ends the notes, and at `end` of it the pattern stops.
inline songcore::Phrase silent_phrase(int end) {
    songcore::Phrase ph;
    ph.steps[0].note = songcore::Note::OFF();
    if (end < BLOCK) ph.steps[static_cast<size_t>(end)].fx[0] = songcore::FxSlot{songcore::FX_HOP, 0, false};
    return ph;
}

// Is the chain silent and `length` steps long?
inline bool chain_is_silent(const songcore::Project& p, int chain, int length) {
    const songcore::Chain& c = p.chains[static_cast<size_t>(chain)];
    const int blocks = (length + BLOCK - 1) / BLOCK;
    for (int row = 0; row < songcore::CHAIN_ROWS; ++row) {
        const int id = songcore::phrase_at(p, chain, row);
        if (row >= blocks) {
            if (id >= 0) return false;
            continue;
        }
        if (id < 0 || id >= static_cast<int>(p.phrases.size())) return false;
        if (row < static_cast<int>(c.transposeValues.size()) && c.transposeValues[static_cast<size_t>(row)] != 0)
            return false;
        const songcore::Phrase want = silent_phrase(row + 1 < blocks ? BLOCK : length - row * BLOCK);
        for (size_t s = 0; s < want.steps.size(); ++s)
            if (!same_step(p.phrases[static_cast<size_t>(id)].steps[s], want.steps[s])) return false;
    }
    return true;
}

// A chain of `length` steps with no note: one the song has, else a new one. -1: the pool is full, and
// nothing is written.
inline int silent_chain(songcore::Project& p, int length) {
    for (size_t i = 0; i < p.chains.size(); ++i)
        if (chain_is_silent(p, static_cast<int>(i), length)) return static_cast<int>(i);
    const int chain  = free_chain(p);
    const int blocks = (length + BLOCK - 1) / BLOCK, end = length - (blocks - 1) * BLOCK;
    if (chain < 0) return -1;
    // One phrase for the full blocks, and one for a shorter last one.
    std::vector<int> ids;
    const auto put = [&](int stop) {
        const int id = free_phrase(p);
        if (id < 0) return false;
        const songcore::Phrase ph = silent_phrase(stop);
        p.phrases[static_cast<size_t>(id)].steps = ph.steps;
        ids.push_back(id);
        return true;
    };
    const bool full = blocks > 1 || end == BLOCK, shorter = end < BLOCK;
    if ((full && !put(BLOCK)) || (shorter && !put(end))) {
        for (const int id : ids) p.phrases[static_cast<size_t>(id)].steps = songcore::Phrase{}.steps;
        return -1;
    }
    for (int row = 0; row < blocks; ++row)
        p.chains[static_cast<size_t>(chain)].phraseRefs[static_cast<size_t>(row)] =
            row + 1 < blocks ? ids.front() : ids.back();
    return chain;
}

// ─── The record switch ───────────────────────────────────────────────────────────────────────────

struct Recorder {
    bool armed = false;
    bool song  = false;   // a take writes the SONG rows, not the pattern's notes
    bool loop  = false;   // goes on past the end of a loop
    bool overdub = true;  // knob lanes: a take adds to them; off: it replaces the steps it passes

    int  device  = -1;      // the device on screen as the last frame saw it, -1 none
    bool playing = false;   // and the song

    bool open   = false;   // takes.back() is the take running
    bool wrote  = false;   // and it has a note in it
    bool turned = false;   // or it changed a knob lane
    bool forward = false;  // its first note went round to the next loop: that end does not count
    bool moveOn  = false;  // step record: a key wrote the step, the cursor moves when the keys are up
    int  held    = 0;      // MIDI keys down
    int  noteTrack = -1;   // the last key recorded while playing: its OFF goes to this track
    int  noteKey = -1, noteAt = -1, notePattern = -1;

    // Where the watched tracks were last frame.
    struct Seen {
        int64_t start = -1;   // the frame their row started on
        int     step  = -1;   // the step of the pattern
        int     songRow = -1, chain = -1;
        // A take to SONG.
        int row   = -1;      // the next SONG row it writes
        int ticks = 0, muted = 0;   // of the pass running
        bool whole = false;  // the pass started at its first step
        bool done  = false;  // one loop is in
    } seen[8];   // one a track of the device

    // The knob lane: the pattern and the row count last seen, and the knobs turned since REC came on,
    // which a take that replaces holds on to.
    int      laneRow = -1, laneSeen = -1;
    uint16_t knobs = 0;
    uint8_t  knobValue[16] = {};

    std::vector<Take> takes;

    // Forget the take running; what it wrote stays, and undo still takes it back.
    void end() {
        open = wrote = turned = forward = moveOn = false;
        noteTrack = noteKey = -1;
        for (Seen& s : seen) s = Seen{};
    }
    void lane_forget() {
        laneRow = laneSeen = -1;
        knobs = 0;
    }
    void forget() {
        end();
        armed  = false;
        device = -1;
        held   = 0;
        lane_forget();
        takes.clear();
    }
};

}  // namespace pt::tabletop
