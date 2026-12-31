// POLY: a Roland Juno-106 voice. Ported from Ultramaster KR-106 (GPL-3.0),
// https://github.com/kayrockscreenprinting/ultramaster_kr106 at bc15caee5843ab238a25d0969e68d57db2b1615f.
// kr106/ holds upstream headers without changes. This file holds the parts taken from KR106Voice.h
// (the J106 signal path) and KR106_DSP.h (HPF switch, LFO clock, mix filters, decimator).
// README.md lists what is not ported.
#include "../va-voice.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>

// Upstream headers, unchanged: their warnings are off here.
#if defined(_MSC_VER)
#pragma warning(push, 0)
#else
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wshadow"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wunused-variable"
#endif
#include "kr106/KR106ADSR.h"
#include "kr106/KR106LFO.h"
#include "kr106/KR106Noise.h"
#include "kr106/KR106Oscillators.h"
#include "kr106/KR106Resampler.h"
#include "kr106/KR106VCA.h"
#include "kr106/KR106VCF_OPTIMIZED.h"
#include "kr106/KR106VcfFreqJ106.h"
#include "kr106/KR106_HPF.h"
#if defined(_MSC_VER)
#pragma warning(pop)
#else
#pragma GCC diagnostic pop
#endif

namespace synth::va {
namespace {

// ⚠️ Append only: a project file stores the numbers.
enum ParamId {
    P_SWITCH, P_PWM, P_SUB, P_NOISE, P_CUTOFF, P_RES, P_ENV, P_LFOVCF,
    P_KYBD, P_ATK, P_DEC, P_SUS, P_REL, P_RATE, P_DELAY, P_LFODCO,
    P_COUNT
};
static_assert(P_COUNT <= PARAMS, "too many parameters");

// SWITCH holds the panel switches. High digit: HPF position 0..3 (bass boost, flat, 236 Hz, 754 Hz).
// Low digit: waveform 0..7, plus 8 for the VCA in gate mode. Waveforms: saw; pulse; saw+pulse;
// pulse with LFO PWM; saw+pulse with LFO PWM; pulse with ENV PWM; saw+pulse with ENV PWM; neither.
constexpr Param kParams[P_COUNT] = {
    {"SWITCH", 0x12, 0x3F}, {"PWM", 0x00},    {"SUB", 0x00},   {"NOISE", 0x00},
    {"CUTOFF", 0xA0}, {"RESO", 0x20},    {"ENV", 0x80},   {"LFOVCF", 0x00},
    {"KYBD", 0x80},   {"ATK", 0x00},    {"DEC", 0x30, 0x7F}, {"SUS", 0xC0},
    {"REL", 0x20, 0x7F}, {"RATE", 0x30, 0x7F}, {"DELAY", 0x00}, {"LFODCO", 0x00},
};

// ENV is bipolar: 80 is no modulation, above it opens the filter, below it closes the filter.
constexpr Preset kPresets[] = {
    //             SWITCH PWM   SUB   NOISE CUT   RES   ENV   LFOF  KYBD  ATK   DEC   SUS   REL   RATE  DELAY LFOD
    {"PAD",       {0x14, 0xA0, 0x40, 0x00, 0x88, 0x28, 0x98, 0x00, 0x80, 0x70, 0x40, 0xD0, 0x38, 0x24, 0x00, 0x00}},
    {"STRINGS",   {0x24, 0x90, 0x00, 0x00, 0xB0, 0x10, 0x80, 0x00, 0xC0, 0x58, 0x40, 0xFF, 0x30, 0x34, 0x60, 0x30}},
    {"BASS",      {0x00, 0x00, 0x90, 0x00, 0x58, 0x30, 0xB0, 0x00, 0x40, 0x00, 0x2C, 0x40, 0x14, 0x30, 0x00, 0x00}},
    {"BRASS",     {0x10, 0x00, 0x00, 0x00, 0x60, 0x18, 0xB0, 0x00, 0x80, 0x38, 0x34, 0x90, 0x1C, 0x30, 0x00, 0x00}},
    {"SUCKERISH", {0x14, 0xFF, 0xC0, 0x00, 0xD0, 0x18, 0x80, 0x00, 0x80, 0x28, 0x30, 0xFF, 0x24, 0x50, 0x00, 0x60}},
    {"PLUCK",     {0x12, 0x40, 0x30, 0x00, 0x50, 0x58, 0xB8, 0x00, 0xA0, 0x00, 0x24, 0x00, 0x24, 0x30, 0x00, 0x00}},
    {"ROLL BASS", {0x10, 0x00, 0x80, 0x00, 0x40, 0x38, 0xA8, 0x00, 0x60, 0x00, 0x20, 0x00, 0x10, 0x30, 0x00, 0x00}},
    {"STAB",      {0x12, 0x00, 0x40, 0x00, 0x60, 0x40, 0xA8, 0x00, 0x90, 0x00, 0x28, 0x00, 0x28, 0x30, 0x00, 0x00}},
    {"SWEEP PAD", {0x14, 0xB0, 0x20, 0x00, 0x50, 0x60, 0x90, 0x58, 0x80, 0x60, 0x50, 0xC0, 0x50, 0x10, 0x00, 0x00}},
    {"DEEP PLUCK",{0x11, 0x00, 0x60, 0x00, 0x38, 0x68, 0xA0, 0x00, 0x80, 0x00, 0x30, 0x00, 0x30, 0x30, 0x00, 0x00}},
};

constexpr int   kOversample = 2;     // KR-106's default "VCF Oversample" setting
constexpr float kOutputGain = 0.5f;  // headroom for the tracker's ±1; not part of KR-106

// Component tolerances of one unit: the values of KR106Voice::InitVariance(0).
struct Variance {
    float frqTrim, widthTrim, gain, pwMin, pwMax;

