#pragma once

// BBD bus: a bucket-brigade delay. A port of the lo-fi delay of Chowdhury DSP's BYOD:
// chowdsp::BBD::BBDDelayLine with 65536 stages and its input and output filters (the Holters-Parker
// method, GPL-3.0, ../vendor/chowdsp/), without JUCE and xsimd. TIME moves the clock of the line, so a
// turn bends the pitch of the repeats. TONE is the cut-off of both filters, 500 Hz to 10 kHz. Left and
// right have a line each. FDBK is BYOD's curve and stops at 0.70.
// ⚠️ Unlike BYOD the line's gain is set to 1: the filters gain up to 1.6 at TONE FF and 44.1 kHz, and
// with that in the loop the repeats grew without end.

#include <vector>

#include "../../songcore/bus_fx.h"
#include "../glide.h"
#include "../primitives/finite.h"
#include "bus-fx.h"

struct BbdLine {
    static constexpr int STAGES = 4 * 16384;
    static constexpr int POLES = 4;

    // Four complex numbers.
    struct Quad {
        float re[POLES] = {}, im[POLES] = {};

        static Quad product(const Quad& a, const Quad& b) {
            Quad out;
            for (int k = 0; k < POLES; ++k) {
                out.re[k] = a.re[k] * b.re[k] - a.im[k] * b.im[k];
                out.im[k] = a.re[k] * b.im[k] + a.im[k] * b.re[k];
            }
            return out;
        }
        // Each number to a real power.
        static Quad power(const Quad& a, float exponent) {
            Quad out;
            for (int k = 0; k < POLES; ++k) {
                const float size  = powf(hypotf(a.re[k], a.im[k]), exponent);
                const float angle = atan2f(a.im[k], a.re[k]) * exponent;
                out.re[k] = size * cosf(angle);
                out.im[k] = size * sinf(angle);
            }
            return out;
        }
        // A dead tail is set to zero, so that it never reaches the slow denormal numbers.
        void flush() {
            for (int k = 0; k < POLES; ++k)
                if (fabsf(re[k]) + fabsf(im[k]) < 1e-18f) re[k] = im[k] = 0.0f;
        }
    };

    std::vector<float> buffer = std::vector<float>(STAGES + 1, 0.0f);
    float ts = 1.0f / 44100.0f, tsBbd = 1.0f / 44100.0f;
    float tn = 0.0f, last = 0.0f, h0 = 1.0f, gain = 1.0f;
    int   at = 0;
    bool  even = true;

    Quad inPole, inCoef, inG, inStep, inState;
    Quad outPole, outCoef, outMult, outG, outStep, outState;
    float inAngle[POLES] = {}, outAngle[POLES] = {};

    void prepare(float sampleRate) {
        ts = tsBbd = 1.0f / sampleRate;
        tn = last = 0.0f;
        at = 0;
        even = true;
        std::fill(buffer.begin(), buffer.end(), 0.0f);
        inState = outState = Quad{};
        h0 = 0.0f;
        for (int k = 0; k < POLES; ++k) {
            const float size = OUT_POLE_RE[k] * OUT_POLE_RE[k] + OUT_POLE_IM[k] * OUT_POLE_IM[k];
            outCoef.re[k] = (OUT_ROOT_RE[k] * OUT_POLE_RE[k] + OUT_ROOT_IM[k] * OUT_POLE_IM[k]) / size;
            outCoef.im[k] = (OUT_ROOT_IM[k] * OUT_POLE_RE[k] - OUT_ROOT_RE[k] * OUT_POLE_IM[k]) / size;
            h0 -= outCoef.re[k];
        }
    }

    void setFilter(float hz) {
        const float inScale = hz / 9900.0f, outScale = hz / 9500.0f;   // the filters' own cut-offs
        for (int k = 0; k < POLES; ++k) {
            const float inSize = expf(IN_POLE_RE[k] * inScale * ts), outSize = expf(OUT_POLE_RE[k] * outScale * ts);
            inAngle[k]    = IN_POLE_IM[k] * inScale * ts;
            outAngle[k]   = OUT_POLE_IM[k] * outScale * ts;
            inPole.re[k]  = inSize * cosf(inAngle[k]);
            inPole.im[k]  = inSize * sinf(inAngle[k]);
            outPole.re[k] = outSize * cosf(outAngle[k]);
            outPole.im[k] = outSize * sinf(outAngle[k]);
            inCoef.re[k]  = IN_ROOT_RE[k] * inScale * ts;
            inCoef.im[k]  = IN_ROOT_IM[k] * inScale * ts;
        }
        outMult = Quad::product(outCoef, outPole);
        // What a constant input comes out as, turned back to 1.
        float dc = 0.0f;
        for (int k = 0; k < POLES; ++k) {
            const float re = 1.0f - inPole.re[k], im = -inPole.im[k];
            dc += (inCoef.re[k] * re + inCoef.im[k] * im) / (re * re + im * im);
        }
        gain = 1.0f / (h0 * dc);
    }

    // The clock that gives this delay: two ticks move one sample a stage on.
    void setDelay(float seconds) {
        seconds = fmaxf(ts, seconds - ts);
        tsBbd = fmaxf(ts * 0.01f, seconds / (2.0f * STAGES));
        for (int k = 0; k < POLES; ++k) {
            const float in = inAngle[k] * 2.0f * tsBbd, out = -outAngle[k] * 2.0f * tsBbd;
            inStep.re[k]  = cosf(in);
            inStep.im[k]  = sinf(in);
            outStep.re[k] = cosf(out);
            outStep.im[k] = sinf(out);
        }
    }

