#pragma once

// A whole pattern of a device: wipe it, or copy it to an empty one. Both write the device's own tracks
// only. HOP (the length), GRV (the swing), PARAM changes, knob lanes and the commands no sequencer
// writes stay on a wipe.

#include <map>
#include <vector>

#include "songcore/knob_lane.h"
#include "tabletop/rig.h"
#include "tabletop/step_edit.h"

namespace pt::tabletop {

// Nothing on the step but a length or a swing.
inline bool step_is_unplayed(const songcore::PhraseStep& s) {
    if (s.note != songcore::Note::EMPTY() || s.hits != 0 || !s.more.empty() || !s.locks.empty()) return false;
    for (const songcore::FxSlot& f : s.fx)
        if (f.type != songcore::FX_NONE && f.type != songcore::FX_HOP && f.type != songcore::FX_GRV) return false;
    return true;
}

inline bool pattern_empty(const songcore::Project& p, const Device& d, int pattern) {
    for (int i = 0; i < d.trackCount; ++i) {
        const songcore::KnobLane* lane = songcore::find_lane(p, d.tracks[i], pattern);
        if (lane && !lane->steps.empty()) return false;   // knob changes, as PARAM changes
        const int chain = songcore::chain_at(p, d.tracks[i], pattern);
        for (int row = 0; chain >= 0 && row < songcore::CHAIN_ROWS; ++row) {
            const int id = songcore::phrase_at(p, chain, row);
            if (id < 0 || id >= static_cast<int>(p.phrases.size())) continue;
            for (const songcore::PhraseStep& s : p.phrases[static_cast<size_t>(id)].steps)
                if (!step_is_unplayed(s)) return false;
        }
    }
    return true;
}

// The first empty pattern after `from`, round to the one before it; -1: none.
inline int next_empty_pattern(const songcore::Project& p, const Device& d, int from) {
    for (int k = 1; k < PATTERNS; ++k)
        if (pattern_empty(p, d, (from + k) % PATTERNS)) return (from + k) % PATTERNS;
    return -1;
}

inline void wipe_pattern(songcore::Project& p, const Device& d, int pattern, Stash& stash) {
    for (int i = 0; i < d.trackCount; ++i) {
        const int track = d.tracks[i];
        // A longer LEN must not bring the old notes back.
        for (int& b : stash.phrase[track][pattern]) b = -1;
        const int chain = songcore::chain_at(p, track, pattern);
        for (int row = 0; chain >= 0 && row < songcore::CHAIN_ROWS; ++row) {
            const int id = songcore::phrase_at(p, chain, row);
            if (id < 0 || id >= static_cast<int>(p.phrases.size())) continue;
            for (songcore::PhraseStep& s : p.phrases[static_cast<size_t>(id)].steps) {
                songcore::PhraseStep clean;
                clean.locks = s.locks;
                for (size_t f = 0; f < s.fx.size(); ++f)
                    if (!sequencer_writes(s.fx[f])) clean.fx[f] = s.fx[f];
                s = clean;
            }
        }
    }
}

// Takes the SONG cell's chain away. A chain no other cell names is emptied, and so is a phrase of it
// that no other chain names: both are free again.
inline void drop_cell(songcore::Project& p, int track, int pattern) {
    const int chain = songcore::chain_at(p, track, pattern);
    if (chain < 0) return;
    p.tracks[static_cast<size_t>(track)].chainRefs[static_cast<size_t>(pattern)] = -1;
    for (const songcore::Track& t : p.tracks)
        for (const int ref : t.chainRefs)
            if (ref == chain) return;
    std::vector<int> ids = p.chains[static_cast<size_t>(chain)].phraseRefs;
    for (int& ref : p.chains[static_cast<size_t>(chain)].phraseRefs) ref = -1;
    for (const songcore::Chain& c : p.chains)
        for (const int ref : c.phraseRefs)
            for (int& id : ids)
                if (id == ref) id = -1;
    for (const int id : ids)
        if (id >= 0 && id < static_cast<int>(p.phrases.size()))
            p.phrases[static_cast<size_t>(id)].steps = songcore::Phrase{}.steps;
}

// Gives `to` chains and phrases of its own with what `from` holds. `to` must be empty. False, with
// nothing written, when the song has too few free ones.
inline bool copy_pattern(songcore::Project& p, const Device& d, int from, int to) {
    int phrases = 0, chains = 0;
    for (int i = 0; i < d.trackCount; ++i) {
        const int chain = songcore::chain_at(p, d.tracks[i], from);
        if (chain < 0) continue;
        ++chains;
        std::map<int, int> ids;
        for (const int id : p.chains[static_cast<size_t>(chain)].phraseRefs)
            if (id >= 0) ids[id] = 0;
        phrases += static_cast<int>(ids.size());
    }
    // free_chain names the first free one: count by taking them on a copy of the chains.
    std::vector<songcore::Chain> had = p.chains;
    int got = 0;
    for (int id; got < chains && (id = free_chain(p)) >= 0; ++got)
        p.chains[static_cast<size_t>(id)].phraseRefs[0] = 0;
    p.chains = had;
    if (got < chains || phrases > free_phrases(p)) return false;

    for (int i = 0; i < d.trackCount; ++i) {
        const int track = d.tracks[i];
        const int src   = songcore::chain_at(p, track, from);
        const int copy  = src < 0 ? -1 : free_chain(p);   // before `to` lets go of its own
        if (copy >= 0) {
            const songcore::Chain of = p.chains[static_cast<size_t>(src)];
            songcore::Chain&      c  = p.chains[static_cast<size_t>(copy)];
            std::map<int, int>    ids;   // a phrase the chain repeats is repeated in the copy
            for (size_t row = 0; row < of.phraseRefs.size() && row < c.phraseRefs.size(); ++row) {
                const int id = of.phraseRefs[row];
                if (id < 0 || id >= static_cast<int>(p.phrases.size())) continue;
                if (!ids.count(id)) {
                    const int fresh = free_phrase(p);
                    p.phrases[static_cast<size_t>(fresh)].steps = p.phrases[static_cast<size_t>(id)].steps;
                    ids[id] = fresh;
                }
                c.phraseRefs[row] = ids[id];
            }
            c.transposeValues = of.transposeValues;
        }
        drop_cell(p, track, to);
        if (const songcore::KnobLane* lane = songcore::find_lane(p, track, from)) {
            songcore::KnobLane of = *lane;   // make_lane may move the lanes
            of.pattern            = to;
            songcore::make_lane(p, track, to) = of;
        }
        if (copy < 0) continue;
        std::vector<int>& refs = p.tracks[static_cast<size_t>(track)].chainRefs;
        if (static_cast<int>(refs.size()) <= to) refs.resize(static_cast<size_t>(to) + 1, -1);
        refs[static_cast<size_t>(to)] = copy;
    }
    return true;
}

}  // namespace pt::tabletop