    Variance() {
        uint32_t seed = 0x46756E6Bu;
        auto rng = [&seed]() -> float {
            seed = seed * 196314165u + 907633515u;
            return static_cast<float>(seed) / static_cast<float>(0xFFFFFFFF) * 2.f - 1.f;
        };
        (void)rng();  // the J6 cutoff offset: drawn upstream, so drawn here
        frqTrim   = rng() * 10.f;
        widthTrim = 1.f + rng() * (10.f / 1200.f);
        gain      = 1.f + rng() * 0.024f;
        pwMin     = 0.5f + rng() * 0.02f;
        pwMax     = 0.95f + rng() * 0.02f;
    }
};

// ── From KR106Voice.h ─────────────────────────────────────────────────────────────────────────

// DCO LFO depth: slider 0..1 to peak semitones.
float dcoLfoDepth106(float t) {
    t = t / (1.f + 5.f * t - 5.f * t * t);
    const float i = t * 127.f;
    if (i < 3.f) return 0.f;
    float coeff;
    if (i < 64.f)
        coeff = i - 2.f;
    else if (i < 96.f)
        coeff = 62.f + 2.f * (i - 64.f);
    else
        coeff = std::min(255.f, 128.f + 4.f * (i - 96.f));
    return (coeff / 255.f) * 4.f;
}

float tableAt(const float (&table)[11], float t) {
    const float idx = t * 10.f;
    const int i0 = std::min(static_cast<int>(idx), 9);
    const float frac = idx - static_cast<float>(i0);
    return table[i0] + frac * (table[i0 + 1] - table[i0]);
}

float dcoSubLevel106(float t) {
    static constexpr float kTable[11] = {
        0.00154f, 0.01251f, 0.10875f, 0.22125f, 0.33576f, 0.45206f,
        0.55750f, 0.67178f, 0.78447f, 0.91132f, 1.00000f};
    return tableAt(kTable, t);
}

float dcoNoiseLevel106(float t) {
    if (t <= 0.f) return 0.f;
    constexpr float kA = 1.0632f;
    constexpr float kB = 0.0146f;
    constexpr float kC = 0.0594f;
    const float d = t - kC;
    return kA * (std::sqrt(d * d + kB * kB) + d) * 0.5f;
}

// ── From KR106_DSP.h: the HPF switch, Juno-106 positions only ─────────────────────────────────

struct Hpf {
    static constexpr float kDCBlockHz = 0.35f;
    static constexpr int   kXfadeSamples = 64;

    float mFreqHz = 0.f;  // 0 = flat, -1 = bass boost
    float mSampleRate = 44100.f;
    float mG = 0.f, mHpS = 0.f, mDcG = 0.f, mDcS = 0.f;
    float mPrevFreqHz = 0.f, mPrevG = 0.f, mPrevHpS = 0.f, mPrevDcS = 0.f;
    int   mXfadeCount = 0;
    BassBoostFilter mBassBoost, mPrevBassBoost;

