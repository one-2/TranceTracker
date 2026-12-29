#pragma once

// FILTER bus: the MS-20 style Korg 35 filter. LP is primitives/k35-filter.h. HP is the same circuit's
// high-pass, written from the Zavalishin topology-preserving form, with the same saturating loop.

#include "../primitives/finite.h"
#include "../primitives/k35-filter.h"
#include "bus-fx.h"

// The Korg 35 high-pass, one channel.
struct K35HighPass {
    float z1 = 0.0f, z2 = 0.0f, z3 = 0.0f;   // the input high-pass, the loop's high-pass and low-pass

    void reset() { z1 = z2 = z3 = 0.0f; }

    // `c` is K35Filter::coeffs: G, k and the loop's alpha are the same numbers for both.
    inline float process(const K35Filter::Coeffs& c, float in) {
        const float inv = 1.0f - c.G;   // 1 / (1 + g)
        const float y1  = in - lpf(c.G, in, z1);
        const float s35 = inv * z3 - c.G * inv * z2;
        const float u   = c.k * c.alpha * (y1 + s35);
        const float y   = tanhf(K35Filter::SATURATION * u) / K35Filter::SATURATION;
        const float hp  = y - lpf(c.G, y, z2);
        lpf(c.G, hp, z3);
        return y / c.k;
    }

    static inline float lpf(float G, float x, float& z) {
        const float v = (x - z) * G;
        const float y = v + z;
        z = v + y;
        return y;
    }
};

struct BusFilter final : BusFx {
    K35Filter   lpL, lpR;
    K35HighPass hpL, hpR;
    int         mode = 0;
    float       hz = 1000.0f, hzTarget = 1000.0f, res = 0.0f;
    float       pre = 0.5f, post = 1.0f;

private:
    void clear() override {
        lpL.reset();
        lpR.reset();
        hpL.reset();
        hpR.reset();
    }

    void apply(const songcore::BusFxCells& c) override {
        const int m = c[0] != 0 ? 1 : 0;
        if (m != mode) clear();
        mode     = m;
        hzTarget = fminf(sweep(c[1], 20.0f, 20000.0f), sampleRate * 0.3f);
        if (snap) hz = hzTarget;
        res = unit(c[2]);
        // DRIV 00..FF: 0..24 dB into the saturator. ⚠️ The low-pass's own tanh is +6 dB, hence the 0.5.
        const float drive = from_db(24.0f * unit(c[3]));
        pre  = (mode == 0 ? 0.5f : 1.0f) * drive;
        post = 1.0f / sqrtf(drive);
    }

    void run(const float* inL, const float* inR, float* outL, float* outR, int n) override {
        // The cutoff moves once a block, a quarter of the way there in pitch.
        hz *= powf(hzTarget / hz, 0.25f);
        const K35Filter::Coeffs c = K35Filter::coeffs(hz, res, sampleRate);
        if (mode == 0) {
            lpL.c = lpR.c = c;
            for (int i = 0; i < n; ++i) {
                outL[i] = lpL.process(inL[i] * pre) * post;
                outR[i] = lpR.process(inR[i] * pre) * post;
            }
        } else {
            for (int i = 0; i < n; ++i) {
                outL[i] = hpL.process(c, inL[i] * pre) * post;
                outR[i] = hpR.process(c, inR[i] * pre) * post;
            }
        }
        // A loop that ran away starts again rather than stay broken. ⚠️ Tested by the bits: see finite.h.
        const float last[2] = {outL[n - 1], outR[n - 1]};
        float       safe[2];
        copy_finite(safe, last, 2);
        if (std::memcmp(safe, last, sizeof safe) != 0) clear();
        copy_finite(outL, outL, n);
        copy_finite(outR, outR, n);
    }
};
