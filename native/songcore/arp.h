#ifndef POCKETTRACKER_SONGCORE_ARP_H
#define POCKETTRACKER_SONGCORE_ARP_H

// The arpeggio generator: a chord and one of two settings sets (after the Roland JD-08 and the
// Novation Summit) become the sixteen steps of a phrase. It writes ordinary cells, nothing plays it
// but the sequencer.
//
// Time is in tics, 12 to a step. The notes are laid out first, then put into cells with LAT (late),
// KIL (stop) and, where a step holds two notes, ARC + ARP or RPT. What the cells cannot say exactly
// is refused (`error`); what had to be rounded is named (`ArpResult::shiftExact`, `gateExact`).

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "chords.h"
#include "effect_codes.h"
#include "model.h"
#include "program.h"   // TICS_PER_STEP
#include "rng.h"

namespace songcore {

constexpr int ARP_NOTES = 8;
constexpr int ARP_PHRASE_TICS = PHRASE_ROWS * TICS_PER_STEP;

enum class ArpModel { JD08 = 0, SUMMIT = 1 };

// Note lengths. Every one divides a phrase, so a second phrase can take up where the first stops. So there
// is no 1T, no dotted length, and nothing longer than the phrase (1, a whole bar).
// ⚠️ Append only: settings.json stores the index.
struct ArpRate { const char* name; int tics; };
inline constexpr ArpRate ARP_RATES[] = {{"4", 48}, {"8", 24}, {"8T", 16}, {"16", 12}, {"16T", 8},
                                        {"32", 6}, {"4T", 32}, {"2T", 64}, {"2", 96}, {"1", 192}};
// The order each model offers them in: the JD-08's six, and for the Summit the same with 4T and the
// longer ones.
inline constexpr int ARP_JD_RATES[]     = {0, 1, 2, 3, 4, 5};
inline constexpr int ARP_SUMMIT_RATES[] = {9, 8, 7, 0, 6, 1, 2, 3, 4, 5};
inline constexpr int ARP_RATE_16TH = 3;

inline constexpr const char* ARP_JD_MODES[]  = {"UP", "DOWN", "UP.DN", "RND", "N.ODR"};
inline constexpr const char* ARP_SM_TYPES[]  = {"UP", "DOWN", "UP-DN1", "UP-DN2", "PLAYED", "RANDOM",
                                                "CHORD1", "CHORD2"};
inline constexpr int ARP_JD_UP = 0, ARP_JD_DOWN = 1, ARP_JD_UPDOWN = 2, ARP_JD_RANDOM = 3, ARP_JD_ORDER = 4;
inline constexpr int ARP_SM_UP = 0, ARP_SM_DOWN = 1, ARP_SM_UPDOWN1 = 2, ARP_SM_UPDOWN2 = 3,
                     ARP_SM_PLAYED = 4, ARP_SM_RANDOM = 5, ARP_SM_CHORD1 = 6, ARP_SM_CHORD2 = 7;

// The 33 rhythms. Not Novation's, for which no list was found. 1-3, 7-9, 12, 14 and 16 follow a
// source (docs/manual-en.md names them); the others, 13 and 19 too, are ours. One character per
// clock step: X x o start a note (volume 7F, 60, 40), - holds it, . is silent.
// ⚠️ Every group of four has a note, so no phrase of a rhythm comes out empty up to RATE 4T. At 2T, 2 and
// 1 a phrase has fewer steps: a rhythm that then leaves one without a note is refused.
inline constexpr int ARP_RHYTHM_COUNT = 33;
inline constexpr int ARP_RHYTHM_STEPS = 16;
inline constexpr const char* ARP_RHYTHMS[ARP_RHYTHM_COUNT] = {
    "X---X---X---X---", "X-X-X-X-X-X-X-X-", "XXXXXXXXXXXXXXXX", "X---X---X-X-X---",
    "X-X-X---X-X-X---", "X---X-X-X---X-X-", "X-XXXXX-XXXXXXXX", ".XXX.XXX.XXX.XXX",
    "..XX..XX..XX..XX", "X-XXX---X-XXX---", "X.X.X.X.X.X.X.X.", "..X-..X-..X-..X-",
    "X--X--X-X--X--X-", "X--X--X--X--X--X", "XX-XX-XX-XX-XX-X", "XxXxXxXxXxXxXxXx",
    "X-o-X-o-X-o-X-o-", "o-X-o-X-o-X-o-X-", "XooXooXoXooXooXo", "X--oX--oX--oX-oo",
    "X.xx.x.X.xx.X.x.", "X..X..X...X.X...", "X.X..X.X..X.X..X", "XX.XX.XX.XX.XX.X",
    "X--.X--.X--.X-X.", ".X.X.X.X.X.X.X.X", "X..xX..xX..xX.xx", "XxX.XxX.XxX.XxXx",
    "X-----X---X---X-", "o.o.X.o.o.o.X.o.", "X-xx..Xx-.xX.x.x", "XoXxoXoXxoXoXxoX",
    "X.oxX.ox.Xo.xXox",
};

struct ArpSettings {
    // The chord in the order it was entered: MIDI notes, -1 = an empty cell.
    std::array<int, ARP_NOTES> notes      = {-1, -1, -1, -1, -1, -1, -1, -1};
    std::array<int, ARP_NOTES> velocities = {0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F};
    int instrument = 0;
    int seed       = 1;   // 00-FF: what RND, RANDOM and CHANCE draw from
    int start      = 0;   // the note of the pattern the phrase begins on; may be negative