    void SetSampleRate(float sr) {
        mSampleRate = sr;
        mBassBoost.Init(sr);
        mPrevBassBoost.Init(sr);
        Recalc();
    }

    void SetMode(int mode) {
        const float newFreqHz = getJuno106HPFFreq(mode);
        if (newFreqHz != mFreqHz) {
            mPrevFreqHz = mFreqHz;
            mPrevG = mG;
            mPrevHpS = mHpS;
            mPrevDcS = mDcS;
            mPrevBassBoost = mBassBoost;
            mXfadeCount = kXfadeSamples;
        }
        mFreqHz = newFreqHz;
        Recalc();
    }

    void Recalc() {
        constexpr float kPi = 3.14159265358979323846f;
        const float dcFrq = std::clamp(kDCBlockHz / (mSampleRate * 0.5f), 0.f, 0.9f);
        mDcG = std::tan(dcFrq * kPi * 0.5f);
        if (mFreqHz <= 0.f) {
            mG = 0.f;
            return;
        }
        const float frq = std::clamp(mFreqHz / (mSampleRate * 0.5f), 0.001f, 0.9f);
        mG = std::tan(frq * kPi * 0.5f);
    }

    float DCBlock(float input, float& dcState) const {
        const float v = (input - dcState) * mDcG / (1.f + mDcG);
        const float lp = dcState + v;
        dcState = lp + v;
        return input - lp;
    }

    float ProcessWith(float input, float freqHz, float g, float& hpState, float& dcState,
                      BassBoostFilter& boost) const {
        const float dcBlocked = DCBlock(freqHz < 0.f ? boost.Process(input) : input, dcState);
        if (freqHz <= 0.f) return dcBlocked;
        const float v = (dcBlocked - hpState) * g / (1.f + g);
        const float lp = hpState + v;
        hpState = lp + v;
        return dcBlocked - lp;
    }

    float Process(float input) {
        float out = ProcessWith(input, mFreqHz, mG, mHpS, mDcS, mBassBoost);
        if (mXfadeCount > 0) {
            const float prev = ProcessWith(input, mPrevFreqHz, mPrevG, mPrevHpS, mPrevDcS, mPrevBassBoost);
            const float t = static_cast<float>(mXfadeCount) / static_cast<float>(kXfadeSamples);
            out = out * (1.f - t) + prev * t;
            mXfadeCount--;
        }
        return out;
    }
};

// One-pole TPT high-pass, as KR106Voice::DcBlockPostOsc and DcBlockPostVcf.
inline float dcBlock(float in, float g, float& state) {
    const float v = (in - state) * g / (1.f + g);
    const float lp = state + v;
    state = lp + v;
    return in - lp;
}

// Everything that reset() clears, apart from the VCF (it has its own Reset).
struct State {
    kr106::ADSR adsr;
    kr106::LFO lfo;
    kr106::Oscillators osc;
    kr106::Noise noise;
    kr106::Downsampler2x down;
    Hpf hpf;

    float lfoTickAccum = 0.f;
    float fwTickAccum = 0.f;
    float envPending = 0.f, envNext = 0.f;
    uint16_t dacPending = 0, dacNext = 0;
    bool dacWritten = false, envWritten = false;

    float vcaSlew = 0.f, vcfSlew = 0.f;
    float postOscDc = 0.f, postVcfDc = 0.f;
    float busLp = 0.f, postVcaLp = 0.f;
    float lastOscPeak = 0.f;
    float velocity = 0.f;

    bool gate = false;
    bool silent = true;
    bool fresh = true;  // nothing rendered since reset: the switches have no old position to fade from
    int quietSamples = 0, closedSamples = 0;
};

class Poly final : public Voice {
public:
    Poly() {
        for (int i = 0; i < P_COUNT; ++i) value_[i] = kParams[i].def;
    }

