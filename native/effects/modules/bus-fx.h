#pragma once

// What a send bus's effect after DELAY is to the engine: built on the control thread, run on the audio
// thread. Nothing here allocates after construction. Stereo in, wet only out.

#include <cmath>
#include <cstring>

#include "../../songcore/send_cells.h"
#include "../primitives/bus-sleep.h"

struct BusFx {
    static constexpr float TWO_PI = 6.28318530717958647692f;

    BusSleep sleep;
    float    sampleRate = 44100.0f;
    // True until the first cells after a reset: they are taken at once, later ones glide.
    bool     snap = true;

    virtual ~BusFx() = default;

    void reset(float sr) {
        sampleRate = sr;
        sleep.reset();
        snap = true;
        clear();
    }
    void setParams(const songcore::BusFxCells& cells) {
        apply(cells);
        snap = false;
    }
    void process(const float* inL, const float* inR, float* outL, float* outR, int n) {
        if (sleep.skip(inL, inR, n)) {
            std::memset(outL, 0, sizeof(float) * static_cast<size_t>(n));
            std::memset(outR, 0, sizeof(float) * static_cast<size_t>(n));
            return;
        }
        run(inL, inR, outL, outR, n);
        sleep.observe(inL, inR, outL, outR, n, quietSpan());
    }

    // A cell 00-FF as 0..1, and as an exponential sweep from `lo` to `hi`.
    static float unit(int cell) { return static_cast<float>(cell) / 255.0f; }
    static float sweep(int cell, float lo, float hi) { return lo * powf(hi / lo, unit(cell)); }
    static float from_db(float db) { return powf(10.0f, db / 20.0f); }
    // A one-pole's step per sample for a time constant of `seconds`.
    float smoothing(float seconds) const { return 1.0f - expf(-1.0f / (seconds * sampleRate)); }

private:
    virtual void clear() = 0;
    virtual void apply(const songcore::BusFxCells& cells) = 0;
    virtual void run(const float* inL, const float* inR, float* outL, float* outR, int n) = 0;
    // How long silence must last before nothing audible is left inside, in frames.
    virtual int quietSpan() const { return static_cast<int>(sampleRate * 0.05f); }
};
