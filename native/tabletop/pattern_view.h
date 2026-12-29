#pragma once

// The tabletop's view of the song (docs/TABLETOP.md, section 3). Pattern n is SONG row n-1, a track's
// cell is one chain, and the chain's filled rows are blocks of 16 steps. It owns no notes and draws
// nothing: every step is in a phrase.

#include "songcore/model.h"
#include "songcore/traversal.h"

namespace pt::tabletop {

inline constexpr int PATTERNS = 8;
inline constexpr int BLOCK    = 16;   // steps of one phrase
inline constexpr int BLOCKS   = 4;    // phrases of one pattern
inline constexpr int ALL_STEPS = BLOCK * BLOCKS;

inline bool step_is_blank(const songcore::PhraseStep& s) {
    if (s.note != songcore::Note::EMPTY()) return false;
    for (const songcore::FxSlot& f : s.fx)
        if (f.type != songcore::FX_NONE) return false;
    return true;
}

// Untouched, every column: what a free phrase is.
inline bool phrase_is_fresh(const songcore::Phrase& p) {
    const songcore::PhraseStep fresh;
    for (const songcore::PhraseStep& s : p.steps)
        if (!step_is_blank(s) || s.instrument != fresh.instrument || s.volume != fresh.volume) return false;
    return true;
}

// The chain row of the chain's `block`th filled row, or -1.
inline int block_row(const songcore::Chain& chain, int block) {
    for (int row = 0; row < songcore::CHAIN_ROWS; ++row)
        if (!songcore::chain_is_empty(chain, row) && block-- == 0) return row;
    return -1;
}

// The phrase that holds `step` of (track, pattern), or -1.
inline int step_phrase(const songcore::Project& p, int track, int pattern, int step) {
    const int chain = songcore::chain_at(p, track, pattern);
    if (chain < 0 || step < 0 || step >= ALL_STEPS) return -1;
    const int row = block_row(p.chains[static_cast<size_t>(chain)], step / BLOCK);
    const int id  = row < 0 ? -1 : songcore::phrase_at(p, chain, row);
    return id < static_cast<int>(p.phrases.size()) ? id : -1;
}

// The step as it is, or null where the pattern has no phrase for it.
inline const songcore::PhraseStep* find_step(const songcore::Project& p, int track, int pattern, int step) {
    const int id = step_phrase(p, track, pattern, step);
    return id < 0 ? nullptr : &p.phrases[static_cast<size_t>(id)].steps[static_cast<size_t>(step % BLOCK)];
}

// A chain no SONG cell names and no row of which is filled or transposed; -1 when none is left.
inline int free_chain(const songcore::Project& p) {
    std::vector<bool> used(p.chains.size(), false);
    for (const songcore::Track& t : p.tracks)
        for (const int ref : t.chainRefs)
            if (ref >= 0 && ref < static_cast<int>(used.size())) used[static_cast<size_t>(ref)] = true;
    for (size_t i = 0; i < p.chains.size(); ++i) {
        bool blank = !used[i];
        for (int row = 0; blank && row < songcore::CHAIN_ROWS; ++row)
            blank = songcore::chain_is_empty(p.chains[i], row) &&
                    (row >= static_cast<int>(p.chains[i].transposeValues.size()) ||
                     p.chains[i].transposeValues[static_cast<size_t>(row)] == 0);
        if (blank) return static_cast<int>(i);
    }
    return -1;
}

// An untouched phrase no chain names; -1 when none is left.
inline int free_phrase(const songcore::Project& p) {
    std::vector<bool> used(p.phrases.size(), false);
    for (const songcore::Chain& c : p.chains)
        for (const int ref : c.phraseRefs)
            if (ref >= 0 && ref < static_cast<int>(used.size())) used[static_cast<size_t>(ref)] = true;
    for (size_t i = 0; i < p.phrases.size(); ++i)
        if (!used[i] && phrase_is_fresh(p.phrases[i])) return static_cast<int>(i);
    return -1;
}

// A writable step. Where the pattern has none it takes a free chain and free phrases. Null, with the
// song unchanged, when the pool is full.
inline songcore::PhraseStep* make_step(songcore::Project& p, int track, int pattern, int step) {
    if (track < 0 || track >= static_cast<int>(p.tracks.size()) || pattern < 0 ||
        pattern >= PATTERNS || step < 0 || step >= ALL_STEPS)
        return nullptr;
    int chainId = songcore::chain_at(p, track, pattern);
    const bool newChain = chainId < 0;
    if (newChain && (chainId = free_chain(p)) < 0) return nullptr;

    songcore::Chain& chain = p.chains[static_cast<size_t>(chainId)];
    const songcore::Chain before = chain;
    while (block_row(chain, step / BLOCK) < 0) {
        int last = -1;
        for (int row = 0; row < songcore::CHAIN_ROWS; ++row)
            if (!songcore::chain_is_empty(chain, row)) last = row;
        const int phrase = free_phrase(p);
        if (phrase < 0 || last + 1 >= songcore::CHAIN_ROWS) {
            chain = before;
            return nullptr;
        }
        chain.phraseRefs[static_cast<size_t>(last + 1)] = phrase;
    }
    if (newChain) {
        std::vector<int>& refs = p.tracks[static_cast<size_t>(track)].chainRefs;
        if (static_cast<int>(refs.size()) <= pattern) refs.resize(static_cast<size_t>(pattern) + 1, -1);
        refs[static_cast<size_t>(pattern)] = chainId;
    }
    const int id = step_phrase(p, track, pattern, step);
    return id < 0 ? nullptr : &p.phrases[static_cast<size_t>(id)].steps[static_cast<size_t>(step % BLOCK)];
}

// How many SONG cells play the phrase `id`: an edit changes them all.
inline int phrase_uses(const songcore::Project& p, int id) {
    int uses = 0;
    for (const songcore::Track& t : p.tracks)
        for (const int ref : t.chainRefs) {
            if (ref < 0 || ref >= static_cast<int>(p.chains.size())) continue;
            const songcore::Chain& c = p.chains[static_cast<size_t>(ref)];
            for (const int phrase : c.phraseRefs)
                if (phrase == id) ++uses;
        }
    return uses;
}

}  // namespace pt::tabletop