    void prepare(float sampleRate) override {
        constexpr float kPi = 3.14159265358979323846f;
        sr_ = sampleRate;
        const float srOs = sr_ * static_cast<float>(kOversample);
        invNyq_ = 1.f / (sr_ * 0.5f);
        fwTickStep_ = kr106::ADSR::kTickRate / sr_;
        vcaSlewCoeff_ = 1.f - std::exp(-1.f / (0.000687f * sr_));
        vcfSlewCoeff_ = 1.f - std::exp(-1.f / (0.000522f * sr_));
        dcG_ = std::tan(1.59f / (srOs * 0.5f) * kPi * 0.5f);
        busLpCoeff_ = 1.f - std::exp(-2.f * kPi * 30000.f / srOs);
        postVcaLpCoeff_ = 1.f - std::exp(-2.f * kPi * 100000.f / sr_);
        quietLimit_ = static_cast<int>(0.01f * sr_);
        closedLimit_ = static_cast<int>(2.f * sr_);

        vcf_.mJ106Res = true;
        vcf_.SetOversample(kOversample);
        vcf_.SetSampleRate(sr_);
        reset();
    }

    void reset() override {
        s_ = State{};
        vcf_.Reset();
        vcf_.mNoiseSeed = 123456789u;

        s_.osc.Init(sr_ * static_cast<float>(kOversample));
        s_.osc.mPulseInvert = true;
        s_.osc.mSawAmp = kr106::kSawAmpJ106;
        s_.osc.mPulseAmp = kr106::kPulseAmpJ106;
        s_.osc.mSubAmp = kr106::kSubAmpJ106;
        s_.osc.mNoiseAmp = kr106::kNoiseAmpJ106;
        s_.noise.SetSampleRate(sr_);
        s_.down.set_coefs(kr106::kResamplerCoefs2x);
        s_.hpf.SetSampleRate(sr_);
        for (int i = 0; i < P_COUNT; ++i) apply(i);
    }

    void set(int param, uint8_t value) override {
        if (param < 0 || param >= P_COUNT || value_[param] == value) return;
        value_[param] = value;
        apply(param);
    }

    void noteOn(float midiNote, int velocity, bool legato) override {
        if (legato && s_.gate) return;  // the pitch arrives with render()

        s_.velocity = std::sqrt(static_cast<float>(std::clamp(velocity, 1, 127)) / 127.f);
        s_.gate = true;
        s_.lfo.SetDelay(norm(P_DELAY));  // restarts the LFO's delay
        if (s_.silent) s_.vcaSlew = 0.f;

        s_.adsr.NoteOn();
        s_.envPending = s_.envNext = s_.adsr.mEnvNext;
        s_.dacPending = s_.dacNext = vcfDac(midiNote, 0.f);

        s_.silent = false;
        s_.quietSamples = s_.closedSamples = 0;
    }

    void noteOff() override {
        if (!s_.gate) return;
        s_.gate = false;
        s_.adsr.NoteOff();
    }

    void render(float* out, int frames, float midiNote) override {
        if (s_.fresh) {
            s_.osc.mSawGain = sawOn_ ? 1.f : 0.f;
            s_.osc.mPulseGain = pulseOn_ ? 1.f : 0.f;
            s_.osc.mSubGain = subOn_ ? 1.f : 0.f;
            s_.hpf.mXfadeCount = 0;
            s_.fresh = false;
        }
        const float baseFreq = 440.f * std::pow(2.f, (midiNote - 69.f) / 12.f);

        for (int i = 0; i < frames; ++i) {
            // The LFO and the noise source run all the time, as in the instrument.
            s_.lfoTickAccum += fwTickStep_;
            if (s_.lfoTickAccum >= 1.f) {
                s_.lfoTickAccum -= 1.f;
                s_.lfo.Tick106();
            }
            const float noise = s_.noise.Process();
            if (s_.silent) {
                out[i] = 0.f;
                continue;
            }
            out[i] = sample(midiNote, baseFreq, noise);
        }
    }

    bool finished() const override { return s_.silent; }

private:
    float norm(int param) const { return static_cast<float>(value_[param]) / 255.f; }

