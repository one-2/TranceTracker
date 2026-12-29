#pragma once

// PREAMP bus: the drive of an analog mixer's input stage, as a generic effect: an asymmetric
// waveshaper run at four times the rate, then TONE (a one-pole low-pass) and LEVEL. It is not a model
// of any unit.

#include "bus-fx.h"

// Sixth-order Butterworth low-pass as three biquads (transposed direct form II): the guard filter on
// each side of the waveshaper. Recursive rather than linear-phase: it delays the wet signal by a few
// samples only, so the return does not comb against the dry track as a long FIR would.
struct PreampGuard {
    static constexpr int STAGES = 3;
    struct Coeffs { float b0[STAGES], a1[STAGES], a2[STAGES]; };

    float s1[STAGES] = {}, s2[STAGES] = {};

    void reset() {
        for (int k = 0; k < STAGES; ++k) s1[k] = s2[k] = 0.0f;
    }

    // `cutoff` as a fraction of the rate the filter runs at.
    static Coeffs design(float cutoff) {
        static constexpr float Q[STAGES] = {0.51763809f, 0.70710678f, 1.93185165f};
        const float w = BusFx::TWO_PI * cutoff, cs = cosf(w), sn = sinf(w);
        Coeffs c{};
        for (int k = 0; k < STAGES; ++k) {
            const float alpha = sn / (2.0f * Q[k]);
            c.b0[k] = 0.5f * (1.0f - cs) / (1.0f + alpha);   // b1 = 2·b0, b2 = b0
            c.a1[k] = -2.0f * cs / (1.0f + alpha);
            c.a2[k] = (1.0f - alpha) / (1.0f + alpha);
        }
        return c;
    }

    inline float process(const Coeffs& c, float x) {
        for (int k = 0; k < STAGES; ++k) {
            const float y = c.b0[k] * x + s1[k];
            s1[k] = 2.0f * c.b0[k] * x - c.a1[k] * y + s2[k];
            s2[k] = c.b0[k] * x - c.a2[k] * y;
            x = y;
        }
        return x;
    }
};

struct BusPreamp final : BusFx {
    static constexpr int   OVER = 4;
    static constexpr float BIAS_NEGATIVE = 0.6f;   // the lower half saturates later: even harmonics

    PreampGuard::Coeffs guard{};
    PreampGuard upL, upR, downL, downR;
    float gain = 1.0f, gainTarget = 1.0f, level = 1.0f, levelTarget = 1.0f;
    float tone = 1.0f, toneL = 0.0f, toneR = 0.0f;
    float dcCoeff = 0.999f, dcInL = 0.0f, dcInR = 0.0f, dcOutL = 0.0f, dcOutR = 0.0f;

    // Slope 1 at zero on both sides; the top stops at 1, the bottom at -1/0.6.
    static float shape(float x) {
        return x >= 0.0f ? x / (1.0f + x) : x / (1.0f - BIAS_NEGATIVE * x);
    }

private:
    void clear() override {
        upL.reset();
        upR.reset();
        downL.reset();
        downR.reset();
        toneL = toneR = dcInL = dcInR = dcOutL = dcOutR = 0.0f;
    }

    void apply(const songcore::BusFxCells& c) override {
        gainTarget  = from_db(36.0f * unit(c[0]));                   // DRIV  0..+36 dB
        const float hz = sweep(c[1], 800.0f, 20000.0f);              // TONE
        tone        = 1.0f - expf(-TWO_PI * fminf(hz, sampleRate * 0.45f) / sampleRate);
        levelTarget = static_cast<float>(c[2]) / 128.0f;             // LVL   80 = unity
        guard       = PreampGuard::design(0.45f / OVER);
        dcCoeff     = expf(-TWO_PI * 10.0f / sampleRate);
        if (snap) {
            gain  = gainTarget;
            level = levelTarget;
        }
    }

    float channel(PreampGuard& up, PreampGuard& down, float in) {
        float out = 0.0f;
        for (int k = 0; k < OVER; ++k) {
            // Zeros between the samples, times OVER to keep the level.
            const float x = up.process(guard, k == 0 ? in * OVER : 0.0f);
            out = down.process(guard, shape(x * gain));
        }
        return out;
    }

    void run(const float* inL, const float* inR, float* outL, float* outR, int n) override {
        const float step = smoothing(0.01f);
        for (int i = 0; i < n; ++i) {
            gain  += step * (gainTarget - gain);
            level += step * (levelTarget - level);
            const float l = channel(upL, downL, inL[i]);
            const float r = channel(upR, downR, inR[i]);
            // The asymmetry leaves an offset behind: a 10 Hz high-pass takes it out.
            dcOutL = l - dcInL + dcCoeff * dcOutL;
            dcOutR = r - dcInR + dcCoeff * dcOutR;
            dcInL  = l;
            dcInR  = r;
            toneL += tone * (dcOutL - toneL);
            toneR += tone * (dcOutR - toneR);
            // Drive raises a quiet signal; half of it, in dB, comes back off here.
            const float out = level / sqrtf(gain);
            outL[i] = toneL * out;
            outR[i] = toneR * out;
        }
    }
};
