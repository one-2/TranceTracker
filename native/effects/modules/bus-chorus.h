#pragma once

// CHORUS bus: the KR-106 Juno chorus (../vendor/kr106/), modes I, II and I+II. Only the delayed
// signal comes out: the dry path is the track itself. The two lines take the bus in mono, as the
// chorus does there.

#include "../vendor/kr106/kr106-include.h"
#include "bus-fx.h"

struct BusChorus final : BusFx {
    kr106::Chorus chorus;

private:
    void clear() override {
        // The chorus's noise, clicks and mains hum are off: they would sound in a silent project and
        // keep the bus awake.
        chorus.mAnalogMul = chorus.mMainsMul = chorus.mClockMul = 0.0f;
        chorus.mMode = chorus.mPendingMode = 0;
        chorus.mFade = chorus.mFadeTarget = 0.0f;
        chorus.mDelayDepth = chorus.mTargetDelayDepth = 0.0f;
        chorus.Init(sampleRate);   // empties the lines and filters; the same rate allocates nothing
        chorus.mLine0.mSatDriveSmooth = chorus.mLine0.mSatDrive;
        chorus.mLine1.mSatDriveSmooth = chorus.mLine1.mSatDrive;
    }

    void apply(const songcore::BusFxCells& c) override {
        const int mode = 1 + (c[0] < 0 ? 0 : (c[0] > 2 ? 2 : c[0]));   // 1 I, 2 II, 3 I+II
        if (mode == chorus.mMode) {
            // ⚠️ SetMode back to the sounding mode, during its fade to another, fades out for good.
            chorus.mPendingMode = mode;
            chorus.mFadeTarget  = 1.0f;
            return;
        }
        chorus.SetMode(mode);
        if (snap) {
            chorus.mFade       = 1.0f;
            chorus.mDelayDepth = chorus.mTargetDelayDepth;
        }
    }

    void run(const float* inL, const float* inR, float* outL, float* outR, int n) override {
        for (int i = 0; i < n; ++i) {
            const float in = 0.5f * (inL[i] + inR[i]);
            float l = 0.0f, r = 0.0f;
            chorus.Process(in, l, r);
            // Process mixes its own dry signal in; take it out again.
            const float dry = (1.0f - chorus.mFade * (1.0f - kr106::Chorus::kDryGain)) * in;
            outL[i] = l - dry;
            outR[i] = r - dry;
        }
    }
};
