#pragma once

// The condition of a user's own synth (ticket #80): NEW, PRE-LOVED, BEAT-UP or BUSTED. Each unit has a
// seed, so its errors are its own and stay. It depends on nothing else in native/.
//
// NEW is in factory adjustment: inside the maker's service-note tolerance, else exact. The steps for worn
// units are OUR DESIGN VALUES, not hardware facts: no manual we read says how far a unit drifts with age.
// The figures and their sources: docs/TABLETOP.md, "Condition of a synth".

#include <cstdint>

namespace synth::unit {

// The units with analog parts. The first four are numbered as the virtual-analog engines (va-voice.h).
// ⚠️ Append only: settings.json names them.
enum Unit { ACID, POLY, MONO, SUCKER, BOOM, UNITS };
enum Age { NEW, PRE_LOVED, BEAT_UP, BUSTED, AGES };

// A unit in 32 bits, so the audio thread reads it whole: 24 of seed, 2 of age, 1 of fault, and ON.
// 0: no condition, the unit as modelled.
constexpr uint32_t ON = 0x80000000u;
constexpr uint32_t pack(uint32_t seed, int age, bool fault) {
    return ON | (seed & 0x00FFFFFFu) | (static_cast<uint32_t>(age & 3) << 24) | (fault ? 1u << 26 : 0u);
}
constexpr int  age_of(uint32_t p) { return static_cast<int>(p >> 24 & 3u); }
constexpr bool fault_of(uint32_t p) { return (p >> 26 & 1u) != 0; }

// The most each age is off. A DCO keeps its pitch from a clock, so it moves much less than a VCO.
constexpr float VCO_CENTS[AGES]  = {1.0f, 8.0f, 20.0f, 45.0f};
constexpr float DCO_CENTS[AGES]  = {0.0f, 2.0f, 5.0f, 10.0f};
constexpr float DRUM_CENTS[AGES] = {0.0f, 12.0f, 30.0f, 60.0f};
constexpr int   CUTOFF_STEPS[AGES] = {0, 5, 12, 24};   // of the knob's 255
constexpr float LEVEL_LOSS[AGES] = {0.0f, 0.06f, 0.16f, 0.30f};   // share of the level: up to 0.2 to 3.1 dB

// ACID's fault, low batteries. The manual says the sound "becomes inferior"; how is our design.
constexpr float LOW_BATT_CENTS = -30.0f;
constexpr int   LOW_BATT_CUTOFF = -12;
constexpr float LOW_BATT_GAIN = 0.7f;

// What one voice circuit is off by. The default: nothing.
struct Wear {
    float semitones = 0.0f;
    int   cutoff = 0;      // of 255
    float gain = 1.0f;
};

// -1..1, the same for the same seed and place.
constexpr float spread(uint32_t seed, uint32_t place) {
    uint32_t x = seed * 0x9E3779B1u ^ (place + 1u) * 0x85EBCA6Bu;
    x ^= x >> 16;
    x *= 0x7FEB352Du;
    x ^= x >> 15;
    x *= 0x846CA68Bu;
    x ^= x >> 16;
    return static_cast<float>(x >> 8) / 8388607.5f - 1.0f;
}

// At least half of the most, either way, so that each age is heard on each unit.
constexpr float away(uint32_t seed, uint32_t place) {
    const float s = spread(seed, place);
    return s < 0.0f ? -0.5f + 0.5f * s : 0.5f + 0.5f * s;
}

// Voice circuit `card` of the unit: a chord note on POLY, a drum on BOOM, else 0.
inline Wear wear(int unit, uint32_t packed, int card) {
    Wear w;
    if (!(packed & ON) || unit < 0 || unit >= UNITS) return w;
    const uint32_t seed = packed & 0x00FFFFFFu;
    const int      age = age_of(packed);
    const uint32_t at = static_cast<uint32_t>(unit * 64 + card * 4);
    const bool     dco = unit == POLY || unit == SUCKER;
    // A DCO unit has one master tune for all its notes; its filters and levels differ note by note.
    const float cents = unit == BOOM ? DRUM_CENTS[age] * away(seed, at)
                        : dco        ? DCO_CENTS[age] * away(seed, static_cast<uint32_t>(unit * 64))
                                     : VCO_CENTS[age] * away(seed, at);
    w.semitones = cents / 100.0f;
    const float cut = static_cast<float>(CUTOFF_STEPS[age]) * away(seed, at + 1);
    w.cutoff = static_cast<int>(cut < 0.0f ? cut - 0.5f : cut + 0.5f);
    w.gain = 1.0f - LEVEL_LOSS[age] * (0.5f + 0.5f * spread(seed, at + 2));
    if (unit == ACID && fault_of(packed)) {
        w.semitones += LOW_BATT_CENTS / 100.0f;
        w.cutoff += LOW_BATT_CUTOFF;
        w.gain *= LOW_BATT_GAIN;
    }
    return w;
}

}  // namespace synth::unit
