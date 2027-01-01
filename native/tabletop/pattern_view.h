#pragma once

// The tabletop's view of the song (docs/TABLETOP.md, section 3). Pattern n is SONG row n-1, a track's
// cell is one chain, and the chain's filled rows are blocks of 16 steps. It owns no notes and draws
// nothing: every step is in a phrase.

#include <vector>

#include "songcore/effect_codes.h"
#include "songcore/groove_bank.h"
#include "songcore/model.h"
#include "songcore/traversal.h"

namespace pt::tabletop {

inline constexpr int PATTERNS = 8;
inline constexpr int BLOCK    = 16;   // steps of one phrase
inline constexpr int LENGTH_BIG = 8;   // LEN: A with up or down
inline constexpr int BLOCKS   = 4;    // phrases of one pattern
inline constexpr int ALL_STEPS = BLOCK * BLOCKS;

inline bool step_is_blank(const songcore::PhraseStep& s) {
    if (s.note != songcore::Note::EMPTY() || s.hits != 0) return false;   // hits: a waiting accent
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

// A new pattern of a swung track swings too: it takes the swing GRV (swing.h) another pattern has.
inline void inherit_swing(songcore::Project& p, int track, int pattern) {
    const int id = step_phrase(p, track, pattern, 0);
    for (int k = 0; id >= 0 && k < PATTERNS; ++k) {
        const songcore::PhraseStep* from = k == pattern ? nullptr : find_step(p, track, k, 0);
        if (!from) continue;
        for (const songcore::FxSlot& f : from->fx)
            if (f.type == songcore::FX_GRV && !f.off && f.value >= 0 && f.value < static_cast<int>(p.grooves.size()) &&
                songcore::groove_bank_index_by_steps(p.grooves[static_cast<size_t>(f.value)]) >= 0) {
                p.phrases[static_cast<size_t>(id)].steps[0].fx.back() = f;
                return;
            }
    }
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
        inherit_swing(p, track, pattern);
    }
    const int id = step_phrase(p, track, pattern, step);
    return id < 0 ? nullptr : &p.phrases[static_cast<size_t>(id)].steps[static_cast<size_t>(step % BLOCK)];
}

// ─── Length ──────────────────────────────────────────────────────────────────────────────────────
// A pattern of 1..64 steps is 1..4 phrases; `HOP 00` on the row after the last step ends a shorter
// last one.

// The phrases length takes off a pattern, by track, pattern and block: a longer length brings them
// back. Held while the popup is open.
struct Stash {
    int phrase[8][PATTERNS][BLOCKS];
    Stash() {
        for (auto& t : phrase)
            for (auto& p : t)
                for (int& b : p) b = -1;
    }
};

inline bool is_hop(const songcore::FxSlot& f) { return f.type == songcore::FX_HOP && !f.off; }

// The rows of the phrase that play: up to its first HOP.
inline int played_rows(const songcore::Phrase& ph) {
    for (int row = 0; row < BLOCK && row < static_cast<int>(ph.steps.size()); ++row)
        for (const songcore::FxSlot& f : ph.steps[static_cast<size_t>(row)].fx)
            if (is_hop(f)) return row;
    return BLOCK;
}

inline int block_count(const songcore::Chain& chain) {
    int n = 0;
    for (int row = 0; row < songcore::CHAIN_ROWS; ++row)
        if (!songcore::chain_is_empty(chain, row)) ++n;
    return n;
}

// The steps the cell (track, pattern) plays; 0 where it has no chain. Over 64 counts as 64.
inline int cell_length(const songcore::Project& p, int track, int pattern) {
    const int chain = songcore::chain_at(p, track, pattern);
    if (chain < 0) return 0;
    int steps = 0;
    for (int row = 0; row < songcore::CHAIN_ROWS; ++row) {
        const int id = songcore::phrase_at(p, chain, row);
        if (id >= 0 && id < static_cast<int>(p.phrases.size())) steps += played_rows(p.phrases[static_cast<size_t>(id)]);
    }
    return steps < ALL_STEPS ? steps : ALL_STEPS;
}

// Does `step` of the cell sound? A cell without a chain has no end of its own.
inline bool step_heard(const songcore::Project& p, int track, int pattern, int step) {
    if (songcore::chain_at(p, track, pattern) < 0) return true;
    const int id = step_phrase(p, track, pattern, step);
    return id >= 0 && step % BLOCK < played_rows(p.phrases[static_cast<size_t>(id)]);
}

enum class LengthError { NONE, TOO_LONG, OWN_HOP, REPEATS, STEP_FULL, NO_PHRASE };

inline int free_phrases(const songcore::Project& p) {
    std::vector<bool> used(p.phrases.size(), false);
    for (const songcore::Chain& c : p.chains)
        for (const int ref : c.phraseRefs)
            if (ref >= 0 && ref < static_cast<int>(used.size())) used[static_cast<size_t>(ref)] = true;
    int n = 0;
    for (size_t i = 0; i < p.phrases.size(); ++i)
        if (!used[i] && phrase_is_fresh(p.phrases[i])) ++n;
    return n;
}

// Can the cell be made `length` steps long? Nothing is written. `needs` gets the new phrases it takes,
// at most.
inline LengthError check_length(const songcore::Project& p, int track, int pattern, int length,
                                const Stash& stash, int& needs) {
    needs = 0;
    const int chainId = songcore::chain_at(p, track, pattern);
    const int blocks = (length + BLOCK - 1) / BLOCK, end = length - (blocks - 1) * BLOCK;
    if (chainId < 0) {
        needs = blocks;
        return free_chain(p) < 0 ? LengthError::NO_PHRASE : LengthError::NONE;
    }
    const songcore::Chain& chain = p.chains[static_cast<size_t>(chainId)];
    const int have = block_count(chain);
    if (have > BLOCKS) return LengthError::TOO_LONG;
    needs = blocks > have ? blocks - have : 0;
    for (int b = 0; b < blocks && b < have; ++b) {
        const int id = songcore::phrase_at(p, chainId, block_row(chain, b));
        if (id < 0 || id >= static_cast<int>(p.phrases.size())) continue;
        for (const songcore::PhraseStep& s : p.phrases[static_cast<size_t>(id)].steps)
            for (const songcore::FxSlot& f : s.fx)
                if (is_hop(f) && f.value != 0) return LengthError::OWN_HOP;   // not a length: the user's
    }
    if (end == BLOCK) return LengthError::NONE;                   // no HOP
    // The phrase that takes the HOP: the chain's own, the one that comes back, or a fresh one.
    const int last = blocks <= have ? songcore::phrase_at(p, chainId, block_row(chain, blocks - 1))
                                    : stash.phrase[track][pattern][blocks - 1];
    if (last < 0 || last >= static_cast<int>(p.phrases.size())) return LengthError::NONE;
    for (int b = 0; b < blocks - 1 && b < have; ++b)
        if (songcore::phrase_at(p, chainId, block_row(chain, b)) == last) return LengthError::REPEATS;
    for (const songcore::FxSlot& f : p.phrases[static_cast<size_t>(last)].steps[static_cast<size_t>(end)].fx)
        if (f.type == songcore::FX_NONE || is_hop(f)) return LengthError::NONE;
    return LengthError::STEP_FULL;
}

// Makes the cell `length` steps long. Only after `check_length` says it can.
inline void set_length(songcore::Project& p, int track, int pattern, int length, Stash& stash) {
    const int blocks = (length + BLOCK - 1) / BLOCK, end = length - (blocks - 1) * BLOCK;
    if (!make_step(p, track, pattern, 0)) return;   // the chain, where there is none
    songcore::Chain& chain = p.chains[static_cast<size_t>(songcore::chain_at(p, track, pattern))];

    for (int row = 0, b = 0; row < songcore::CHAIN_ROWS; ++row) {
        if (songcore::chain_is_empty(chain, row)) continue;
        if (b >= blocks && b < BLOCKS) stash.phrase[track][pattern][b] = chain.phraseRefs[static_cast<size_t>(row)];
        if (b >= blocks) chain.phraseRefs[static_cast<size_t>(row)] = -1;
        ++b;
    }
    for (int have = block_count(chain); have < blocks; ++have) {
        int last = -1;
        for (int row = 0; row < songcore::CHAIN_ROWS; ++row)
            if (!songcore::chain_is_empty(chain, row)) last = row;
        if (last + 1 >= songcore::CHAIN_ROWS) break;
        // The phrase this block had before, while no chain names it.
        int id = stash.phrase[track][pattern][have];
        for (const songcore::Chain& c : p.chains)
            for (const int ref : c.phraseRefs)
                if (ref == id) id = -1;
        if (id < 0 || id >= static_cast<int>(p.phrases.size())) id = free_phrase(p);
        if (id < 0) break;
        chain.phraseRefs[static_cast<size_t>(last + 1)] = id;
    }

    for (int b = 0; b < blocks; ++b) {
        const int row = block_row(chain, b);
        if (row < 0) break;
        const int id = chain.phraseRefs[static_cast<size_t>(row)];
        for (songcore::PhraseStep& s : p.phrases[static_cast<size_t>(id)].steps)
            for (songcore::FxSlot& f : s.fx)
                if (is_hop(f) && f.value == 0) f = songcore::FxSlot{};
    }
    if (end == BLOCK) return;
    const int id = step_phrase(p, track, pattern, length - 1);
    if (id < 0) return;
    for (songcore::FxSlot& f : p.phrases[static_cast<size_t>(id)].steps[static_cast<size_t>(end)].fx)
        if (f.type == songcore::FX_NONE) {
            f = songcore::FxSlot{songcore::FX_HOP, 0, false};
            return;
        }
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
