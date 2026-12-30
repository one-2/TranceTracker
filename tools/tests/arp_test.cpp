// arp_test — the arpeggio generator.
//   1. What the cells play is what the generator meant: each phrase it accepts goes through the real
//      sequencer, twice round the loop, and every note's start, pitch, volume and stop is compared.
//   2. The patterns, offsets, rhythms and chords are what the settings say.
//   3. The screen: the buttons, pressed through the button mapper, do what the help text says.
// With a directory as argument it also leaves a picture of each screen there (.ppm).
#include "common.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <random>

#include "songcore/arp.h"
#include "songcore/scheduler.h"
#include "ui/button_mapper.h"
#include "ui/guide.h"
#include "ui/input_dispatcher.h"
#include "ui/layout.h"
#include "ui/settings_store.h"
#include "ui/std_filesystem.h"

using namespace songcore;
namespace ui = pt::ui;

namespace {

// ─── What the sequencer makes of a phrase ────────────────────────────────────────────────────────
constexpr int     RATE = 48000, TEMPO = 125;
constexpr int64_t STEP = 5760, TIC = STEP / TICS_PER_STEP, PHRASE = 16 * STEP;   // exact at 125 BPM

struct Recorder : IMidiConsumer {
    std::vector<Event> events;
    void consume(const Event& e) override { events.push_back(e); }
    void on_play(const std::string&, const std::string&, int64_t, int, int) override {}
    void on_stop() override {}
};

struct Heard {
    int64_t          on = 0, end = 0;
    std::vector<int> pitches;
    float            gain = 0;
};

Project& project() {
    static Project p = [] {
        Project q = make_default_project();
        q.tempo   = TEMPO;
        return q;
    }();
    return p;
}

std::vector<Heard> play(const std::array<PhraseStep, PHRASE_ROWS>& steps, int passes) {
    Project& p = project();
    p.phrases[0].steps.assign(steps.begin(), steps.end());

    Recorder   rec;
    MidiRouter router(&rec);
    Sequencer  seq(router, p, RATE);
    seq.playPhrase(0, 0);
    const int64_t start = seq.playback_start_frame();
    for (int64_t f = 0; f <= passes * PHRASE; f += STEP) {
        seq.set_clock(start + f);
        seq.updatePlaybackBuffer();
    }

    std::stable_sort(rec.events.begin(), rec.events.end(),
                     [](const Event& a, const Event& b) { return a.frame < b.frame; });
    std::vector<Heard>   heard;
    std::vector<int64_t> offs;
    for (const Event& e : rec.events) {
        const int64_t at = e.frame - start;
        if (e.type == EV_NOTE_OFF) offs.push_back(at);
        if (e.type != EV_NOTE_ON || at >= passes * PHRASE) continue;
        Heard h;
        h.on             = at;
        const int root   = e.noteOn.note + e.noteOn.arp;
        for (int i = 0; i < e.noteOn.chordCount; ++i) h.pitches.push_back(root + e.noteOn.chord[i]);
        if (e.noteOn.chordCount == 0) h.pitches.push_back(root);
        std::sort(h.pitches.begin(), h.pitches.end());
        std::memcpy(&h.gain, &e.noteOn.velGainBits, sizeof h.gain);
        heard.push_back(h);
    }
    for (size_t i = 0; i < heard.size(); ++i) {
        Heard& h = heard[i];
        h.end    = (h.on / PHRASE + 1) * PHRASE;
        if (i + 1 < heard.size()) h.end = std::min(h.end, heard[i + 1].on);
        for (int64_t off : offs)
            if (off > h.on) h.end = std::min(h.end, off);
    }
    return heard;
}

std::vector<int> pitches_of(const ArpNote& n) {
    std::vector<int> out;
    if (n.chord < 0) return {n.midi};
    int voicing[CHORD_MAX_NOTES] = {};
    const int count = chord_voicing(n.chord, voicing);
    for (int i = 0; i < count; ++i) out.push_back(n.midi + voicing[i]);
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

// The sequencer plays the phrase exactly as `r.notes` says, both times round.
bool plays_as_meant(const ArpResult& r) {
    const std::vector<Heard> heard = play(r.steps, 2);
    if (heard.size() != r.notes.size() * 2) return false;
    for (size_t i = 0; i < heard.size(); ++i) {
        const size_t   k    = i % r.notes.size();
        const ArpNote& n    = r.notes[k];
        const int64_t  base = static_cast<int64_t>(i / r.notes.size()) * PHRASE;
        const int      next = k + 1 < r.notes.size() ? r.notes[k + 1].tic : ARP_PHRASE_TICS;
        const int      end  = std::min({n.tic + n.length, next, ARP_PHRASE_TICS});
        std::vector<int> got = heard[i].pitches;
        got.erase(std::unique(got.begin(), got.end()), got.end());
        const float gain = (n.velocity / 127.0f) * (n.velocity / 127.0f);
        if (heard[i].on != base + n.tic * TIC || heard[i].end != base + end * TIC || got != pitches_of(n) ||
            // From STOP, `oldVolume` has no note before to take the volume of.
            (std::fabs(heard[i].gain - gain) > 0.001f && !(i == 0 && r.oldVolume)))
            return false;
    }
    return true;
}

void report(const char* what, const ArpResult& r) {
    std::fprintf(stderr, "%s\nmeant:\n", what);
    for (const ArpNote& n : r.notes) std::fprintf(stderr, "  tic %d len %d note %d vel %d chd %d\n", n.tic, n.length, n.midi, n.velocity, n.chord);
    std::fprintf(stderr, "cells:\n");
    for (int i = 0; i < 16; ++i) {
        const PhraseStep& s = r.steps[static_cast<size_t>(i)];
        std::fprintf(stderr, "  %X %s %02X", i, note_name(s.note).c_str(), s.volume);
        for (const FxSlot& f : s.fx) std::fprintf(stderr, "  %02X:%02X", f.type, f.value);
        std::fprintf(stderr, "\n");
    }
    std::fprintf(stderr, "heard:\n");
    for (const Heard& h : play(r.steps, 2))
        std::fprintf(stderr, "  tic %.3f to %.3f note %d (+%d) gain %f\n", double(h.on) / TIC, double(h.end) / TIC,
                     h.pitches[0], int(h.pitches.size()) - 1, h.gain);
}

ArpSettings chord_of(std::initializer_list<int> notes, ArpSettings s = {}) {
    int i = 0;
    for (int n : notes) s.notes[static_cast<size_t>(i++)] = n;
    return s;
}

// One octave, full-length notes and quarters: each test below turns on what it is about.
ArpSettings plain_of(std::initializer_list<int> notes) {
    ArpSettings s;
    s.jdOct      = 0;
    s.jdDuration = 100;
    s.smRhythm   = 1;
    s.smOctaves  = 1;
    s.smGate     = 127;
    return chord_of(notes, s);
}

// What the first WRITE gives: a trance arpeggio.
void defaults() {
    constexpr int C = 60, E = 64, G = 67;
    const std::vector<int> two_octaves = {C, E, G, C + 12, E + 12, G + 12};
    for (const ArpModel model : {ArpModel::JD08, ArpModel::SUMMIT}) {
        const ArpResult r = arp_generate(model, chord_of({C, E, G}));
        CHECK(r.error == nullptr && r.notes.size() == 16 && r.gateTics == 6 && r.gateExact);
        for (size_t i = 0; i < r.notes.size(); ++i) {
            const ArpNote& n = r.notes[i];
            CHECK(n.midi == two_octaves[i % 6] && n.tic == static_cast<int>(i) * 12 && n.length == 6);
            CHECK(n.velocity == (model == ArpModel::SUMMIT && i % 2 ? 0x60 : 0x7F));
        }
        CHECK(plays_as_meant(r));
    }

    // The rhythms the manual takes from a source, by their number on screen, and the 3-3-2 pair, ours.
    const std::pair<int, const char*> taught[] = {
        {1, "X---X---X---X---"},  {2, "X-X-X-X-X-X-X-X-"},  {3, "XXXXXXXXXXXXXXXX"},
        {7, "X-XXXXX-XXXXXXXX"},  {8, ".XXX.XXX.XXX.XXX"},  {9, "..XX..XX..XX..XX"},
        {12, "..X-..X-..X-..X-"}, {13, "X--X--X-X--X--X-"}, {14, "X--X--X--X--X--X"},
        {16, "XxXxXxXxXxXxXxXx"}, {19, "XooXooXoXooXooXo"}};
    for (const auto& [number, cells] : taught) CHECK(std::strcmp(ARP_RHYTHMS[number - 1], cells) == 0);
}

void sweep(ArpModel model) {
    std::mt19937 rng(model == ArpModel::JD08 ? 8 : 49);
    const auto pick = [&](std::initializer_list<int> v) { return *(v.begin() + rng() % v.size()); };
    const std::vector<ArpSettings> chords = {
        plain_of({60, 64, 67}),     plain_of({60, 64, 67, 71}), plain_of({60}),     plain_of({60, 67}),
        plain_of({48, 64, 79}),     plain_of({72, 60, 67, 64}), plain_of({60, 61}), plain_of({64, 60, 64}),
        plain_of({36, 39, 43, 46}), plain_of({60, 66, 72, 78, 84, 90})};
    std::map<std::string, int> refused;
    int written = 0, total = 0;
    for (int i = 0; i < 60000; ++i) {
        ArpSettings s = chords[rng() % chords.size()];
        if (rng() % 8 == 0)
            for (int k = 0; k < ARP_NOTES; ++k) s.velocities[static_cast<size_t>(k)] = 40 + k * 7;
        s.start = static_cast<int>(rng() % 80) - 30;
        s.seed  = static_cast<int>(rng() % 256);
        // Half the runs at plain settings, so every rate gets phrases it can write.
        const bool plain = rng() % 2;
        s.jdRate = pick({0, 1, 2, 3, 4, 5});
        s.jdMode = pick({0, 1, 2, 3, 4});
        s.smType = pick({0, 1, 2, 3, 4, 5, 6, 7});
        s.smRate = pick({0, 1, 2, 3, 4, 5, 6, 7, 8, 9});
        s.smRhythm = 1 + static_cast<int>(rng() % ARP_RHYTHM_COUNT);
        if (!plain) {
            s.jdShuffle    = static_cast<int>(rng() % 201) - 100;
            s.jdShuffle8th = pick({0, 1});
            s.jdOct        = static_cast<int>(rng() % 7) - 3;
            s.jdTranspose  = pick({-12, 0, 7, 24});
            s.jdDuration   = static_cast<int>(rng() % 101);
            s.jdVelocity   = pick({0, 1, 64, 127});
            s.smOctaves    = 1 + static_cast<int>(rng() % 6);
            s.smGate       = pick({127, 127, 63, 0, 100, static_cast<int>(rng() % 128)});
            s.smSwing      = 20 + static_cast<int>(rng() % 61);
            s.smPlayed     = pick({0, 1});
            s.smChance     = pick({100, 70, 30, 0});
        }
        const ArpResult r = arp_generate(model, s);
        ++total;
        if (r.error) {
            CHECK(std::strlen(r.error) <= 22);   // the room beside WRITE
            ++refused[r.error];
            continue;
        }
        ++written;
        if (!plays_as_meant(r)) {
            report("the cells do not play what was meant", r);
            std::fprintf(stderr, "model %d run %d rate %d/%d rhythm %d type %d\n", int(model), i, s.jdRate, s.smRate,
                         s.smRhythm, s.smType);
            CHECK(false);
        }
    }
    std::printf("%s: %d of %d settings written and played back exactly; refused:\n",
                model == ArpModel::JD08 ? "JD-08" : "Summit", written, total);
    for (const auto& e : refused) std::printf("  %6d  %s\n", e.second, e.first.c_str());
    CHECK(written > total / 3);
}

// ─── A note that runs over the phrase's end ───────────────────────────────────────────────────────
// The tic each pitch stops at when the phrases are played as one chain, then round again.
std::vector<std::pair<int, int>> chain_notes(const std::vector<ArpResult>& phrases) {
    Project p = make_default_project();
    p.tempo   = TEMPO;
    Chain& chain = p.chains[0];
    for (size_t i = 0; i < phrases.size(); ++i) {
        p.phrases[i].steps.assign(phrases[i].steps.begin(), phrases[i].steps.end());
        chain.phraseRefs[i] = static_cast<int>(i);
    }
    Recorder   rec;
    MidiRouter router(&rec);
    Sequencer  seq(router, p, RATE);
    seq.playChain(0, 0);
    const int64_t start = seq.playback_start_frame(), total = static_cast<int64_t>(phrases.size()) * PHRASE;
    for (int64_t f = 0; f <= total + PHRASE; f += STEP) {
        seq.set_clock(start + f);
        seq.updatePlaybackBuffer();
    }
    // At one frame a stop comes before a note, as in the engine.
    std::stable_sort(rec.events.begin(), rec.events.end(), [](const Event& a, const Event& b) {
        return a.frame != b.frame ? a.frame < b.frame : a.type == EV_NOTE_OFF && b.type != EV_NOTE_OFF;
    });
    std::vector<std::pair<int, int>> out;   // on, off, in tics
    bool sounding = false;
    for (const Event& e : rec.events) {
        const int tic = static_cast<int>((e.frame - start) / TIC);
        if (e.type != EV_NOTE_ON && e.type != EV_NOTE_OFF) continue;
        if (sounding) out.back().second = tic;
        sounding = e.type == EV_NOTE_ON && tic < total / TIC;
        if (sounding) out.push_back({tic, -1});
        if (e.type == EV_NOTE_ON && tic >= total / TIC) break;
    }
    return out;
}

void crossing() {
    using Notes = std::vector<std::pair<int, int>>;
    ArpSettings s = plain_of({60, 64, 67});
    s.smRate = 6;    // 4T: six clock steps a phrase, and RHYTHM 1's notes are four long
    s.smGate = 63;   // half: 64 tics
    ArpResult empty;
    ArpResult one = arp_generate(ArpModel::SUMMIT, s);
    CHECK(one.error == nullptr && one.gateTics == 64);
    CHECK(one.notes.size() == 2 && one.notes[1].tic == 128 && one.notes[1].length == 64);
    // It ends with the phrase, as GATE says, though an empty phrase follows.
    CHECK((chain_notes({one, empty}) == Notes{{0, 64}, {128, 192}}));
    CHECK(plays_as_meant(one));

    // GATE 127: 128 tics, so 64 of them in the next phrase. The phrase alone, over and over, must keep
    // its own first note whole, so the stop is at the top of the phrase that carries on.
    s.smGate = 127;
    one      = arp_generate(ArpModel::SUMMIT, s);
    CHECK(one.notes[1].tic == 128 && one.notes[1].length == 128);
    CHECK((chain_notes({one, one}) == Notes{{0, 128}, {128, 192}, {192, 320}, {320, 384}}));
    s.start = one.used;
    const ArpResult two = arp_generate(ArpModel::SUMMIT, s);
    CHECK(two.error == nullptr && two.notes.front().tic == 64);
    CHECK(two.steps[0].fx[0].type == FX_KILL && two.steps[0].fx[0].value == 64);
    const Notes both = chain_notes({one, two});
    CHECK(both.size() >= 3 && both[1] == std::make_pair(128, 256) && both[2].first == 256);
    CHECK(plays_as_meant(two));

    // Notes that end at the phrase's end by their rhythm still get no command.
    s       = plain_of({60, 64, 67});
    s.smRate = 3;
    for (const PhraseStep& step : arp_generate(ArpModel::SUMMIT, s).steps)
        for (const FxSlot& f : step.fx) CHECK(f.type == FX_NONE);
}

// SYNC RATE 2T, 2 and 1: three, two and one rhythm step in a phrase.
void long_rates() {
    const std::vector<std::string> order = {"1", "2", "2T", "4", "4T", "8", "8T", "16", "16T", "32"};
    CHECK(order.size() == std::size(ARP_SUMMIT_RATES));
    for (size_t i = 0; i < order.size(); ++i) CHECK(order[i] == ARP_RATES[ARP_SUMMIT_RATES[i]].name);
    for (const ArpRate& r : ARP_RATES) CHECK(ARP_PHRASE_TICS % r.tics == 0);

    // Rhythm 3, every step: the phrases carry the pattern on.
    const std::pair<int, int> per_phrase[] = {{7, 3}, {8, 2}, {9, 1}};
    for (const auto& [rate, per] : per_phrase) {
        ArpSettings s = plain_of({60, 64, 67});
        s.smRhythm = 3;
        s.smRate   = rate;
        int heard = 0;
        for (int phrase = 0; phrase < 4; ++phrase) {
            const ArpResult r = arp_generate(ArpModel::SUMMIT, s);
            CHECK(r.error == nullptr && r.used == per && r.usedBefore == per && plays_as_meant(r));
            CHECK(static_cast<int>(r.notes.size()) == per);
            for (size_t i = 0; i < r.notes.size(); ++i, ++heard) {
                CHECK(r.notes[i].tic == static_cast<int>(i) * ARP_RATES[rate].tics);
                CHECK(r.notes[i].length == ARP_RATES[rate].tics);
                const int chord[] = {60, 64, 67};
                CHECK(r.notes[i].midi == chord[heard % 3]);
            }
            s.start += r.used;
        }
        // Quarter notes: a phrase of them alone would be empty at these rates.
        s.smRhythm = 1;
        s.start    = 0;
        const ArpResult none = arp_generate(ArpModel::SUMMIT, s);
        CHECK(none.error != nullptr && std::strcmp(none.error, "RHYTHM: FASTER RATE") == 0);
    }

    // Every rhythm that is written plays each note to its own end, across the phrase ends: a whole turn
    // of the rhythm as one chain, then round again.
    int chains = 0;
    for (const auto& [rate, per] : per_phrase)
        for (int rhythm = 1; rhythm <= ARP_RHYTHM_COUNT; ++rhythm)
            for (const int gate : {0, 63, 100, 127})
                for (const int swing : {20, 50, 80}) {
                    ArpSettings s = plain_of({60, 64, 67});
                    s.smRate   = rate;
                    s.smRhythm = rhythm;
                    s.smGate   = gate;
                    s.smSwing  = swing;
                    if (arp_generate(ArpModel::SUMMIT, s).error) continue;
                    const int turn = per == 2 ? 8 : 16;   // phrases until the rhythm is at its top again
                    std::vector<ArpResult>           phrases;
                    std::vector<std::pair<int, int>> meant;   // on, length, in tics of the chain
                    for (int i = 0; i < turn; ++i) {
                        phrases.push_back(arp_generate(ArpModel::SUMMIT, s));
                        const ArpResult& r = phrases.back();
                        CHECK(r.error == nullptr && !r.notes.empty() && r.used > 0 && !r.restHeld);
                        for (const ArpNote& n : r.notes)
                            meant.push_back({i * ARP_PHRASE_TICS + n.tic, n.length});
                        s.start += r.used;
                    }
                    std::vector<std::pair<int, int>> want;
                    for (size_t i = 0; i < meant.size(); ++i) {
                        const int next = i + 1 < meant.size() ? meant[i + 1].first
                                                              : turn * ARP_PHRASE_TICS + meant[0].first;
                        want.push_back({meant[i].first, std::min(meant[i].first + meant[i].second, next)});
                    }
                    const std::vector<std::pair<int, int>> got = chain_notes(phrases);
                    if (got != want) {
                        std::fprintf(stderr, "rate %s rhythm %d gate %d swing %d\n", ARP_RATES[rate].name, rhythm, gate,
                                     swing);
                        for (size_t i = 0; i < std::max(got.size(), want.size()); ++i)
                            std::fprintf(stderr, "  want %d-%d got %d-%d\n", i < want.size() ? want[i].first : -1,
                                         i < want.size() ? want[i].second : -1, i < got.size() ? got[i].first : -1,
                                         i < got.size() ? got[i].second : -1);
                        CHECK(false);
                    }
                    ++chains;
                }
    std::printf("long rates: %d chains played as meant\n", chains);
}

// SHUFFLE shows the tics a note moves by: 0 where the RATE puts no note on the beat it moves.
void shuffle_shown() {
    ArpSettings s = plain_of({60, 64, 67});
    int idle = 0;
    for (const int rate : ARP_JD_RATES)
        for (const int eighth : {0, 1}) {
            s.jdRate       = rate;
            s.jdShuffle8th = eighth;
            s.jdShuffle    = 0;
            const ArpResult straight = arp_generate(ArpModel::JD08, s);
            s.jdShuffle = 50;
            const ArpResult shuffled = arp_generate(ArpModel::JD08, s);
            if (straight.error || shuffled.error) continue;   // too fast to write
            bool moved = false;
            for (size_t i = 0; i < straight.notes.size(); ++i)
                moved |= straight.notes[i].tic != shuffled.notes[i].tic ||
                         straight.notes[i].length != shuffled.notes[i].length;
            CHECK((shuffled.shiftTics != 0) == moved);
            idle += !moved;
        }
    CHECK(idle >= 5);
}

// ─── What the settings mean ──────────────────────────────────────────────────────────────────────
std::vector<int> midi_of(const ArpResult& r) {
    CHECK(r.error == nullptr);
    std::vector<int> out;
    for (const ArpNote& n : r.notes) out.push_back(n.midi);
    return out;
}
std::vector<int> repeated(std::initializer_list<int> cycle, size_t n, size_t from = 0) {
    std::vector<int> out;
    for (size_t i = 0; i < n; ++i) out.push_back(*(cycle.begin() + (from + i) % cycle.size()));
    return out;
}

void patterns() {
    constexpr int C = 60, E = 64, G = 67;
    ArpSettings s = plain_of({G, C, E});   // entered out of order
    const auto jd = [&](int mode) { s.jdMode = mode; return midi_of(arp_generate(ArpModel::JD08, s)); };
    CHECK(jd(ARP_JD_UP) == repeated({C, E, G}, 16));
    CHECK(jd(ARP_JD_DOWN) == repeated({G, E, C}, 16));
    CHECK(jd(ARP_JD_UPDOWN) == repeated({C, E, G, E}, 16));
    CHECK(jd(ARP_JD_ORDER) == repeated({G, C, E}, 16));
    s.jdMode = ARP_JD_UP;
    s.jdOct  = 1;
    CHECK(midi_of(arp_generate(ArpModel::JD08, s)) == repeated({C, E, G, C + 12, E + 12, G + 12}, 16));
    s.jdOct = -1;
    CHECK(midi_of(arp_generate(ArpModel::JD08, s)) == repeated({C - 12, E - 12, G - 12, C, E, G}, 16));
    s.jdOct = 0;
    s.jdTranspose = 2;
    CHECK(midi_of(arp_generate(ArpModel::JD08, s)) == repeated({C + 2, E + 2, G + 2}, 16));
    s.jdTranspose = 0;

    // Cut where the phrase ends, and the next phrase takes up there.
    for (int rate : ARP_JD_RATES) {
        s.jdRate = rate;
        s.start  = 0;
        const ArpResult one = arp_generate(ArpModel::JD08, s);
        const int per = ARP_PHRASE_TICS / ARP_RATES[rate].tics;
        CHECK(one.error == nullptr && one.used == per && one.usedBefore == per);
        CHECK(midi_of(one) == repeated({C, E, G}, static_cast<size_t>(per)));
        s.start = one.used;
        CHECK(midi_of(arp_generate(ArpModel::JD08, s)) ==
              repeated({C, E, G}, static_cast<size_t>(per), static_cast<size_t>(per)));
    }
    s.jdRate = ARP_RATE_16TH;
    s.start  = -1;
    CHECK(midi_of(arp_generate(ArpModel::JD08, s)) == repeated({C, E, G}, 16, 2));
    s.start = 0;

    // A plain 16th arpeggio is notes and nothing else.
    const ArpResult plain = arp_generate(ArpModel::JD08, s);
    for (const PhraseStep& step : plain.steps)
        for (const FxSlot& f : step.fx) CHECK(f.type == FX_NONE);
    // Half length: KIL six tics in.
    s.jdDuration = 50;
    const ArpResult half = arp_generate(ArpModel::JD08, s);
    CHECK(half.gateTics == 6 && half.gateExact);
    CHECK(half.steps[0].fx[0].type == FX_KILL && half.steps[0].fx[0].value == 6);
    s.jdDuration = 40;   // 4.8 tics: written as 5, and said so
    CHECK(arp_generate(ArpModel::JD08, s).gateTics == 5 && !arp_generate(ArpModel::JD08, s).gateExact);
    s.jdDuration = 100;

    // SHUFFLE: the second 16th of each pair, three tics late.
    s.jdShuffle = 50;
    const ArpResult swung = arp_generate(ArpModel::JD08, s);
    CHECK(swung.error == nullptr && swung.shiftTics == 3 && swung.shiftExact);
    CHECK(swung.steps[1].fx[0].type == FX_LAT && swung.steps[1].fx[0].value == 3);
    s.jdShuffle = 0;

    // Summit.
    const auto sm = [&](int type) { s.smType = type; return arp_generate(ArpModel::SUMMIT, s); };
    s.smRhythm = 3;   // every step
    CHECK(midi_of(sm(ARP_SM_UP)) == repeated({C, E, G}, 16));
    CHECK(midi_of(sm(ARP_SM_DOWN)) == repeated({G, E, C}, 16));
    CHECK(midi_of(sm(ARP_SM_UPDOWN1)) == repeated({C, E, G, E}, 16));
    CHECK(midi_of(sm(ARP_SM_UPDOWN2)) == repeated({C, E, G, G, E, C}, 16));
    CHECK(midi_of(sm(ARP_SM_PLAYED)) == repeated({G, C, E}, 16));
    s.smOctaves = 2;
    CHECK(midi_of(sm(ARP_SM_DOWN)) == repeated({G, E, C, G + 12, E + 12, C + 12}, 16));
    s.smOctaves = 1;
    s.smRhythm  = 1;   // quarter notes
    const ArpResult quarters = sm(ARP_SM_UP);
    CHECK(quarters.used == 4 && quarters.notes.size() == 4);
    for (int i = 0; i < 4; ++i) CHECK(quarters.notes[static_cast<size_t>(i)].tic == i * 48);

    // GATE: 63 is half, 127 all of it.
    s.smRhythm = 3;
    s.smGate   = 63;
    CHECK(sm(ARP_SM_UP).gateTics == 6 && sm(ARP_SM_UP).gateExact);
    s.smGate = 127;
    CHECK(sm(ARP_SM_UP).gateTics == 12);
    s.smSwing = 75;
    CHECK(sm(ARP_SM_UP).shiftTics == 6 && sm(ARP_SM_UP).shiftExact);
    s.smSwing = 60;
    CHECK(sm(ARP_SM_UP).shiftTics == 2 && !sm(ARP_SM_UP).shiftExact);
    s.smSwing = 50;

    // A rhythm longer than the phrase (SYNC RATE 8: eight of its sixteen steps) carries on.
    s.smRate   = 1;
    s.smRhythm = 22;   // "X..X..X...X.X..."
    const ArpResult first = sm(ARP_SM_UP);
    s.start               = first.used;
    const ArpResult second = sm(ARP_SM_UP);
    CHECK(first.used == 3 && second.used == 2 && second.usedBefore == 3);
    CHECK(midi_of(first) == (std::vector<int>{C, E, G}));
    CHECK(midi_of(second) == (std::vector<int>{C, E}));
    CHECK(first.notes[1].tic == 3 * 24 && second.notes[0].tic == 2 * 24 && second.notes[1].tic == 4 * 24);
    s.start = 0;
    s.smRate = ARP_RATE_16TH;

    // The seed: the same notes every time, others after a new one, and they carry on too.
    s.smRhythm = 3;
    s.smChance = 60;
    const ArpResult a = sm(ARP_SM_RANDOM);
    CHECK(midi_of(a) == midi_of(sm(ARP_SM_RANDOM)));
    s.seed = 2;
    CHECK(midi_of(a) != midi_of(sm(ARP_SM_RANDOM)));
    s.seed = 1;
    s.smChance = 100;
    const std::vector<int> whole = midi_of(sm(ARP_SM_RANDOM));
    s.start = 5;
    const std::vector<int> later = midi_of(sm(ARP_SM_RANDOM));
    CHECK(std::equal(whole.begin() + 5, whole.end(), later.begin()));
    s.start = 0;
    s.smChance = 0;
    const ArpResult silent = sm(ARP_SM_UP);
    CHECK(silent.error == nullptr && silent.notes.empty() && note_is_off(silent.steps[0].note));
}

void chords_and_limits() {
    ArpSettings s = plain_of({60, 64, 67, 71});   // C major 7, as CHD has it
    s.smType   = ARP_SM_CHORD1;
    s.smRhythm = 1;
    ArpResult r = arp_generate(ArpModel::SUMMIT, s);
    CHECK(r.error == nullptr && r.addedNote < 0);
    CHECK(r.steps[0].fx[0].type == FX_CHD && r.steps[0].fx[0].value == 0x60);
    CHECK(pitches_of(r.notes[0]) == (std::vector<int>{60, 64, 67, 71}) && plays_as_meant(r));

    // Three notes: CHD plays four, and the result says which one it adds.
    ArpSettings t = plain_of({60, 64, 67});
    t.smType = ARP_SM_CHORD2;
    t.smRhythm = 1;
    t.smChance = 10;   // CHORD2 keeps CHANCE at 100
    r = arp_generate(ArpModel::SUMMIT, t);
    CHECK(r.error == nullptr && r.addedNote == 72 && r.notes.size() == 4);
    CHECK(pitches_of(r.notes[0]) == (std::vector<int>{60, 64, 67, 72}) && plays_as_meant(r));
    t.smType = ARP_SM_CHORD1;
    CHECK(arp_generate(ArpModel::SUMMIT, t).notes.size() < 4);

    // Notes no CHD plays are refused, not bent to one.
    ArpSettings odd = plain_of({60, 61, 62});
    odd.smType = ARP_SM_CHORD1;
    CHECK(arp_generate(ArpModel::SUMMIT, odd).error != nullptr);
    ArpSettings two = plain_of({60, 67});
    two.smType = ARP_SM_CHORD1;
    CHECK(arp_generate(ArpModel::SUMMIT, two).error != nullptr);

    // Two notes a step, going down: LAT + ARC + ARP.
    ArpSettings fast = plain_of({60, 64, 67});
    fast.jdRate = 5;
    fast.jdMode = ARP_JD_DOWN;
    r = arp_generate(ArpModel::JD08, fast);
    CHECK(r.error == nullptr && r.steps[0].fx[0].type == FX_LAT && plays_as_meant(r));
    ArpSettings wide = plain_of({36, 72});
    wide.jdRate = 5;
    CHECK(arp_generate(ArpModel::JD08, wide).error != nullptr);
    // A refusal names the field as its screen does.
    fast.jdDuration = 50;
    r = arp_generate(ArpModel::JD08, fast);
    CHECK(r.error && std::strncmp(r.error, "DURATION", 8) == 0);
    fast.smRate = 5;
    fast.smType = ARP_SM_DOWN;
    fast.smRhythm = 3;   // every step plays
    fast.smGate = 63;
    r = arp_generate(ArpModel::SUMMIT, fast);
    CHECK(r.error && std::strncmp(r.error, "GATE", 4) == 0);

    CHECK(arp_generate(ArpModel::JD08, ArpSettings{}).error != nullptr);
    ArpSettings high = plain_of({127});
    high.jdOct = 1;
    CHECK(arp_generate(ArpModel::JD08, high).error != nullptr);

    for (const char* rhythm : ARP_RHYTHMS) {
        CHECK(std::strlen(rhythm) == ARP_RHYTHM_STEPS);
        for (int i = 0; i < ARP_RHYTHM_STEPS; ++i) {
            CHECK(std::strchr("Xxo-.", rhythm[i]) != nullptr);
            if (rhythm[i] == '-') CHECK(i > 0 && rhythm[i - 1] != '.');
        }
        for (int group = 0; group < ARP_RHYTHM_STEPS; group += 4)
            CHECK(std::any_of(rhythm + group, rhythm + group + 4, arp_detail::rhythm_note));
    }
    for (int a = 0; a < ARP_RHYTHM_COUNT; ++a)
        for (int b = a + 1; b < ARP_RHYTHM_COUNT; ++b) CHECK(std::strcmp(ARP_RHYTHMS[a], ARP_RHYTHMS[b]) != 0);
}

// ─── The screen ──────────────────────────────────────────────────────────────────────────────────
struct App {
    Rig                 rig;
    ui::AppState        s;
    ui::StdFileSystem   fs{"arp_test_files"};
    ui::InputDispatcher d{s, rig.host, fs};
    ui::MapperState     mapper;
    uint64_t            now = 1000;
    std::string         shots;

    App() {
        s.project       = &rig.host.edit_project();
        s.currentScreen = ui::ScreenType::PHRASE;
    }

    void event(ui::Button b, ui::ButtonAction a, ui::ButtonMods m) {
        now += 400;   // past the double-tap window
        d.set_now(static_cast<long long>(now));
        ui::handle_button(ui::ButtonEvent{b, a, m}, d, mapper, now);
    }
    static void hold(ui::ButtonMods& m, ui::Button b, bool down) {
        if (b == ui::Button::A) m.a = down;
        if (b == ui::Button::B) m.b = down;
        if (b == ui::Button::L_SHIFT) m.l = down;
        if (b == ui::Button::R_SHIFT) m.r = down;
        if (b == ui::Button::SELECT) m.select = down;
    }
    void tap(ui::Button b) {
        ui::ButtonMods m;
        hold(m, b, true);
        event(b, ui::ButtonAction::PRESSED, m);
        hold(m, b, false);
        event(b, ui::ButtonAction::RELEASED, m);
    }
    // `key` pressed while `modifier` is down.
    void chord(ui::Button modifier, ui::Button key, int times = 1) {
        ui::ButtonMods m;
        hold(m, modifier, true);
        event(modifier, ui::ButtonAction::PRESSED, m);
        for (int i = 0; i < times; ++i) {
            hold(m, key, true);
            event(key, ui::ButtonAction::PRESSED, m);
            hold(m, key, false);
            event(key, ui::ButtonAction::RELEASED, m);
        }
        hold(m, modifier, false);
        event(modifier, ui::ButtonAction::RELEASED, m);
    }
    void go_to(ui::ArpRow row) {
        for (int i = 0; i < 30 && s.arp.row != row; ++i) tap(ui::Button::DPAD_DOWN);
        CHECK(s.arp.row == row);
    }
    const Phrase& phrase(int i) { return rig.host.project().phrases[static_cast<size_t>(i)]; }
    std::string names(int i, int steps) {
        std::string out;
        for (int k = 0; k < steps; ++k) out += note_name(phrase(i).steps[static_cast<size_t>(k)].note) + " ";
        return out;
    }
    void shot(const char* name) {
        if (shots.empty()) return;
        ui::Canvas        c;
        ui::TrackerLayout layout;
        layout.draw(c, s);
        std::ofstream f(shots + "/" + name + ".ppm", std::ios::binary);
        f << "P6\n" << ui::DESIGN_W << " " << ui::DESIGN_H << "\n255\n";
        for (int i = 0; i < ui::DESIGN_W * ui::DESIGN_H; ++i) {
            const uint32_t px = c.pixels()[i];
            const char rgb[3] = {char(px >> 16), char(px >> 8), char(px)};
            f.write(rgb, 3);
        }
    }
};

void screen(const std::string& shots) {
    using B = ui::Button;
    App app;
    app.shots = shots;
    ui::AppState& s = app.s;

    app.chord(B::R_SHIFT, B::A);   // R+A on PHRASE
    CHECK(s.arp.isOpen);
    app.tap(B::A);                                     // C-4
    app.tap(B::DPAD_RIGHT);
    app.tap(B::A);
    app.chord(B::A, B::DPAD_RIGHT, 4);                 // E-4
    app.tap(B::DPAD_RIGHT);
    app.tap(B::A);
    app.chord(B::A, B::DPAD_RIGHT, 3);                 // G-4
    CHECK(s.settings.arp.notes[0] == 60 && s.settings.arp.notes[1] == 64 && s.settings.arp.notes[2] == 67);
    app.shot("arp-jd08");

    app.go_to(ui::ArpRow::WRITE);
    app.tap(B::A);
    CHECK(app.names(0, 4) == "C-4 E-4 G-4 C-5 " && !s.confirm.is_open());
    CHECK(app.phrase(0).steps[0].fx[0].type == FX_KILL && app.phrase(0).steps[0].fx[0].value == 6);

    // A phrase that holds something is asked about first.
    app.tap(B::A);
    CHECK(s.confirm.is_open());
    app.shot("arp-overwrite");
    app.tap(B::B);
    CHECK(!s.confirm.is_open() && s.arp.isOpen);
    app.chord(B::L_SHIFT, B::DPAD_RIGHT);              // L+→: start one note on
    CHECK(s.settings.arp.start == 1);
    app.tap(B::A);
    app.tap(B::B);                                     // no
    CHECK(app.names(0, 2) == "C-4 E-4 ");
    app.tap(B::A);
    app.tap(B::A);                                     // yes
    CHECK(app.names(0, 2) == "E-4 G-4 ");
    app.chord(B::L_SHIFT, B::DPAD_LEFT);
    CHECK(s.settings.arp.start == 0);
    app.tap(B::A);
    app.tap(B::A);

    // R+→: the next phrase, sixteen notes on. R+← back.
    app.chord(B::R_SHIFT, B::DPAD_RIGHT);
    CHECK(s.arp.isOpen && s.currentPhrase == 1 && s.settings.arp.start == 16);
    app.tap(B::A);
    CHECK(app.names(1, 3) == "E-5 G-5 C-4 " && !s.confirm.is_open());
    app.chord(B::R_SHIFT, B::DPAD_LEFT);
    CHECK(s.currentPhrase == 0 && s.settings.arp.start == 0);

    // B+D-pad switches phrase and leaves START alone; B alone closes.
    app.chord(B::B, B::DPAD_RIGHT, 2);
    CHECK(s.arp.isOpen && s.currentPhrase == 2);
    app.chord(B::B, B::DPAD_UP);
    CHECK(s.currentPhrase == 18);
    app.chord(B::B, B::DPAD_DOWN);
    app.chord(B::B, B::DPAD_LEFT, 2);
    CHECK(s.currentPhrase == 0 && s.settings.arp.start == 0);

    // START plays the result without writing it; START again stops.
    app.chord(B::B, B::DPAD_RIGHT, 2);
    app.tap(B::START);
    CHECK(app.rig.host.is_playing() && s.arp.previewing);
    CHECK(app.names(2, 2) == "--- --- ");
    app.tap(B::START);
    CHECK(!app.rig.host.is_playing());
    app.tap(B::START);
    app.tap(B::B);                                     // closing stops the preview
    CHECK(!s.arp.isOpen && !app.rig.host.is_playing());

    // Reopened on an empty phrase the chord is still there; L+A takes a phrase's notes instead.
    s.currentPhrase = 1;
    app.chord(B::R_SHIFT, B::A);
    CHECK(s.settings.arp.notes[0] == 60);
    app.chord(B::L_SHIFT, B::A);
    // Both octaves of the phrase.
    CHECK(s.settings.arp.notes[0] == 76 && s.settings.arp.notes[1] == 79 && s.settings.arp.notes[2] == 60);
    CHECK(s.settings.arp.start == 0);

    // A+B empties a note and resets a value.
    app.tap(B::DPAD_RIGHT);
    CHECK(s.arp.column == 1);
    app.chord(B::A, B::B);
    CHECK(s.settings.arp.notes[1] == -1 && s.arp.isOpen);
    app.tap(B::A);
    CHECK(s.settings.arp.notes[1] == 76);   // the note before it
    app.go_to(ui::ArpRow::GATE);
    app.chord(B::A, B::DPAD_UP, 5);
    CHECK(s.settings.arp.jdDuration == 100);
    app.chord(B::A, B::B);
    CHECK(s.settings.arp.jdDuration == 50);

    // SEED: A draws a new number; A+← steps without drawing.
    app.go_to(ui::ArpRow::SEED);
    const int seed = s.settings.arp.seed;
    app.tap(B::A);
    CHECK(s.settings.arp.seed != seed);
    const int drawn = s.settings.arp.seed;
    app.chord(B::A, B::DPAD_LEFT);
    CHECK(s.settings.arp.seed == ((drawn - 1) & 0xFF));

    // START's big step is a phrase of notes.
    app.go_to(ui::ArpRow::START);
    app.chord(B::A, B::DPAD_UP);
    CHECK(s.settings.arp.start == 16);
    app.chord(B::A, B::DPAD_DOWN);
    CHECK(s.settings.arp.start == 0);

    // SELECT: help for the row; any press closes it.
    app.go_to(ui::ArpRow::RATE);
    CHECK(ui::help_topic(s) == ui::HelpTopic::ARP_RATE);
    app.tap(B::SELECT);
    CHECK(s.helpFull);
    app.shot("arp-help-rate");
    app.tap(B::B);
    CHECK(!s.helpFull && s.arp.isOpen);
    s.arp.row = ui::ArpRow::NOTES1;
    app.tap(B::SELECT);
    app.shot("arp-help-note");
    app.tap(B::B);
    s.theme.visualizerType = ui::VisualizerType::GUIDE;
    app.shot("arp-hints");
    // L held: the panel says what L does here, not the clipboard of the screen below.
    {
        ui::Canvas c;
        s.lHeld = true;
        CHECK(ui::guide_lines(c, s).line[1].text == "L+\xE2\x86\x90/\xE2\x86\x92 start a note back or on");
        CHECK(ui::guide_lines(c, s).line[2].text == "L+A take notes of phrase");
        s.lHeld = false;
    }
    s.theme.visualizerType = ui::VisualizerType::OCTA;
    s.arp.row = ui::ArpRow::GATE;

    // A refused setting says why and writes nothing.
    s.settings.arp.jdRate     = 5;
    s.settings.arp.jdDuration = 40;
    app.shot("arp-refused");
    s.currentPhrase = 5;
    app.go_to(ui::ArpRow::WRITE);
    app.tap(B::A);
    CHECK(app.names(5, 2) == "--- --- " && !s.statusSuccess);
    app.tap(B::START);
    CHECK(!app.rig.host.is_playing());
    s.settings.arp.jdDuration = 100;
    app.shot("arp-jd08-32");
    app.tap(B::B);

    // The toggle in SETTINGS, and the other model's rows.
    s.currentScreen       = ui::ScreenType::SETTINGS;
    s.settingsCursor.row  = static_cast<int>(ui::SettingsRow::ARP);
    s.settingsCursor.column = 1;
    CHECK(ui::help_topic(s) == ui::HelpTopic::SET_ARP);
    app.chord(B::A, B::DPAD_RIGHT);
    CHECK(s.settings.arpModel == 1);
    app.shot("settings-arp");
    s.currentScreen = ui::ScreenType::PHRASE;
    s.currentPhrase = 8;
    s.settings.arp.notes = {64, 67, 60, -1, -1, -1, -1, -1};   // C E G again, E first
    app.shot("phrase");
    app.chord(B::R_SHIFT, B::A);
    CHECK(!ui::arp_row_visible(ui::ArpRow::TRANSPOSE, ArpModel::SUMMIT));
    app.go_to(ui::ArpRow::RHYTHM);
    CHECK(s.settings.arp.smRhythm == 16);
    app.shot("arp-summit-default");
    app.tap(B::SELECT);
    app.shot("arp-help-rhythm");
    app.tap(B::B);
    app.chord(B::A, B::DPAD_RIGHT, 20);   // 36 wraps to 3
    CHECK(s.settings.arp.smRhythm == 3);
    app.chord(B::A, B::B);
    CHECK(s.settings.arp.smRhythm == 16);
    app.go_to(ui::ArpRow::GATE);
    app.chord(B::A, B::DPAD_UP, 2);
    CHECK(s.settings.arp.smGate == 95);
    app.shot("arp-summit");
    // SYNC RATE goes on past 4, to a whole bar.
    app.go_to(ui::ArpRow::RATE);
    app.chord(B::A, B::DPAD_LEFT, 7);
    CHECK(s.settings.arp.smRate == 9);
    app.shot("arp-summit-rate-1");
    app.tap(B::SELECT);
    app.shot("arp-help-sync");
    app.tap(B::B);
    CHECK(ui::save_settings(app.fs, s.settings, s.theme));
    ui::SettingsValues slow;
    ui::Theme          slowTheme = s.theme;
    CHECK(ui::load_settings(app.fs, slow, slowTheme) && slow.arp.smRate == 9);
    s.settings.arp.smRhythm = 1;
    app.go_to(ui::ArpRow::WRITE);
    app.shot("arp-summit-rate-refused");
    s.settings.arp.smRhythm = 16;
    s.settings.arp.smRate   = ARP_RATE_16TH;
    app.go_to(ui::ArpRow::TYPE);
    app.chord(B::A, B::DPAD_LEFT, 2);
    CHECK(s.settings.arp.smType == ARP_SM_CHORD1);
    s.settings.arp.smRhythm = 1;
    s.settings.arp.smGate   = 127;
    app.shot("arp-summit-chord");
    app.go_to(ui::ArpRow::WRITE);
    app.tap(B::A);
    CHECK(app.phrase(8).steps[0].fx[0].type == FX_CHD);

    // Everything is in settings.json.
    s.settings.arp.start = -7;
    CHECK(ui::save_settings(app.fs, s.settings, s.theme));
    ui::SettingsValues back;
    ui::Theme          theme = s.theme;
    CHECK(ui::load_settings(app.fs, back, theme));
    CHECK(back.arpModel == 1 && back.arp.notes == s.settings.arp.notes && back.arp.start == -7 &&
          back.arp.smType == ARP_SM_CHORD1 && back.arp.velocities == s.settings.arp.velocities &&
          back.arp.seed == s.settings.arp.seed);
    // Settings saved with the old defaults load as they were.
    ui::SettingsValues old;
    old.arp = plain_of({60});
    CHECK(ui::save_settings(app.fs, old, s.theme));
    ui::SettingsValues kept;
    CHECK(ui::load_settings(app.fs, kept, theme));
    CHECK(kept.arp.jdOct == 0 && kept.arp.jdDuration == 100 && kept.arp.smRhythm == 1 &&
          kept.arp.smOctaves == 1 && kept.arp.smGate == 127);
    std::remove(app.fs.settings_path().c_str());
}

}  // namespace

int main(int argc, char** argv) {
    defaults();
    patterns();
    chords_and_limits();
    crossing();
    long_rates();
    shuffle_shown();
    sweep(ArpModel::JD08);
    sweep(ArpModel::SUMMIT);
    screen(argc > 1 ? argv[1] : "");
    std::printf("arp ok\n");
    return 0;
}
