// SPDX-License-Identifier: GPL-3.0-only
// SUCKER, saved as HOOVER: a Roland Alpha Juno voice. The sound engine is DCO-2's (dco2/, README.md): the OS tick makes every control
// value, the DCO, VCF, VCA and HPF models make the sound. This file runs one voice of it, without the chorus (the
// tracker has a bus chorus), at twice the output rate with DCO-2's half-band decimator.
// The voice's control and render loop is DCO-2's aj_voice.c, cut to one voice (Copyright (c) 2026 Conte Audio Lab).
#include "../va-voice.h"

#include "dco2/aj_engine.h"
#include "dco2/aj_math.h"
#include "dco2/aj_params.h"

#include <algorithm>
#include <cstdint>
#include <cstring>

namespace synth::va {
namespace {

using namespace dco2;

enum { WAVE, SUB, HPF_NOISE, PW, PWM, CUTOFF, RESO, DEPTH, LFO, T1, L1, T2, L2, T3, L3, T4, COUNT };
static_assert(COUNT == PARAMS, "SUCKER uses every parameter");

// ⚠️ Append only: a project file stores the number. The nibbles of WAVE, SUB, HPF.NS, DEPTH and LFO: README.md.
const Param HOOVER_PARAMS[COUNT] = {
    {"WAVE", 0x43, 0x75}, {"SUB", 0x63, 0xB3}, {"HPF.NS", 0x00, 0x33}, {"PW", 0x60, 0x7F}, {"PWM", 0x50, 0x7F}, {"CUTOFF", 0x7F, 0x7F},
    {"RESO", 0x00, 0x7F}, {"DEPTH", 0x06},       {"LFO", 0x00},        {"T1", 0x00, 0x7F},
    {"L1", 0x7F, 0x7F},   {"T2", 0x2C, 0x7F},   {"L2", 0x00, 0x7F},   {"T3", 0x00, 0x7F},
    {"L3", 0x00, 0x7F},   {"T4", 0x18, 0x7F},
};

const Preset HOOVER_PRESETS[] = {
    //               WAVE  SUB   HPF.N PW    PWM   CUT   RESO  DEPTH LFO   T1    L1    T2    L2    T3    L3    T4
    {"SUCKER",      {0x43, 0x63, 0x00, 0x60, 0x50, 0x7F, 0x00, 0x06, 0x00, 0x00, 0x7F, 0x2C, 0x00, 0x00, 0x00, 0x18}},
    {"SUCKER BEND", {0x43, 0x63, 0x00, 0x68, 0x58, 0x74, 0x10, 0x09, 0xA3, 0x00, 0x7F, 0x3A, 0x00, 0x00, 0x00, 0x20}},
    {"PWM STRINGS", {0x03, 0x02, 0x02, 0x58, 0x38, 0x5C, 0x00, 0x00, 0x93, 0x30, 0x7F, 0x00, 0x7F, 0x00, 0x7F, 0x38}},
    {"RAVE STAB",   {0x33, 0x02, 0x01, 0x48, 0x48, 0x30, 0x28, 0xA0, 0x00, 0x00, 0x7F, 0x30, 0x00, 0x00, 0x00, 0x28}},
    {"SAW BASS",    {0x01, 0x03, 0x01, 0x00, 0x00, 0x2C, 0x20, 0x70, 0x00, 0x00, 0x7F, 0x2C, 0x40, 0x30, 0x40, 0x18}},
    {"SQUELCH",     {0x05, 0x00, 0x01, 0x00, 0x00, 0x24, 0x68, 0xB0, 0x00, 0x00, 0x7F, 0x30, 0x10, 0x00, 0x10, 0x20}},
};
constexpr int HOOVER_PRESET_COUNT = static_cast<int>(sizeof HOOVER_PRESETS / sizeof HOOVER_PRESETS[0]);

constexpr int   HB_TAPS = 31;            // the half-band decimator
constexpr int   CTL = 8;                 // engine samples between the filters' coefficient updates
constexpr int   US = 1000000;            // untilTick_'s units an engine sample: us x the engine's rate
constexpr unsigned NOISE_HZ = 46875u;    // DCO-2's MODEL: the noise bit's rate, 12 MHz / 256
constexpr float VCA_FULL = 4095.0f;
constexpr float VOLUME_FULL = 3048.0f;   // DAC 14 at full volume without aftertouch
constexpr float OUT_GAIN = 0.35f;        // one voice; DCO-2 scales a six-voice mix with 0.06

float onePole(float ms, float rate) { return 1.0f - aj_exp2f(-1.44269504f * 1000.0f / (ms * rate)); }

class Hoover final : public Voice {
public:
    Hoover() {
        for (int i = 0; i < COUNT; ++i) value_[i] = HOOVER_PARAMS[i].def;
    }

