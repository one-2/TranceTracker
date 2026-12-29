#pragma once

// COMP bus: a feed-forward compressor with an RMS detector and a soft knee, in the manner of the
// dbx 166 class of studio compressors. It is not a model of any unit. Both channels take one gain.

#include "bus-fx.h"

struct BusComp final : BusFx {
    static constexpr float KNEE_DB    = 6.0f;
    static constexpr float RMS_SECONDS = 0.005f;

    float threshDb = -18.0f, slope = 0.75f, attack = 1.0f, release = 1.0f;
    float releaseSeconds = 0.2f;
    float makeup = 1.0f, makeupTarget = 1.0f, smoothStep = 1.0f, rmsStep = 1.0f;
    float power = 0.0f;     // the detector: mean square
    float reduction = 0.0f; // dB taken off, >= 0

    // The gain to take off, in dB, for a level `over` dB above the threshold.
    float reductionFor(float over) const {
        if (over <= -0.5f * KNEE_DB) return 0.0f;
        if (over >= 0.5f * KNEE_DB) return slope * over;
        const float x = over + 0.5f * KNEE_DB;
        return slope * x * x / (2.0f * KNEE_DB);
    }

private:
    void clear() override {
        power = reduction = 0.0f;
    }

    void apply(const songcore::BusFxCells& c) override {
        threshDb     = -48.0f + 48.0f * unit(c[0]);        // THR  -48..0 dBFS
        slope        = unit(c[1]);                         // RAT  1:1 .. infinity:1
        attack       = smoothing(sweep(c[2], 0.0001f, 0.2f));
        releaseSeconds = sweep(c[3], 0.02f, 2.0f);
        release      = smoothing(releaseSeconds);
        makeupTarget = from_db(24.0f * unit(c[4]));        // GAIN 0..+24 dB
        rmsStep      = smoothing(RMS_SECONDS);
        smoothStep   = smoothing(0.01f);
        if (snap) makeup = makeupTarget;
    }

    void run(const float* inL, const float* inR, float* outL, float* outR, int n) override {
        for (int i = 0; i < n; ++i) {
            const float l = inL[i], r = inR[i];
            power += rmsStep * (0.5f * (l * l + r * r) - power);
            if (power < 1.0e-12f) power = 0.0f;
            const float db     = 10.0f * log10f(power + 1.0e-12f);
            const float target = reductionFor(db - threshDb);
            reduction += (target > reduction ? attack : release) * (target - reduction);
            makeup += smoothStep * (makeupTarget - makeup);
            const float g = from_db(-reduction) * makeup;
            outL[i] = l * g;
            outR[i] = r * g;
        }
    }

    // A sleeping bus keeps its reduction, so the release must end first: 0.1 s for the detector to
    // fall, then six time constants, which leave 0.25% of the reduction.
    int quietSpan() const override {
        return static_cast<int>(sampleRate * (0.1f + 6.0f * releaseSeconds));
    }
};