    void apply(int param) {
        const float t = norm(param);
        const int step = std::min<int>(value_[param], 127);  // DEC, REL, RATE: the instrument's own 7 bits
        switch (param) {
            case P_SWITCH: {
                const int low = value_[param] & 15;
                const int wave = low & 7;
                gateVca_ = (low & 8) != 0;
                sawOn_ = wave == 0 || wave == 2 || wave == 4 || wave == 6;
                pulseOn_ = wave >= 1 && wave <= 6;
                pwmSource_ = (wave == 3 || wave == 4) ? -1 : (wave == 5 || wave == 6) ? 1 : 0;
                s_.hpf.SetMode(std::min(value_[param] >> 4, 3));
                break;
            }
            case P_PWM:    pwm_ = t; break;
            case P_SUB:
                subOn_ = value_[param] > 0;
                subLevel_ = dcoSubLevel106(t);
                break;
            case P_NOISE:  noiseLevel_ = dcoNoiseLevel106(t); break;
            case P_CUTOFF: cutoff_ = static_cast<uint16_t>(t * 0x3F80); break;
            case P_RES:    res_ = t; break;
            case P_ENV: {
                const int amount = static_cast<int>(value_[param]) - 128;
                const float depth = std::min(static_cast<float>(std::abs(amount)) / 127.f, 1.f);
                envMod_ = static_cast<uint8_t>(depth * 254.f);
                envPositive_ = amount >= 0;
                break;
            }
            case P_LFOVCF: lfoVcf_ = static_cast<uint8_t>(t * 254.f); break;
            case P_KYBD:   keyTrack_ = static_cast<uint8_t>(t * 254.f); break;
            case P_ATK:    s_.adsr.Set106Attack(t); break;
            case P_DEC:    s_.adsr.Set106Decay(step); break;
            case P_SUS:    s_.adsr.SetSustain(std::max(t, 0.001f)); break;
            case P_REL:    s_.adsr.Set106Release(step); break;
            case P_RATE:   s_.lfo.SetRate(static_cast<float>(step) / 127.f, sr_); break;
            case P_DELAY:  s_.lfo.SetDelay(t); break;
            case P_LFODCO: lfoDco_ = dcoLfoDepth106(t); break;
            default: break;
        }
    }

    // The firmware's cutoff sum, from the envelope, the LFO (before polarity) and the key.
    uint16_t vcfDac(float midiNote, float lfoRaw) const {
        const uint16_t lfoValue = static_cast<uint16_t>(std::fabs(lfoRaw) * 0x1FFF);
        const uint8_t onset = static_cast<uint8_t>(s_.lfo.mAmpInt * 255.f);
        const uint16_t lfoSignal = kr106::calc_vcf_lfo_signal(lfoVcf_, onset, lfoValue);
        const uint16_t pitch88 = static_cast<uint16_t>(
            std::clamp(static_cast<int>(midiNote * 256.f), 0, 127 << 8));
        return kr106::calc_vcf_freq(cutoff_, lfoSignal, 0, envMod_, keyTrack_,
                                    lfoRaw < 0.f, false, envPositive_, s_.adsr.mEnvInt, pitch88);
    }