    void prepare(float sampleRate) override {
        rate_ = sampleRate;
        engineRate_ = static_cast<int>(sampleRate * 2.0f + 0.5f);
        const float fs = static_cast<float>(engineRate_);
        cvCoef_ = onePole(1.0f, fs / static_cast<float>(CTL));   // DCO-2's MODEL: 1 ms sample-and-holds
        gainCoef_ = onePole(1.0f, fs);
        couplingCoef_ = 1.0f / (1.0f + 6.28318531f * 5.98f / fs);
        quietLength_ = static_cast<int>(sampleRate * 0.05f);
        const int m = HB_TAPS / 2;
        for (int i = 0; i < HB_TAPS; ++i) {
            const int n = i - m;
            const float x = static_cast<float>(i) / static_cast<float>(HB_TAPS - 1);
            const float w = 0.42f - 0.5f * aj_cosf(6.28318531f * x) + 0.08f * aj_cosf(12.5663706f * x);   // Blackman
            if (n == 0) hbCoef_[i] = 0.5f;
            else if (n % 2 == 0) hbCoef_[i] = 0.0f;
            else hbCoef_[i] = aj_sinf(1.57079633f * static_cast<float>(n)) / (3.14159265f * static_cast<float>(n)) * w;
        }
        reset();
    }

    void reset() override {
        aj_os_init(&os_, &AJ_OWN_ROM);
        os_.ram[AJ_RAM_MASTER_TUNE] = 0x6C;   // A4 = 440 Hz
        applyTone();
        writes_ = aj_writes_t{};
        wave_ = aj_wave_t{};
        aj_wave_set(&wave_, 0, 0x10, 0);
        dco_ = aj_dco_t{};
        clearSignal();
        noise_ = 0x1FFFFu;
        noiseAcc_ = 0;
        noiseBit_ = 0.0f;
        untilTick_ = untilPw_ = 0;
        pwPending_ = false;
        half_ = 0;
        hpfSetting_ = -1;
        ctlLeft_ = 0;
        vcfCv_ = resCv_ = level_ = 0.0f;
        g_ = 0.1f;
        k_ = aj_feedback(0.0f);
        baseHz_ = 0.0f;
        ratio_ = 1.0f;
        note_ = 60;
        held_ = false;
        done_ = true;
        offTicks_ = 0;
        quiet_ = 0;
    }

    void set(int param, uint8_t value) override {
        if (param < 0 || param >= COUNT || value_[param] == value) return;
        value_[param] = value;
        applyTone();   // the next tick reads it
    }

    void noteOn(float midiNote, int velocity, bool legato) override {
        if (legato && held_) return;   // the envelopes go on; render() brings the pitch
        // The OS takes whole notes; render() scales the DCO by what is left.
        note_ = std::clamp(aj_roundi(midiNote), 24, 96);
        aj_os_note_on(&os_, note_ + 4, std::clamp(velocity, 1, 127));   // the OS counts keys from MIDI + 4
        held_ = true;
        done_ = false;
        quiet_ = 0;
        untilTick_ = 0;   // tick at once, not up to 4 ms later
        ctlLeft_ = 0;
    }

    void noteOff() override {
        if (!held_) return;
        aj_os_note_off(&os_);
        held_ = false;
        offTicks_ = 0;
    }

    void render(float* out, int frames, float midiNote) override {
        if (done_) {
            std::fill(out, out + frames, 0.0f);
            return;
        }
        ratio_ = aj_exp2f((midiNote - static_cast<float>(note_)) / 12.0f);
        setIncrement();
        for (int i = 0; i < frames; ++i) {
            for (int j = 0; j < 2; ++j) {
                hbPos_ = (hbPos_ + 1) % HB_TAPS;
                hb_[hbPos_] = hb_[hbPos_ + HB_TAPS] = engineSample();
            }
            float acc = 0.0f;
            for (int j = 0; j < HB_TAPS; ++j) acc += hbCoef_[j] * hb_[hbPos_ + 1 + j];   // oldest first
            out[i] = aj_hpf_step(&hpf_, acc) * OUT_GAIN;

            // Two ticks after the key, the gate is down in the OS. Then 50 ms with the VCA shut ends the voice.
            const bool shut = !held_ && offTicks_ >= 2 && gainTarget_ == 0.0f && gain_ < 1e-5f;
            quiet_ = shut ? quiet_ + 1 : 0;
            if (quiet_ > quietLength_) {
                done_ = true;
                clearSignal();
                std::fill(out + i + 1, out + frames, 0.0f);
                return;
            }
        }
    }

