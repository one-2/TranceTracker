#pragma once

// DESK DRIVE: the input stage of a small analog desk turned up, one DRIVE value, stereo. A port of
// Airwindows Mackity (MIT, ../vendor/airwindows/), which models the input of a Mackie 1202:
// high-pass, low-pass, fifth-order clipper, low-pass, high-pass.
// DRIVE 00 leaves the samples alone. 01..FF is 0 to +40 dB into the stage (Mackity's own top), and the
// output pad follows so that a -12 dBFS sine keeps its level.
// Left out of the original: its dither and denormal noise. Nothing here allocates.
// ⚠️ No oversampling, as in the original: a loud high note aliases (tools/tests/drive_test.cpp).

#include <cmath>

#include "../glide.h"
#include "../primitives/finite.h"

struct DeskDrive {
    static constexpr float LEVEL_REFERENCE = 0.25f;   // the peak of the sine that keeps its level
    static constexpr float INPUT_LIMIT = 1000.0f;     // +60 dBFS: a broken sample does not stay in the filters

    struct Coeffs {
        double hpIn = 0.0, hpOut = 0.0;
        double a[5] = {}, b[5] = {};   // the two low-passes: b0 b1 b2 a1 a2
    };
    struct Channel {
        double hpIn = 0.0, hpOut = 0.0;
        double a[4] = {}, b[4] = {};   // x1 x2 y1 y2

        bool empty() const {
            bool zero = hpIn == 0.0 && hpOut == 0.0;
            for (int i = 0; i < 4; ++i) zero = zero && a[i] == 0.0 && b[i] == 0.0;
            return zero;
        }
    };

    // Gain into the stage for a DRIVE above 00.
    static float inGain(int drive) { return powf(100.0f, static_cast<float>(drive) / 255.0f); }

    static float clip(float x) {
        x = x > 1.0f ? 1.0f : (x < -1.0f ? -1.0f : x);
        const float x2 = x * x;
        return x - 0.1768f * x2 * x2 * x;
    }

    // The pad that gives the reference sine its own RMS back (the filters are flat there).
    static float outPad(int drive) {
        constexpr int POINTS = 64;   // a quarter wave: the clipper is odd
        const float gain = inGain(drive);
        float in = 0.0f, out = 0.0f;
        for (int k = 0; k < POINTS; ++k) {
            const float x = LEVEL_REFERENCE * sinf(1.57079632679f * (static_cast<float>(k) + 0.5f) / POINTS);
            const float y = clip(x * gain);
            in += x * x;
            out += y * y;
        }
        return sqrtf(in / out);
    }

    void reset(float sampleRate) {
        const double scale = static_cast<double>(sampleRate) / 44100.0;
        coeffs.hpIn = 0.001860867 / scale;
        coeffs.hpOut = 0.000287496 / scale;
        // 19.16 kHz; under Nyquist for any rate the filters can take.
        const double f = fmin(19160.0 / static_cast<double>(sampleRate), 0.49);
        lowPass(coeffs.a, f, 0.431684981684982);
        lowPass(coeffs.b, f, 1.1582298);
        left = right = Channel{};
        drive_ = 0;
        gain_ = pad_ = wet_ = Ramp{};
        fresh_ = true;
    }

    // The first value after `reset` lands at once; later ones glide.
    void setDrive(int drive) {
        drive = drive < 0 ? 0 : (drive > 255 ? 255 : drive);
        if (drive == drive_) return;
        const bool sounding = !fresh_;
        if (drive > 0) {
            const bool wasOff = drive_ == 0 && !wet_.moving();
            if (wasOff) left = right = Channel{};
            gain_.set(inGain(drive), sounding && !wasOff);
            pad_.set(outPad(drive), sounding && !wasOff);
        }
        wet_.set(drive > 0 ? 1.0f : 0.0f, sounding);
        drive_ = drive;
    }

    // Above 00, or still gliding off.
    bool active() const { return drive_ != 0 || wet_.moving(); }

    // In place. At DRIVE 00 the buffers are not touched.
    void process(float* l, float* r, int n) {
        fresh_ = false;
        if (drive_ == 0 && !wet_.moving()) return;
        if (atRest() && all_zero(l, n) && all_zero(r, n)) return;   // zeros out, nothing moves
        // The state in locals for the loop: clang otherwise takes 1.5x as long (MEASURED, x86-64).
        Channel chL = left, chR = right;
        for (int i = 0; i < n; ++i) {
            const float gain = gain_.next(), pad = pad_.next(), wet = wet_.next();
            const float outL = stage(chL, l[i], gain) * pad;
            const float outR = stage(chR, r[i], gain) * pad;
            if (wet >= 1.0f) {
                l[i] = outL;
                r[i] = outR;
            } else {   // the glide on or off: between the dry sample and the stage
                float dryL, dryR;
                copy_finite(&dryL, &l[i], 1);
                copy_finite(&dryR, &r[i], 1);
                l[i] = dryL + wet * (outL - dryL);
                r[i] = dryR + wet * (outR - dryR);
            }
        }
        left = chL;
        right = chR;
    }

    Coeffs coeffs;
    Channel left, right;

private:
    // No glide, and the filters are empty: `highPass` and `biquad` flush a dead tail to zero.
    bool atRest() const {
        return !gain_.moving() && !pad_.moving() && !wet_.moving() && left.empty() && right.empty();
    }

    static void lowPass(double* c, double frequency, double q) {
        const double k = tan(3.14159265358979323846 * frequency);
        const double norm = 1.0 / (1.0 + k / q + k * k);
        c[0] = k * k * norm;
        c[1] = 2.0 * c[0];
        c[2] = c[0];
        c[3] = 2.0 * (k * k - 1.0) * norm;
        c[4] = (1.0 - k / q + k * k) * norm;
    }

    // Direct form I. A dead tail is set to zero, so that it never reaches the slow denormal numbers.
    static double biquad(const double* c, double* s, double x) {
        double y = c[0] * x + c[1] * s[0] + c[2] * s[1] - c[3] * s[2] - c[4] * s[3];
        if (fabs(y) < 1e-30) y = 0.0;
        s[1] = s[0];
        s[0] = x;
        s[3] = s[2];
        s[2] = y;
        return y;
    }

    static double highPass(double& low, double amount, double x) {
        low = low * (1.0 - amount) + x * amount;
        if (fabs(low) < 1e-30) low = 0.0;
        return x - low;
    }

    float stage(Channel& ch, float in, float gain) {
        float safe;
        copy_finite(&safe, &in, 1);
        safe = safe > INPUT_LIMIT ? INPUT_LIMIT : (safe < -INPUT_LIMIT ? -INPUT_LIMIT : safe);
        double x = highPass(ch.hpIn, coeffs.hpIn, safe) * gain;
        x = biquad(coeffs.a, ch.a, x);
        x = x > 1.0 ? 1.0 : (x < -1.0 ? -1.0 : x);
        const double x2 = x * x;
        x -= 0.1768 * x2 * x2 * x;
        x = biquad(coeffs.b, ch.b, x);
        return static_cast<float>(highPass(ch.hpOut, coeffs.hpOut, x));
    }

    int  drive_ = 0;
    Ramp gain_, pad_, wet_;
    bool fresh_ = true;
};
