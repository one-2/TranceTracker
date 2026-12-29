#pragma once

// FLANGER bus: one short modulated delay with feedback of either sign, per side; the right side's
// sweep is a quarter turn behind. Wet only.

#include "bus-fx.h"

struct BusFlanger final : BusFx {
    static constexpr int SIZE = 8192;   // MAN FF and DPTH FF: 40 ms at 192 kHz. A power of two

    float lineL[SIZE] = {}, lineR[SIZE] = {};
    int   at = 0;
    float phase = 0.0f, rate = 0.2f, depth = 0.5f, depthNow = 0.5f;
    float manualMs = 1.0f, manualNow = 1.0f, feedback = 0.0f, feedbackNow = 0.0f;

private:
    void clear() override {
        std::memset(lineL, 0, sizeof lineL);
        std::memset(lineR, 0, sizeof lineR);
        at    = 0;
        phase = 0.0f;
    }

    void apply(const songcore::BusFxCells& c) override {
        rate  = sweep(c[0], 0.02f, 10.0f);                 // RATE  Hz
        depth = unit(c[1]);                                // DPTH  0..±2 octaves of delay
        // FDBK  80 = none, above it positive, below it negative; ±0.95 at the ends.
        const float f = static_cast<float>(c[2] - 0x80) / (c[2] >= 0x80 ? 127.0f : 128.0f);
        feedback = 0.95f * f;
        manualMs = sweep(c[3], 0.1f, 10.0f);               // MAN   ms
        if (snap) {
            depthNow    = depth;
            manualNow   = manualMs;
            feedbackNow = feedback;
        }
    }

    float read(const float* line, float delay) const {
        const int   whole = static_cast<int>(delay);
        const float frac  = delay - static_cast<float>(whole);
        const float a = line[(at - whole) & (SIZE - 1)];
        const float b = line[(at - whole - 1) & (SIZE - 1)];
        return a + (b - a) * frac;
    }

    // Triangle, -1..1, of a phase 0..1.
    static float tri(float p) { return 1.0f - 4.0f * fabsf(p - 0.5f); }

    float delayFor(float lfo) const {
        const float ms = manualNow * powf(2.0f, 2.0f * depthNow * lfo);
        return fmaxf(1.0f, fminf(ms * 0.001f * sampleRate, SIZE - 2.0f));
    }

    void run(const float* inL, const float* inR, float* outL, float* outR, int n) override {
        const float step = smoothing(0.02f);
        for (int i = 0; i < n; ++i) {
            depthNow    += step * (depth - depthNow);
            manualNow   += step * (manualMs - manualNow);
            feedbackNow += step * (feedback - feedbackNow);
            phase += rate / sampleRate;
            if (phase >= 1.0f) phase -= 1.0f;
            const float quarter = phase < 0.75f ? phase + 0.25f : phase - 0.75f;
            const float l = read(lineL, delayFor(tri(phase)));
            const float r = read(lineR, delayFor(tri(quarter)));
            lineL[at] = inL[i] + feedbackNow * l;
            lineR[at] = inR[i] + feedbackNow * r;
            outL[i] = l;
            outR[i] = r;
            at = (at + 1) & (SIZE - 1);
        }
    }

    // A full second: at 0.95 feedback the line rings on well after the input stops.
    int quietSpan() const override { return static_cast<int>(sampleRate); }
};