    float sample(float midiNote, float baseFreq, float noise) {
        const float lfoRaw = s_.lfo.mIntTri;

        // One pass of the voice CPU's main loop (~236 Hz). The VCF and VCA DAC channels are written
        // at different times in the pass: these are slot 0's times.
        s_.fwTickAccum += fwTickStep_;
        if (s_.fwTickAccum >= 1.f) {
            s_.fwTickAccum -= 1.f;
            s_.adsr.Tick106();
            s_.envPending = static_cast<float>(s_.adsr.mEnvInt) / static_cast<float>(kr106::ADSR::kEnvMax);
            s_.dacPending = vcfDac(midiNote, lfoRaw);
            s_.dacWritten = false;
            s_.envWritten = false;
        }
        if (!s_.dacWritten) {
            s_.dacNext = s_.dacPending;
            s_.dacWritten = true;
        }
        constexpr float kVcaPhase = (2.3308f - 2.2055f) / kr106::ADSR::kLoopPeriodMs;
        if (!s_.envWritten && s_.fwTickAccum >= kVcaPhase) {
            s_.envNext = s_.envPending;
            s_.envWritten = true;
        }
        const float env = s_.envNext;

        float pw = pwm_;
        if (pwmSource_ < 0) pw = pwm_ * (1.f + lfoRaw) * 0.5f;
        else if (pwmSource_ > 0) pw = pwm_ * env;
        pw = variance_.pwMin + pw * (variance_.pwMax - variance_.pwMin);

        const float semitones = lfoRaw * s_.lfo.mAmpInt * lfoDco_;
        const float cps = baseFreq * std::pow(2.f, semitones / 12.f) / sr_;

        const bool open = s_.adsr.mState != kr106::ADSR::kRelease && s_.adsr.mState != kr106::ADSR::kFinished;
        const float vcaTarget = gateVca_ ? (open ? 1.f : 0.f) : env;
        s_.vcaSlew += vcaSlewCoeff_ * (vcaTarget - s_.vcaSlew);

        float mix[kOversample] = {0.f, 0.f};
        if (cps > 0.f && cps < 0.5f) {
            const float hz = kr106::dacToHz(s_.dacNext, variance_.frqTrim, variance_.widthTrim);
            s_.vcfSlew += vcfSlewCoeff_ * (hz * invNyq_ - s_.vcfSlew);
            vcf_.TrackInputEnv(s_.lastOscPeak);
            vcf_.UpdateCoeffs(s_.vcfSlew, res_);

            const float gain = kr106::VCAGainJ106(s_.vcaSlew) * s_.velocity * variance_.gain;
            const float cpsOs = cps / static_cast<float>(kOversample);
            const float noiseIn = noiseLevel_ > 0.f ? noise * s_.osc.mNoiseAmp * noiseLevel_ : 0.f;
            float peak = 0.f;
            for (int k = 0; k < kOversample; ++k) {
                bool sync = false;
                float x = s_.osc.Process(cpsOs, pw, sawOn_, pulseOn_, subOn_, subLevel_, 0.f, sync);
                x += noiseIn;
                x = dcBlock(x, dcG_, s_.postOscDc);
                mix[k] = dcBlock(vcf_.ProcessSample(x), dcG_, s_.postVcfDc) * gain;
                peak = std::max(peak, std::fabs(x));
            }
            s_.lastOscPeak = peak;
        }

        for (float& x : mix) {
            s_.busLp += busLpCoeff_ * (x - s_.busLp);
            x = s_.busLp;
        }
        float y = s_.hpf.Process(s_.down.process_sample(mix));
        s_.postVcaLp += postVcaLpCoeff_ * (y - s_.postVcaLp);
        y = s_.postVcaLp * kOutputGain;

        // Finished: the VCA is closed and the filters' tail is below -80 dB (or 2 s have gone).
        if (vcaTarget == 0.f && s_.vcaSlew < 1e-6f) {
            s_.quietSamples = std::fabs(y) < 1e-4f ? s_.quietSamples + 1 : 0;
            if (++s_.closedSamples >= closedLimit_ || s_.quietSamples >= quietLimit_) {
                s_.silent = true;
                s_.gate = false;
                s_.adsr.mState = kr106::ADSR::kFinished;
                s_.adsr.mEnvInt = 0;
                s_.envPending = s_.envNext = 0.f;
                s_.vcaSlew = 0.f;
            }
        } else {
            s_.quietSamples = s_.closedSamples = 0;
        }
        return y;
    }

    const Variance variance_;
    State s_;
    kr106::VCF vcf_;

    float sr_ = 44100.f;
    float invNyq_ = 0.f, fwTickStep_ = 0.f;
    float vcaSlewCoeff_ = 0.f, vcfSlewCoeff_ = 0.f;
    float dcG_ = 0.f, busLpCoeff_ = 0.f, postVcaLpCoeff_ = 0.f;
    int quietLimit_ = 0, closedLimit_ = 0;

    // The parameters, as set and as the DSP reads them.
    uint8_t value_[P_COUNT] = {};
    bool sawOn_ = true, pulseOn_ = true, subOn_ = false, gateVca_ = false, envPositive_ = true;
    int pwmSource_ = 0;
    float pwm_ = 0.f, subLevel_ = 0.f, noiseLevel_ = 0.f, res_ = 0.f, lfoDco_ = 0.f;
    uint16_t cutoff_ = 0;
    uint8_t envMod_ = 0, keyTrack_ = 0, lfoVcf_ = 0;
};

}  // namespace

const Engine& poly_engine() {
    static const Engine e{"POLY", kParams, P_COUNT, kPresets,
                          static_cast<int>(sizeof(kPresets) / sizeof(kPresets[0])),
                          []() -> std::unique_ptr<Voice> { return std::make_unique<Poly>(); },
                          true};
    return e;
}

}  // namespace synth::va
