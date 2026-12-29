#pragma once

// CHORUS bus: a Juno style stereo BBD chorus. Two delay lines, one LFO, the right line's modulation
// inverted. Only the delayed signal comes out: the dry path is the track itself.
//
// New code. No code is copied. The rates, LFO shapes, depths, the 3 ms centre and the 14 kHz line
// filter follow docs/CHORUS_SPEC.md of https://github.com/kayrockscreenprinting/ultramaster_kr106
// (GPL-3.0), commit bc15caee5843ab238a25d0969e68d57db2b1615f, which measured them on hardware.
// Differences: the depth of I and II is 2.9 ms (the spec's 3.2 would take the delay below zero), and
// the line's gain is 1, not 1.5: WET sets the level.

#include "bus-fx.h"

struct BusChorus final : BusFx {
    static constexpr int   SIZE = 2048;   // 10 ms at 192 kHz, a power of two
    static constexpr float CENTRE_MS = 3.0f;

    float lineL[SIZE] = {}, lineR[SIZE] = {};
    int   at = 0;
    int   mode = 0;
    float phase = 0.0f, rate = 0.45f, depthMs = 2.9f, depthNow = 2.9f, lpCoeff = 1.0f;
    float lpL = 0.0f, lpR = 0.0f;

private:
    void clear() override {
        std::memset(lineL, 0, sizeof lineL);
        std::memset(lineR, 0, sizeof lineR);
        at    = 0;
        phase = 0.0f;
        lpL = lpR = 0.0f;
    }

    void apply(const songcore::BusFxCells& c) override {
        static constexpr float RATE[3]  = {0.45f, 0.67f, 8.0f};     // I, II, I+II
        static constexpr float DEPTH[3] = {2.9f, 2.9f, 0.42f};
        mode    = c[0] < 0 ? 0 : (c[0] > 2 ? 2 : c[0]);
        rate    = RATE[mode];
        depthMs = DEPTH[mode];
        if (snap) depthNow = depthMs;
        lpCoeff = 1.0f - expf(-TWO_PI * fminf(14000.0f, sampleRate * 0.45f) / sampleRate);
    }

    // `delay` in samples behind the write head, linearly interpolated.
    float read(const float* line, float delay) const {
        const int   whole = static_cast<int>(delay);
        const float frac  = delay - static_cast<float>(whole);
        const float a = line[(at - whole) & (SIZE - 1)];
        const float b = line[(at - whole - 1) & (SIZE - 1)];
        return a + (b - a) * frac;
    }

    void run(const float* inL, const float* inR, float* outL, float* outR, int n) override {
        const float perMs = sampleRate * 0.001f;
        for (int i = 0; i < n; ++i) {
            lineL[at] = inL[i];
            lineR[at] = inR[i];
            phase += rate / sampleRate;
            if (phase >= 1.0f) phase -= 1.0f;
            // I and II sweep in a triangle, I+II in a sine.
            const float lfo = mode == 2 ? sinf(TWO_PI * phase) : 1.0f - 4.0f * fabsf(phase - 0.5f);
            depthNow += 0.001f * (depthMs - depthNow);
            const float dl = fminf((CENTRE_MS + depthNow * lfo) * perMs, SIZE - 2.0f);
            const float dr = fminf((CENTRE_MS - depthNow * lfo) * perMs, SIZE - 2.0f);
            lpL += lpCoeff * (read(lineL, dl) - lpL);
            lpR += lpCoeff * (read(lineR, dr) - lpR);
            outL[i] = lpL;
            outR[i] = lpR;
            at = (at + 1) & (SIZE - 1);
        }
    }
};