    // Where the clock stands against the samples; the original does this once a block.
    void align() {
        inG  = Quad::product(inCoef, Quad::power(inPole, tn));
        outG = Quad::product(outMult, Quad::power(outPole, 1.0f - tn));
    }

    float process(float u) {
        Quad sum;
        while (tn < ts) {
            if (even) {
                inG = Quad::product(inStep, inG);
                float v = 0.0f;
                for (int k = 0; k < POLES; ++k) v += inG.re[k] * inState.re[k] - inG.im[k] * inState.im[k];
                buffer[static_cast<size_t>(at++)] = fabsf(v) < 1e-20f ? 0.0f : v;
                at = at <= STAGES ? at : 0;
            } else {
                const float read = buffer[static_cast<size_t>(at)];
                const float delta = read - last;
                last = read;
                outG = Quad::product(outStep, outG);
                for (int k = 0; k < POLES; ++k) {
                    sum.re[k] += outG.re[k] * delta;
                    sum.im[k] += outG.im[k] * delta;
                }
            }
            even = !even;
            tn += tsBbd;
        }
        tn -= ts;

        inState = Quad::product(inPole, inState);
        for (int k = 0; k < POLES; ++k) inState.re[k] += u;
        inState.flush();
        outState = Quad::product(outPole, outState);
        float out = h0 * last;
        for (int k = 0; k < POLES; ++k) {
            outState.re[k] += sum.re[k];
            outState.im[k] += sum.im[k];
            out += outState.re[k];
        }
        outState.flush();
        return out * gain;
    }

    // The anti-aliasing and reconstruction filters' roots and poles, as chowdsp_BBDFilterBank.h has them.
    static constexpr float IN_ROOT_RE[POLES] = {-10329.2715f, -10329.2715f, 366.990557f, 366.990557f};
    static constexpr float IN_ROOT_IM[POLES] = {-329.848f, 329.848f, -1811.4318f, 1811.4318f};
    static constexpr float IN_POLE_RE[POLES] = {-55482.0f, -55482.0f, -26292.0f, -26292.0f};
    static constexpr float IN_POLE_IM[POLES] = {-25082.0f, 25082.0f, -59437.0f, 59437.0f};
    static constexpr float OUT_ROOT_RE[POLES] = {-11256.0f, -11256.0f, -13802.0f, -13802.0f};
    static constexpr float OUT_ROOT_IM[POLES] = {-99566.0f, 99566.0f, -24606.0f, 24606.0f};
    static constexpr float OUT_POLE_RE[POLES] = {-51468.0f, -51468.0f, -26276.0f, -26276.0f};
    static constexpr float OUT_POLE_IM[POLES] = {-21437.0f, 21437.0f, -59699.0f, 59699.0f};
};

struct BusBbd final : BusFx {
    static constexpr float GLIDE_SECONDS = 0.1f;   // TIME and TONE, as BYOD

    BbdLine left, right;
    Ramp    time, tone;   // seconds and Hz
    float   feedback = 0.0f, feedbackTarget = 0.0f, level = 1.0f, levelTarget = 1.0f;
    float   echoL = 0.0f, echoR = 0.0f, inputL = 0.0f, inputR = 0.0f;

private:
    void clear() override {
        left.prepare(sampleRate);
        right.prepare(sampleRate);
        time = tone = Ramp{};
        echoL = echoR = inputL = inputR = 0.0f;
    }

    void apply(const songcore::BusFxCells& c) override {
        const int frames = static_cast<int>(GLIDE_SECONDS * sampleRate);
        time.set(songcore::bus_bbd_ms(c[0]) / 1000.0f, !snap, frames);                        // TIME
        feedbackTarget = powf(unit(c[1]) * 0.67f, 0.9f);                                      // FDBK
        tone.set(sweep(c[2], 500.0f, 10000.0f), !snap, frames);                               // TONE
        levelTarget = static_cast<float>(c[3]) / 128.0f;                                      // LVL   80 = unity
        if (snap) {
            feedback = feedbackTarget;
            level = levelTarget;
            tune(tone.goal);
            clock(time.goal);
        }
    }

    void tune(float hz) {
        left.setFilter(hz);
        right.setFilter(hz);
    }
    void clock(float seconds) {
        left.setDelay(seconds);
        right.setDelay(seconds);
    }

    void run(const float* inL, const float* inR, float* outL, float* outR, int n) override {
        const float step = smoothing(0.01f);
        left.align();
        right.align();
        for (int i = 0; i < n; ++i) {
            if (tone.moving() && i % 16 == 0) {
                tune(tone.skip(16));
                clock(time.value());
                left.align();
                right.align();
            }
            if (time.moving()) {
                time.skip(1);
                clock(time.value());
            }
            feedback += step * (feedbackTarget - feedback);
            level += step * (levelTarget - level);
            // As BYOD: the line reads, then takes the input and the echo for the next sample.
            echoL = left.process(inputL);
            echoR = right.process(inputR);
            float l, r;
            copy_finite(&l, &inL[i], 1);
            copy_finite(&r, &inR[i], 1);
            inputL = l + echoL * feedback;
            inputR = r + echoR * feedback;
            outL[i] = echoL * level;
            outR[i] = echoR * level;
        }
    }

    // One pass through the line, and a little more.
    int quietSpan() const override {
        return static_cast<int>(sampleRate * (fmaxf(time.goal, time.value()) * 1.1f + 0.1f));
    }
};
