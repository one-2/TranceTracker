#pragma once

// MVERB bus: the MidiVerb, MidiVerb II and Midifex programs (mverb-programs.h). The bus goes in mono,
// is resampled to the unit's rate, runs on 16-bit data there and comes back in stereo.
//
// The resampler is one windowed-sinc low-pass (Blackman, 32 unit samples long, cut at 10.1 kHz), used
// in both directions. It delays the sound by 32 unit samples (1.4 ms).

#include <algorithm>

#include "bus-fx.h"
#include "mverb-programs.h"

struct BusMverb final : BusFx {
    static constexpr int   HALF  = 16;     // the kernel's half length, in unit samples
    static constexpr int   POINTS = 256;   // table points per unit sample
    static constexpr float CUTOFF = 0.43f; // of the unit's rate
    static constexpr int   RING  = 2048;   // host input: covers 2 * HALF unit samples up to 768 kHz
    static constexpr int   WET_RING = 2 * HALF;   // unit output, a power of two; not OUT, a Windows macro
    static constexpr float FADE_SECONDS = 0.005f;

    MverbMachine machine;
    float kernel[2 * HALF * POINTS + 2];
    float in[RING] = {};
    float wetRingL[WET_RING] = {}, wetRingR[WET_RING] = {};
    int    inAt = 0, outAt = 0;
    double phase = 0.0;          // unit samples since the newest one
    int    curUnit = 1, program = 0;
    int    wantUnit = 1, wantProgram = 0;
    float  gain = 1.0f, inGain = 1.0f;

    BusMverb() {
        const float pi = 0.5f * TWO_PI;
        for (int i = 0; i <= 2 * HALF * POINTS + 1; ++i) {
            const float t = static_cast<float>(i) / POINTS - HALF;   // unit samples from the centre
            const float x = TWO_PI * CUTOFF * t;
            const float sinc = fabsf(x) < 1e-6f ? 1.0f : sinf(x) / x;
            const float w = fabsf(t) >= HALF ? 0.0f
                          : 0.42f + 0.5f * cosf(pi * t / HALF) + 0.08f * cosf(TWO_PI * t / HALF);
            kernel[i] = 2.0f * CUTOFF * sinc * w;
        }
    }

private:
    // The low-pass at `t` unit samples from its centre.
    float at(double t) const {
        const double x = (t + HALF) * POINTS;
        if (x <= 0.0 || x >= 2.0 * HALF * POINTS) return 0.0f;
        const int   i = static_cast<int>(x);
        const float f = static_cast<float>(x - i);
        return kernel[i] + (kernel[i + 1] - kernel[i]) * f;
    }

    void clearOutput() {
        std::memset(wetRingL, 0, sizeof wetRingL);
        std::memset(wetRingR, 0, sizeof wetRingR);
    }

    void load() {
        curUnit = wantUnit;
        program = wantProgram;
        machine.select(curUnit, program);
        clearOutput();
    }

    void clear() override {
        std::memset(in, 0, sizeof in);
        clearOutput();
        inAt = outAt = 0;
        phase = 0.0;
        gain  = 1.0f;
    }

    // UNIT, PROG, IN, DEFEAT. A new program waits for `run` to fade the old one out.
    void apply(const songcore::BusFxCells& c) override {
        wantUnit    = std::min(std::max(c[0], 0), MverbMachine::UNITS - 1);
        wantProgram = songcore::bus_mverb_has_defeat(wantUnit) && c[songcore::BUS_MVERB_DEFEAT]
                          ? songcore::BUS_MVERB_DEFEAT_PROGRAM
                          : std::min(std::max(c[1], 0), songcore::bus_mverb_programs(wantUnit) - 1);
        inGain      = static_cast<float>(c[2]) / 128.0f;
        if (snap) load();
    }

    // One sample at the unit's rate, from the input low-passed around its moment.
    void step(double perHost) {
        const int first = static_cast<int>(std::ceil(phase / perHost));
        const int last  = std::min(static_cast<int>((phase + 2 * HALF) / perHost), RING - 1);
        float sum = 0.0f;
        for (int age = first; age <= last; ++age)
            sum += in[(inAt - age) & (RING - 1)] * at(age * perHost - phase - HALF);
        const float x = std::min(std::max(sum * static_cast<float>(perHost) * inGain, -1.0f), 1.0f);
        // 16 bits, then down to the units' 13, as midiverb.c does.
        const int16_t wide = static_cast<int16_t>(x * 32767.0f);
        int16_t l = 0, r = 0;
        machine.tick(static_cast<int16_t>(wide >> 3), l, r);
        outAt = (outAt + 1) & (WET_RING - 1);
        wetRingL[outAt] = widen(l);
        wetRingR[outAt] = widen(r);
    }

    static float widen(int16_t v) {
        return static_cast<float>(std::min(std::max(v * 8, -32768), 32767)) / 32768.0f;
    }

    void run(const float* inL, const float* inR, float* outL, float* outR, int n) override {
        const double perHost = MverbMachine::RATE / sampleRate;   // unit samples per host sample
        const float  fade    = 1.0f / (FADE_SECONDS * sampleRate);
        for (int i = 0; i < n; ++i) {
            const bool change = wantUnit != curUnit || wantProgram != program;
            gain = change ? std::max(gain - fade, 0.0f) : std::min(gain + fade, 1.0f);
            if (change && gain == 0.0f) load();

            inAt = (inAt + 1) & (RING - 1);
            in[inAt] = 0.5f * (inL[i] + inR[i]);
            phase += perHost;
            while (phase >= 1.0) {
                phase -= 1.0;
                step(perHost);
            }
            // The kernel at `age + phase - HALF`: whole samples apart, so every age has the same place
            // between two table points. Found once, not by `at` per tap: 24% of the module.
            const double x = phase * POINTS;
            const int    point = static_cast<int>(x);
            const float  f = static_cast<float>(x - point);
            float l = 0.0f, r = 0.0f;
            for (int age = 0; age < WET_RING; ++age) {
                const float* tap = kernel + age * POINTS + point;
                const float  k = tap[0] + (tap[1] - tap[0]) * f;
                l += wetRingL[(outAt - age) & (WET_RING - 1)] * k;
                r += wetRingR[(outAt - age) & (WET_RING - 1)] * k;
            }
            outL[i] = l * gain;
            outR[i] = r * gain;
        }
    }

    // The programs' memory is 16384 samples, 0.7 s.
    int quietSpan() const override { return static_cast<int>(sampleRate * 0.75f); }
};