    // The defaults are a trance arpeggio: UP, 16ths, two octaves, half-length notes.
    // JD-08
    int jdRate       = ARP_RATE_16TH;
    int jdMode       = ARP_JD_UP;
    int jdShuffle    = 0;     // -100..100 %
    int jdShuffle8th = 0;     // 0 = 16th, 1 = 8th
    int jdOct        = 1;     // -3..3
    int jdTranspose  = 0;     // -36..36
    int jdDuration   = 50;    // 0..100 %
    int jdVelocity   = 0;     // 0 = REAL, else 1..127

    // Summit
    int smType    = ARP_SM_UP;
    int smRhythm  = 16;    // 1..33
    int smOctaves = 2;     // 1..6
    int smGate    = 63;    // 0..127
    int smSwing   = 50;    // 20..80
    int smRate    = ARP_RATE_16TH;
    int smPlayed  = 0;     // VEL MODE: 0 = RHYTHM, 1 = PLAYED
    int smChance  = 100;   // 0..100 %
};

struct ArpNote {
    int tic      = 0;    // from the top of the phrase
    int length   = 0;    // tics it sounds
    int midi     = 0;
    int velocity = 0x7F;
    int chord    = -1;   // a CHD byte, or -1
    bool runsOn  = false;   // its rhythm note runs on into the next phrase
};

struct ArpResult {
    std::array<PhraseStep, PHRASE_ROWS> steps{};
    std::vector<ArpNote> notes;          // what the steps play
    const char* error = nullptr;         // why the phrase cannot be written (22 characters at most)
    int  addedNote  = -1;                // the MIDI note CHD plays on top of the chord, or -1
    bool restHeld   = false;             // the phrase opens on a rest that no cell can silence
    bool oldVolume  = false;             // the first note plays at the volume of the note before it
    int  used       = 0;                 // notes of the pattern this phrase takes
    int  usedBefore = 0;                 // …and the phrase before it: the step back
    int  shiftTics  = 0;                 // SHUFFLE / SWING: how late the upbeats are
    bool shiftExact = true;
    int  gateTics   = 0;                 // the first note's length
    bool gateExact  = true;              // every note's length is what the percentage says
};

inline bool arp_has_notes(const ArpSettings& s) {
    for (int n : s.notes)
        if (n >= 0) return true;
    return false;
}

inline bool arp_chord_type(ArpModel m, const ArpSettings& s) {
    return m == ArpModel::SUMMIT && (s.smType == ARP_SM_CHORD1 || s.smType == ARP_SM_CHORD2);
}

namespace arp_detail {

// Rounds half away from zero; `exact` drops to false when anything was dropped.
inline int ratio(int a, int b, bool* exact) {
    if (exact && a % b != 0) *exact = false;
    return a >= 0 ? (a * 2 + b) / (b * 2) : -((-a * 2 + b) / (b * 2));
}
inline int floor_mod(int a, int b) { return ((a % b) + b) % b; }

struct Tone { int midi; int velocity; };

// A draw that depends only on the seed and the note's place in the pattern, so a second phrase draws
// on from the first.
inline int draw(int seed, int stream, int index, int bound) {
    Rng r((static_cast<uint64_t>(stream) << 48) ^ (static_cast<uint64_t>(seed & 0xFF) << 32) ^
          static_cast<uint32_t>(index));
    return r.next_int(bound);
}

inline void sort_unique(std::vector<Tone>& v) {
    for (size_t i = 1; i < v.size(); ++i)
        for (size_t j = i; j > 0 && v[j - 1].midi > v[j].midi; --j) {
            const Tone t = v[j]; v[j] = v[j - 1]; v[j - 1] = t;
        }
    size_t n = 0;
    for (size_t i = 0; i < v.size(); ++i)
        if (n == 0 || v[n - 1].midi != v[i].midi) v[n++] = v[i];
    v.resize(n);
}

// Up, then back down; `ends` says whether the lowest and highest sound twice.
inline std::vector<Tone> up_down(const std::vector<Tone>& up, bool ends) {
    std::vector<Tone> out = up;
    const int n = static_cast<int>(up.size());
    for (int i = ends ? n - 1 : n - 2; i >= (ends ? 0 : 1); --i) out.push_back(up[static_cast<size_t>(i)]);
    return out;
}

inline std::vector<Tone> entered(const ArpSettings& s, int semitones) {
    std::vector<Tone> v;
    for (int i = 0; i < ARP_NOTES; ++i)
        if (s.notes[static_cast<size_t>(i)] >= 0)
            v.push_back({s.notes[static_cast<size_t>(i)] + semitones, s.velocities[static_cast<size_t>(i)]});
    return v;
}

// The notes one pass of the pattern plays, in order. For RND and RANDOM: the notes drawn from.
inline std::vector<Tone> cycle(ArpModel model, const ArpSettings& s) {
    std::vector<Tone> out;
    if (model == ArpModel::JD08) {
        const int octaves = (s.jdOct < 0 ? -s.jdOct : s.jdOct) + 1;
        for (int o = 0; o < octaves; ++o)
            for (const Tone& t : entered(s, s.jdTranspose + (s.jdOct < 0 ? -12 : 12) * o)) out.push_back(t);
        if (s.jdMode == ARP_JD_ORDER) return out;
        sort_unique(out);
        if (s.jdMode == ARP_JD_DOWN) return std::vector<Tone>(out.rbegin(), out.rend());
        if (s.jdMode == ARP_JD_UPDOWN) return up_down(out, false);
        return out;
    }
    std::vector<Tone> base = entered(s, 0);
    if (s.smType != ARP_SM_PLAYED) sort_unique(base);
    if (s.smType == ARP_SM_DOWN) base = std::vector<Tone>(base.rbegin(), base.rend());
    if (s.smType == ARP_SM_UPDOWN1) base = up_down(base, false);
    if (s.smType == ARP_SM_UPDOWN2) base = up_down(base, true);
    for (int o = 0; o < s.smOctaves; ++o)
        for (Tone t : base) { t.midi += 12 * o; out.push_back(t); }
    if (s.smType == ARP_SM_RANDOM) sort_unique(out);
    return out;
}

// The CHD byte that plays exactly `notes` (sorted, unique MIDI), and the note its cell holds. A root
// that is one of the notes wins.
inline bool find_chord(const std::vector<int>& notes, int& root, int& value) {
    for (int pass = 0; pass < 2; ++pass)
        for (int v = 0; v < 256; ++v) {
            int voicing[CHORD_MAX_NOTES] = {};
            const int n = chord_voicing(v, voicing);
            std::vector<Tone> shape;
            for (int i = 0; i < n; ++i) shape.push_back({voicing[i], 0});
            sort_unique(shape);
            if (shape.size() != notes.size()) continue;
            const int r = notes[0] - shape[0].midi;
            bool same = r >= 12 && r <= 127, inside = false;
            for (size_t i = 0; i < notes.size(); ++i) {
                same &= r + shape[i].midi == notes[i];
                inside |= notes[i] == r;
            }
            if (!same || (pass == 0 && !inside)) continue;
            root = r;
            value = v;
            return true;
        }
    return false;
}

inline bool rhythm_note(char c) { return c == 'X' || c == 'x' || c == 'o'; }

// Notes the rhythm starts in its first `slots` clock steps; negative before the top.
inline int notes_before(const char* rhythm, int slots) {
    int per = 0, part = 0;
    const int rest = floor_mod(slots, ARP_RHYTHM_STEPS);
    for (int i = 0; i < ARP_RHYTHM_STEPS; ++i)
        if (rhythm_note(rhythm[i])) {
            ++per;
            if (i < rest) ++part;
        }
    return (slots - rest) / ARP_RHYTHM_STEPS * per + part;
}

inline void put(PhraseStep& step, int column, int type, int value) {
    step.fx[static_cast<size_t>(column)] = FxSlot{type, value, false};
}
inline bool put_free(PhraseStep& step, int type, int value) {
    for (FxSlot& f : step.fx)
        if (f.type == FX_NONE) {
            f = FxSlot{type, value, false};
            return true;
        }
    return false;
}

// The notes into cells. Returns why it cannot be done, or null. `jd` picks the field names.
inline const char* write_cells(const std::vector<ArpNote>& notes, int instrument, bool jd,
                               std::array<PhraseStep, PHRASE_ROWS>& steps, bool& oldVolume) {
    std::array<std::vector<int>, PHRASE_ROWS> rows;
    for (int i = 0; i < static_cast<int>(notes.size()); ++i)
        rows[static_cast<size_t>(notes[static_cast<size_t>(i)].tic / TICS_PER_STEP)].push_back(i);

    // A note that ends before the next one starts has to be stopped. At the phrase's end it is left, for the
    // next phrase's first note to take over - but not when its rhythm note runs on: that phrase opens with
    // none. The stop is written here unless it would cut this phrase's first note when the phrase repeats;
    // then the phrase that carries on has it (arp_generate).
    const auto stops = [&](int i) {
        const ArpNote& n = notes[static_cast<size_t>(i)];
        const int end  = n.tic + n.length;
        const int next = i + 1 < static_cast<int>(notes.size()) ? notes[static_cast<size_t>(i + 1)].tic
                                                                : ARP_PHRASE_TICS;
        if (end < next && end < ARP_PHRASE_TICS) return true;
        return n.runsOn && end <= ARP_PHRASE_TICS + notes.front().tic;
    };
    const auto cell = [&](PhraseStep& step, const ArpNote& n) {
        step.note       = note_from_midi(n.midi);
        step.volume     = n.velocity;
        step.instrument = instrument;
    };

    for (int r = 0; r < PHRASE_ROWS; ++r) {
        const std::vector<int>& in = rows[static_cast<size_t>(r)];
        if (in.empty()) continue;
        if (in.size() > 2) return "OVER 2 NOTES IN A STEP";
        PhraseStep& step = steps[static_cast<size_t>(r)];
        const int top = r * TICS_PER_STEP;
        const ArpNote& a = notes[static_cast<size_t>(in[0])];

        if (in.size() == 1) {
            cell(step, a);
            if (a.chord >= 0) put_free(step, FX_CHD, a.chord);
            if (a.tic > top) put_free(step, FX_LAT, a.tic - top);
            if (stops(in[0])) put_free(step, FX_KILL, a.length);
            continue;
        }

        const ArpNote& b = notes[static_cast<size_t>(in[1])];
        const int gap = b.tic - top, apart = b.midi - a.midi;
        // ARC and ARP count from the top of the step, and a shorter gap would fit a third note.
        if (a.tic != top || gap < TICS_PER_STEP / 2) return jd ? "SHUFFLE: RATE TOO FAST" : "SWING: RATE TOO FAST";
        if (a.length < gap) return jd ? "DURATION: 2 NOTES/STEP" : "GATE: 2 NOTES PER STEP";
        if (a.velocity != b.velocity) return "2 VOLUMES IN ONE STEP";
        if (a.chord >= 0 && apart != 0) return "CHORD: SLOWER RATE";
        if (apart < -15 || apart > 15) return "NOTES OVER 15 APART";

        bool stopped = !stops(in[1]);
        int column = 1;   // where ARP or RPT sits
        if (apart == 0) {
            cell(step, a);
            if (a.chord >= 0) put(step, 0, FX_CHD, a.chord);
            put(step, 1, FX_REPEAT, gap);
            if (!stopped) { put(step, 2, FX_KILL, gap + b.length); stopped = true; }
        } else if (apart > 0) {
            cell(step, a);
            put(step, 0, FX_ARC, gap);              // up, every `gap` tics
            put(step, 1, FX_ARPEGGIO, apart << 4);
            if (!stopped) { put(step, 2, FX_KILL, gap + b.length); stopped = true; }
        } else {
            // ARP only goes up: the cell holds the LOWER, second note, LAT holds it back, and ARC
            // "down" plays the higher one at the top of the step. 15 tics: no second turn in the step.
            // ⚠️ Ahead of its row's note, that one takes the volume of the note BEFORE the step.
            const ArpNote& before = notes[static_cast<size_t>(in[0] > 0 ? in[0] - 1
                                                                        : static_cast<int>(notes.size()) - 1)];
            if (before.velocity != a.velocity) return "FALLING PAIR: ONE VOL";
            // From STOP there is no note before, and the sequencer then plays it at 7F.
            if (in[0] == 0 && a.velocity != 0x7F) oldVolume = true;
            cell(step, b);
            put(step, 0, FX_LAT, gap);
            put(step, 1, FX_ARC, 0x1F);
            put(step, 2, FX_ARPEGGIO, -apart);
            column = 2;
        }

        // The step after ends the ARP or RPT, and stops the second note where its own step could not.
        const int next = top + TICS_PER_STEP;
        const bool empty = r + 1 < PHRASE_ROWS && rows[static_cast<size_t>(r + 1)].empty();
        const int end = b.tic + b.length;
        if (!stopped && b.runsOn) {
            // The falling pair has no column left: in the last step it rings on.
            if (empty && end >= next) put(steps[static_cast<size_t>(r + 1)], 0, FX_KILL, end - next);
        } else if (!stopped) {
            if (!empty || end < next || end >= next + TICS_PER_STEP) return "NOTE CANNOT STOP";
            put(steps[static_cast<size_t>(r + 1)], 0, FX_KILL, end - next);
        } else if (empty) {
            put(steps[static_cast<size_t>(r + 1)], column, FX_ARPEGGIO, 0x00);
        }
    }
    return nullptr;
}

}  // namespace arp_detail

// The settings' phrase. `error` set: the steps are not to be written.
inline ArpResult arp_generate(ArpModel model, const ArpSettings& s) {
    using namespace arp_detail;
    ArpResult out;
    if (!arp_has_notes(s)) {
        out.error = "ENTER A NOTE";
        return out;
    }

    const bool jd    = model == ArpModel::JD08;
    const bool chord = arp_chord_type(model, s);
    const int  tics  = ARP_RATES[jd ? s.jdRate : s.smRate].tics;
    const int  slots = ARP_PHRASE_TICS / tics;
    const char* rhythm = ARP_RHYTHMS[jd ? 2 : s.smRhythm - 1];   // the JD-08: every step plays

    // Which phrase of the run `start` falls in, so a rhythm longer than a phrase carries on.
    int part = 0;
    while (notes_before(rhythm, (part + 1) * slots) <= s.start) ++part;
    while (notes_before(rhythm, part * slots) > s.start) --part;
    const int first = part * slots;
    out.used       = notes_before(rhythm, first + slots) - notes_before(rhythm, first);
    out.usedBefore = notes_before(rhythm, first) - notes_before(rhythm, first - slots);

    // The pattern is carried on by its notes, so a phrase with none cannot be told from the next one.
    for (int w = 0; w < ARP_RHYTHM_STEPS; ++w)
        if (notes_before(rhythm, (w + 1) * slots) == notes_before(rhythm, w * slots)) {
            out.error = "RHYTHM: FASTER RATE";
            return out;
        }

    // Upbeats: every second clock step (Summit SWING), every second 16th or 8th (JD-08 SHUFFLE).
    const int unit = jd ? (s.jdShuffle8th ? 2 * TICS_PER_STEP : TICS_PER_STEP) : tics;
    out.shiftTics  = jd ? ratio(s.jdShuffle * unit, 200, &out.shiftExact)
                        : ratio(s.smSwing * 2 * tics, 100, &out.shiftExact) - tics;
    // No note or note's end on the beat that moves (JD-08 at RATE 4, 8...): no shift, and it says 0.
    bool onBeat = false;
    for (int t = 0; t < ARP_PHRASE_TICS; t += tics) onBeat |= t % (2 * unit) == unit;
    if (!onBeat) { out.shiftTics = 0; out.shiftExact = true; }
    // Counted from the top of its own phrase: 2T has three steps in a phrase, an odd number.
    const auto warp = [&](int t) {
        return floor_mod(t, ARP_PHRASE_TICS) % (2 * unit) == unit ? t + out.shiftTics : t;
    };

    // The gate as a fraction of the note: DURATION %, or GATE where 127 is all of it and 63 half.
    const int gateNum = jd ? s.jdDuration : s.smGate + 1;
    const int gateDen = jd ? 100 : 128;

    const std::vector<Tone> pattern = cycle(model, s);
    int chordRoot = 0, chordValue = -1;
    if (chord) {
        std::vector<Tone> set = entered(s, 0);
        sort_unique(set);
        std::vector<int> midi;
        for (const Tone& t : set) midi.push_back(t.midi);
        if (s.smPlayed)
            for (const Tone& t : set)
                if (t.velocity != set[0].velocity) out.error = "CHORD NEEDS ONE VOL";
        if (midi.size() > 1 && !find_chord(midi, chordRoot, chordValue)) {
            // CHD always plays four notes: a triad has its lowest again, an octave up.
            std::vector<int> more = midi;
            more.push_back(midi[0] + 12);
            std::vector<Tone> t;
            for (int m : more) t.push_back({m, 0});
            sort_unique(t);
            more.clear();
            for (const Tone& n : t) more.push_back(n.midi);
            if (more.size() > midi.size() && find_chord(more, chordRoot, chordValue))
                out.addedNote = midi[0] + 12;
            else
                out.error = "NO CHD FOR THESE NOTES";
        }
        if (midi.size() == 1) chordRoot = midi[0];
        if (out.error) return out;
    }

    int index = s.start;
    bool openRest = false;
    for (int i = 0; i < slots; ++i) {
        const char c = rhythm[floor_mod(first + i, ARP_RHYTHM_STEPS)];
        if (!rhythm_note(c)) {
            if (i == 0 && c == '.') openRest = true;
            continue;
        }
        const int n = index++;
        // CHORD2 plays at 100%: one CHD cell cannot drop a single note of its chord.
        const int chance = jd || s.smType == ARP_SM_CHORD2 ? 100 : s.smChance;
        if (chance < 100 && draw(s.seed, 2, n, 100) >= chance) {
            if (i == 0) openRest = true;
            continue;
        }

        const int size = static_cast<int>(pattern.size());
        const bool random = jd ? s.jdMode == ARP_JD_RANDOM : s.smType == ARP_SM_RANDOM;
        Tone tone = pattern[static_cast<size_t>(random ? draw(s.seed, 1, n, size) : floor_mod(n, size))];
        ArpNote note;
        if (chord) {
            const int octave = 12 * floor_mod(n, s.smOctaves);
            tone = {chordRoot + octave, entered(s, 0)[0].velocity};
            note.chord = chordValue;
        }
        note.midi = tone.midi;
        if (jd) note.velocity = s.jdVelocity ? s.jdVelocity : tone.velocity;
        else    note.velocity = s.smPlayed ? tone.velocity : c == 'X' ? 0x7F : c == 'x' ? 0x60 : 0x40;
        if (note.midi < 12 || note.midi > 127) {
            out.error = "A NOTE IS OUT OF RANGE";
            return out;
        }

        int held = 1;
        while (held < ARP_RHYTHM_STEPS && rhythm[floor_mod(first + i + held, ARP_RHYTHM_STEPS)] == '-') ++held;
        note.tic = warp(i * tics);
        const int room = warp((i + held) * tics) - note.tic;
        note.length = ratio(room * gateNum, gateDen, &out.gateExact);
        if (note.length < 1) { note.length = 1; out.gateExact = false; }
        note.runsOn = i + held > slots;
        out.notes.push_back(note);
    }
    if (!out.notes.empty()) out.gateTics = out.notes.front().length;

    out.error = write_cells(out.notes, s.instrument, model == ArpModel::JD08, out.steps, out.oldVolume);
    if (out.error) return out;

    // The note before this phrase's first, where its rhythm note runs on into this one: stopped here at its
    // GATE length. A phrase that repeats cannot hold that stop (write_cells).
    int back = 0, held = 0;
    while (back < slots && rhythm[floor_mod(first - back, ARP_RHYTHM_STEPS)] == '-') ++back;
    const int chance = jd || s.smType == ARP_SM_CHORD2 ? 100 : s.smChance;
    if (back > 0 && rhythm_note(rhythm[floor_mod(first - back, ARP_RHYTHM_STEPS)]) &&
        !(chance < 100 && draw(s.seed, 2, s.start - 1, 100) >= chance) && !step_has_note(out.steps[0])) {
        for (held = 1; held < ARP_RHYTHM_STEPS && rhythm[floor_mod(first - back + held, ARP_RHYTHM_STEPS)] == '-';)
            ++held;
        const int from = warp((slots - back) * tics);
        const int over = from + ratio((warp((slots - back + held) * tics) - from) * gateNum, gateDen, nullptr) -
                         ARP_PHRASE_TICS;
        if (over > 0) put_free(out.steps[0], FX_KILL, over);
    }

    // A rest at the top lets go of whatever the phrase before left sounding.
    if (openRest) {
        PhraseStep& top = out.steps[0];
        if (!step_has_note(top)) top.note = Note::OFF();
        else out.restHeld = true;
    }
    return out;
}

}  // namespace songcore

#endif  // POCKETTRACKER_SONGCORE_ARP_H