    bool finished() const override { return done_; }

private:
    void clearSignal() {
        vcf_ = aj_vcf_t{};
        hpf_.x1 = hpf_.x2 = hpf_.y1 = hpf_.y2 = 0.0f;
        std::memset(hb_, 0, sizeof hb_);
        hbPos_ = 0;
        dco_.prev = 0.0f;
        gain_ = gainTarget_ = 0.0f;
    }

    // The 16 bytes as the Alpha Juno's 36 parameters, packed as its tone record. What is left out stays 0: DCO and
    // VCF aftertouch and key follow, VCF LFO depth, LFO delay, envelope key follow, bender range, chorus.
    void applyTone() {
        const auto seven = [this](int i) { return static_cast<uint8_t>(std::min<int>(value_[i], 127)); };
        const auto wide = [](int nibble) { return static_cast<uint8_t>((nibble * 127 + 7) / 15); };
        const auto upTo = [](int v, int max) { return static_cast<uint8_t>(std::min(v, max)); };
        aj_program_t p{};
        std::memcpy(p.name, "HOOVER    ", AJ_NAME_LEN + 1);
        p.p[P_DCO_RANGE] = 1;   // 8'
        p.p[P_PULSE] = static_cast<uint8_t>(value_[WAVE] >> 4 & 3);
        p.p[P_DCO_ENV_MODE] = static_cast<uint8_t>(value_[WAVE] >> 6 & 1);   // 1: ENV INV
        p.p[P_SAW] = upTo(value_[WAVE] & 15, 5);
        const int sub = std::min(value_[SUB] >> 4, 11);   // six waves, then the six again with the VCA on the gate
        p.p[P_VCA_ENV_MODE] = static_cast<uint8_t>(2 + sub / 6);   // GATE DYN : ENV DYN, velocity sets the level
        p.p[P_SUB] = static_cast<uint8_t>(sub % 6);
        p.p[P_SUB_LEVEL] = upTo(value_[SUB] & 15, 3);
        p.p[P_NOISE] = upTo(value_[HPF_NOISE] >> 4, 3);
        p.p[P_HPF] = upTo(value_[HPF_NOISE] & 15, 3);
        p.p[P_PW_DEPTH] = seven(PW);
        p.p[P_PWM_RATE] = seven(PWM);
        p.p[P_CUTOFF] = seven(CUTOFF);
        p.p[P_RESO] = seven(RESO);
        p.p[P_VCF_ENV] = wide(value_[DEPTH] >> 4);
        p.p[P_DCO_ENV] = wide(value_[DEPTH] & 15);
        p.p[P_LFO_RATE] = wide(value_[LFO] >> 4);
        p.p[P_DCO_LFO] = wide(value_[LFO] & 15);
        p.p[P_VCA_LEVEL] = 127;
        p.p[P_T1] = seven(T1);
        p.p[P_L1] = seven(L1);
        p.p[P_T2] = seven(T2);
        p.p[P_L2] = seven(L2);
        p.p[P_T3] = seven(T3);
        p.p[P_L3] = seven(L3);
        p.p[P_T4] = seven(T4);
        uint8_t record[AJ_TONE_BYTES];
        aj_program_encode(&p, record);
        aj_os_set_tone(&os_, record);
    }

    void setIncrement() {
        const float fs = static_cast<float>(engineRate_);
        const float hz = std::min(baseHz_ * ratio_, 0.2f * fs);
        dco_.inc = static_cast<uint32_t>(hz * (256.0f * static_cast<float>(1u << AJ_FRAC) / fs));
    }

    void setWave(uint8_t c00e, uint8_t c00f, uint8_t pw) {
        if (c00e == wave_.c00e && c00f == wave_.c00f && pw == wave_.pw) return;
        aj_wave_set(&wave_, c00e, c00f, pw);
        aj_dco_start(&dco_, &wave_);
    }

    // One half of the OS's main loop, and what it wrote taking effect.
    void halfLoop() {
        aj_os_half_loop(&os_, &writes_);
        setWave(writes_.c00e, writes_.c00f, writes_.pw[0]);
        baseHz_ = aj_dco_hz(writes_.word[0], writes_.c00f >> 4);
        setIncrement();
        const int hpf = writes_.latch >> 5 & 3;
        if (hpf != hpfSetting_) {
            hpfSetting_ = hpf;
            aj_hpf_coefs(hpf, rate_, hpf_.b, hpf_.a);
        }
        untilTick_ += static_cast<int64_t>(half_ ? AJ_TICK_CYCLES_B : AJ_TICK_CYCLES_A) * engineRate_;
        untilPw_ = untilTick_ / 2;
        pwPending_ = true;
        half_ ^= 1;
        if (!held_ && offTicks_ < 2) ++offTicks_;
    }

    // The filter's coefficients and the VCA's target, from the CVs (smoothed: DCO-2's MODEL).
    void control() {
        const float fs = static_cast<float>(engineRate_);
        const float volume = (VCA_FULL - static_cast<float>(writes_.dac[7])) / VCA_FULL
                             * static_cast<float>(writes_.dac[14]) / VOLUME_FULL;
        level_ += (volume - level_) * cvCoef_;
        vcfCv_ += (static_cast<float>(writes_.dac[0]) - vcfCv_) * cvCoef_;
        resCv_ += (static_cast<float>(writes_.dac[6]) - resCv_) * cvCoef_;
        const float fc = std::min(aj_cutoff_hz(vcfCv_), 0.4f * fs);
        g_ = aj_tanf(3.14159265f * fc / fs);
        k_ = aj_feedback(resCv_);
        // aj_feedback(0) is k at CV 0: the passband 1 / (1 + k) is 1 at the lowest resonance.
        gainTarget_ = static_cast<float>(writes_.dac[8]) / VCA_FULL * level_ * (1.0f + aj_feedback(0.0f));
    }

    float engineSample() {
        if (untilTick_ <= 0) halfLoop();
        if (pwPending_ && untilPw_ <= 0) {
            pwPending_ = false;
            setWave(wave_.c00e, wave_.c00f, writes_.pw[1]);
        }
        if (ctlLeft_ <= 0) {
            control();
            ctlLeft_ = CTL;
        }
        noiseAcc_ += NOISE_HZ;
        if (noiseAcc_ >= static_cast<unsigned>(engineRate_)) {
            noiseAcc_ -= static_cast<unsigned>(engineRate_);
            noise_ = (noise_ >> 1) ^ ((0u - (noise_ & 1u)) & (1u << 16 | 1u << 13));   // 17-bit LFSR
            noiseBit_ = static_cast<float>(noise_ & 1u);
        }
        const float y = aj_dco_next(&dco_, &wave_) + wave_.noise_level * noiseBit_;
        const float coupled = couplingCoef_ * (vcf_.hp_y + y - vcf_.hp_x);
        vcf_.hp_x = y;
        vcf_.hp_y = coupled;
        gain_ += (gainTarget_ - gain_) * gainCoef_;
        --ctlLeft_;
        untilTick_ -= US;
        untilPw_ -= US;
        return aj_vcf_step(&vcf_, coupled, g_, k_) * gain_;
    }

    uint8_t value_[COUNT] = {};
    aj_os_t os_{};
    aj_writes_t writes_{};
    aj_wave_t wave_{};
    aj_dco_t dco_{};
    aj_vcf_t vcf_{};
    aj_hpf_t hpf_{};
    float hbCoef_[HB_TAPS] = {};
    float hb_[2 * HB_TAPS] = {};
    int hbPos_ = 0;

    float rate_ = 48000.0f;
    int engineRate_ = 96000;
    float cvCoef_ = 0.0f, gainCoef_ = 0.0f, couplingCoef_ = 0.0f;
    int quietLength_ = 0;

    uint32_t noise_ = 0x1FFFFu;
    unsigned noiseAcc_ = 0;
    float noiseBit_ = 0.0f;
    int64_t untilTick_ = 0, untilPw_ = 0;
    bool pwPending_ = false;
    int half_ = 0;
    int hpfSetting_ = -1;
    int ctlLeft_ = 0;
    float vcfCv_ = 0.0f, resCv_ = 0.0f, level_ = 0.0f, g_ = 0.1f, k_ = 1.0f;
    float gain_ = 0.0f, gainTarget_ = 0.0f;
    float baseHz_ = 0.0f, ratio_ = 1.0f;
    int note_ = 60;
    bool held_ = false, done_ = true;
    int offTicks_ = 0, quiet_ = 0;
};

}  // namespace

const Engine& hoover_engine() {
    static const Engine e{"SUCKER", HOOVER_PARAMS, COUNT, HOOVER_PRESETS, HOOVER_PRESET_COUNT,
                          []() -> std::unique_ptr<Voice> { return std::make_unique<Hoover>(); },
                          true, "HOOVER"};
    return e;
}

}  // namespace synth::va
