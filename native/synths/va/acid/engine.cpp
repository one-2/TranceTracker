// ACID: a TB-303 voice. The filters and envelopes are Open303's (open303/, MIT, Copyright (c) 2009
// Robin Schmidt). The order of the blocks, the constants, the envelope-modulation formula and the two
// wave shapes follow rosic_Open303 and rosic_MipMappedWaveTable. Open303's own class is not used: its
// note list allocates.
//
// The tracker's side: a note with velocity 100 (V 64) or more is accented; a legato note is a 303 slide (the
// envelopes go on, the pitch glides).
#include "../va-voice.h"

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wshadow"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#elif defined(_MSC_VER)
#pragma warning(push, 0)
#endif
#include "open303/rosic_AnalogEnvelope.h"
#include "open303/rosic_BiquadFilter.h"
#include "open303/rosic_DecayEnvelope.h"
#include "open303/rosic_EllipticQuarterBandFilter.h"
#include "open303/rosic_LeakyIntegrator.h"
#include "open303/rosic_OnePoleFilter.h"
#include "open303/rosic_TeeBeeFilter.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#elif defined(_MSC_VER)
#pragma warning(pop)
#endif

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>
#include <utility>
#include <vector>

namespace synth::va {
namespace {

// ─── The oscillator's waves ─────────────────────────────────────────────────────────────────────

constexpr int TABLE = 2048, MIPS = 12, OVERSAMPLE = 4;
constexpr double TWO_PI = 6.283185307179586476925286766559;

// In place, TABLE points. The inverse is not scaled.
void fft(std::vector<double>& re, std::vector<double>& im, bool inverse) {
    for (int i = 1, j = 0; i < TABLE; ++i) {
        int bit = TABLE >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) {
            std::swap(re[i], re[j]);
            std::swap(im[i], im[j]);
        }
    }
    for (int len = 2; len <= TABLE; len <<= 1) {
        const double step = (inverse ? TWO_PI : -TWO_PI) / len;
        for (int i = 0; i < TABLE; i += len)
            for (int k = 0; k < len / 2; ++k) {
                const double c = std::cos(step * k), s = std::sin(step * k);
                const int    a = i + k, b = a + len / 2;
                const double tr = re[b] * c - im[b] * s;
                const double ti = re[b] * s + im[b] * c;
                re[b] = re[a] - tr;
                im[b] = im[a] - ti;
                re[a] += tr;
                im[a] += ti;
            }
    }
}

// One wave, band-limited by the octave: table t > 0 keeps the harmonics under TABLE / 2 >> t. One more
// sample at the end of each, for the interpolation.
struct Wave {
    std::vector<double> mip[MIPS];

    explicit Wave(const std::vector<double>& proto) {
        std::vector<double> re = proto, im(TABLE, 0.0);
        fft(re, im, false);
        for (int t = 0; t < MIPS; ++t) {
            std::vector<double>& out = mip[t];
            if (t == 0) {
                out = proto;
            } else {
                const int keep = (TABLE / 2) >> t;
                std::vector<double> r(TABLE, 0.0), i(TABLE, 0.0);
                for (int k = 1; k < keep; ++k) {
                    r[k]         = re[k];
                    i[k]         = im[k];
                    r[TABLE - k] = re[TABLE - k];
                    i[TABLE - k] = im[TABLE - k];
                }
                fft(r, i, true);
                for (double& x : r) x /= TABLE;
                out = std::move(r);
            }
            out.push_back(out[0]);
        }
    }
};

std::vector<double> saw_shape() {
    std::vector<double> w(TABLE);
    const int half = TABLE / 2;
    for (int n = 0; n < half; ++n) w[n] = static_cast<double>(n) / (half - 1);
    for (int n = half; n < TABLE; ++n) w[n] = -1.0 + static_cast<double>(n - half) / half;
    return w;
}

// The 303's square: the saw through a tanh shaper (drive 36.9 dB, offset 4.37), turned half a cycle.
std::vector<double> square_shape() {
    const std::vector<double> saw = saw_shape();
    const double drive = rosic::dB2amp(36.9);
    std::vector<double> w(TABLE);
    for (int n = 0; n < TABLE; ++n) w[(n + TABLE / 2) % TABLE] = -std::tanh(drive * saw[n] + 4.37);
    return w;
}

struct Waves {
    Wave saw{saw_shape()};
    Wave square{square_shape()};
};

// Built by the first prepare(), read only after it, one set for every voice.
const Waves& waves() {
    static const Waves w;
    return w;
}

// ─── Parameters and presets ─────────────────────────────────────────────────────────────────────

enum { WAVE, CUTOFF, RESO, ENVMOD, DECAY, ACCENT, SLIDE, TUNE, DRIVE, COUNT };

constexpr Param ACID_PARAMS[] = {
    {"WAVE", 0x00},  {"CUTOFF", 0x60}, {"RESO", 0xA0}, {"ENVMOD", 0x60}, {"DECAY", 0x80},
    {"ACCENT", 0x80}, {"SLIDE", 0x4D}, {"TUNE", 0x80}, {"DRIVE", 0x00}};
static_assert(std::size(ACID_PARAMS) == COUNT && COUNT <= PARAMS, "a name per parameter");

//                                   WAVE  CUT   RESO  ENV   DEC   ACC   SLIDE TUNE  DRIVE
constexpr Preset ACID_PRESETS[] = {
    {"CLASSIC SAW",  {0x00, 0x60, 0xB0, 0x70, 0x80, 0x90, 0x4D, 0x80, 0x00}},
    {"SQUARE BASS",  {0xFF, 0x50, 0x90, 0x50, 0x90, 0x70, 0x4D, 0x80, 0x00}},
    {"RUBBER",       {0x00, 0x30, 0xC0, 0x90, 0x50, 0x60, 0x70, 0x80, 0x00}},
    {"SQUELCH",      {0x00, 0x48, 0xE8, 0xC0, 0x60, 0xC0, 0x4D, 0x80, 0x20}},
    {"SCREAMER",     {0x00, 0xA0, 0xF0, 0xA0, 0x90, 0xE0, 0x4D, 0x80, 0xB0}},
    {"HOLLOW",       {0xFF, 0x80, 0xD0, 0x30, 0xC0, 0x80, 0x60, 0x80, 0x00}},
    {"DEEP SUB",     {0xFF, 0x10, 0x30, 0x20, 0xB0, 0x30, 0x4D, 0x80, 0x00}},
    {"DIRTY LEAD",   {0x60, 0xB0, 0xC0, 0x60, 0xD0, 0xA0, 0x60, 0x80, 0xE0}},
};

// ─── The voice ──────────────────────────────────────────────────────────────────────────────────

constexpr int    ACCENT_VELOCITY = 100;   // Open303's threshold
constexpr double ACCENT_DECAY_MS = 200.0;
constexpr double NORMAL_RELEASE_MS = 1.0, ACCENT_RELEASE_MS = 50.0;
constexpr double SILENT = 1.0e-5;

// Everything that holds sound. All of it by value: a new one is a reset, without the heap.
struct Core {
    rosic::TeeBeeFilter              filter;
    rosic::AnalogEnvelope            ampEnv;
    rosic::DecayEnvelope             mainEnv;
    rosic::LeakyIntegrator           slew, rc1, rc2;
    rosic::BiquadFilter              declick, notch;
    rosic::OnePoleFilter             highpass1, highpass2, allpass;
    rosic::EllipticQuarterBandFilter antiAlias;

    explicit Core(double rate) {
        mainEnv.setSampleRate(rate);
        mainEnv.setNormalizeSum(false);
        ampEnv.setSampleRate(rate);
        ampEnv.setAttack(0.0);
        ampEnv.setDecay(1230.0);
        ampEnv.setSustainLevel(0.0);
        ampEnv.setRelease(NORMAL_RELEASE_MS);
        ampEnv.setTauScale(1.0);
        slew.setSampleRate(rate);
        rc1.setSampleRate(rate);
        rc2.setSampleRate(rate);
        rc1.setTimeConstant(0.0);
        rc2.setTimeConstant(15.0);
        declick.setSampleRate(rate);
        declick.setMode(rosic::BiquadFilter::LOWPASS12);
        declick.setGain(rosic::amp2dB(std::sqrt(0.5)));
        declick.setFrequency(200.0);
        notch.setSampleRate(rate);
        notch.setMode(rosic::BiquadFilter::BANDREJECT);
        notch.setFrequency(7.5164);
        notch.setBandwidth(4.7);
        highpass2.setSampleRate(rate);
        highpass2.setMode(rosic::OnePoleFilter::HIGHPASS);
        highpass2.setCutoff(24.167);
        allpass.setSampleRate(rate);
        allpass.setMode(rosic::OnePoleFilter::ALLPASS);
        allpass.setCutoff(14.008);
        highpass1.setSampleRate(OVERSAMPLE * rate);
        highpass1.setMode(rosic::OnePoleFilter::HIGHPASS);
        highpass1.setCutoff(44.486);
        filter.setSampleRate(OVERSAMPLE * rate);
        filter.setFeedbackHighpassCutoff(150.0);
    }
};

double exp_map(double x, double lo, double hi) { return lo * std::exp(x * std::log(hi / lo)); }

class Acid final : public Voice {
public:
    void prepare(float sampleRate) override {
        rate_  = sampleRate > 0.0f ? sampleRate : 44100.0;
        waves_ = &waves();
        reset();
    }

    void reset() override {
        core_     = Core(rate_);
        accented_ = false;
        for (int i = 0; i < COUNT; ++i) value_[i] = ACID_PARAMS[i].def;
        for (int i = 0; i < COUNT; ++i) apply(i);
        phase_     = 0.0;
        sweep_     = 0.0;
        sliding_   = false;
        held_      = false;
        finished_  = true;
    }

    void set(int param, uint8_t value) override {
        if (param < 0 || param >= COUNT) return;
        value_[param] = value;
        apply(param);
    }

    void noteOn(float midiNote, int velocity, bool legato) override {
        const bool slide = legato && !finished_;
        accented_ = velocity >= ACCENT_VELOCITY;
        core_.mainEnv.setDecayTimeConstant(accented_ ? ACCENT_DECAY_MS : decayMs_);
        core_.ampEnv.setRelease(accented_ ? ACCENT_RELEASE_MS : NORMAL_RELEASE_MS);
        sliding_  = slide;
        held_     = true;
        if (slide) return;
        core_.slew.setState(frequency(midiNote));
        core_.mainEnv.trigger();
        core_.ampEnv.noteOn(true);
        finished_ = false;
    }

    void noteOff() override {
        if (!held_) return;
        held_ = false;
        core_.ampEnv.noteOff();
    }

    void render(float* out, int frames, float midiNote) override {
        if (finished_) {
            std::fill(out, out + frames, 0.0f);
            return;
        }
        const double target = frequency(midiNote);
        const double blend  = value_[WAVE] / 255.0;
        const double gain   = 0.3 * (1.0 + 8.0 * drive_);
        const double level  = 0.9 / (1.0 + drive_);
        double loudest = 0.0;
        for (int n = 0; n < frames; ++n) {
            double freq = target;
            if (sliding_) {
                freq = core_.slew.getSample(target);
                if (std::fabs(freq - target) < 1.0e-4 * target) sliding_ = false;
            } else {
                core_.slew.setState(target);
            }
            const double increment = TABLE * std::min(freq, 20000.0) / (OVERSAMPLE * rate_);
            const int    table     = std::clamp(std::ilogb(increment) + 2, 0, MIPS - 1);

            const double mainOut = core_.mainEnv.getSample();
            const double slow    = core_.rc1.getSample(mainOut);
            const double accent  = accented_ ? accent_ : 0.0;
            sweep_               = core_.rc2.getSample(accent > 0.0 ? mainOut : 0.0);
            const double octaves = envScaler_ * (slow - envOffset_) + accent * sweep_;
            core_.filter.setCutoff(cutoffHz_ * std::pow(2.0, octaves));

            double amp = core_.ampEnv.getSample();
            loudest    = std::max(loudest, std::fabs(amp));
            if (core_.ampEnv.isNoteOn()) amp += 0.45 * mainOut + accent * 4.0 * mainOut;
            amp = core_.declick.getSample(amp);

            double s = 0.0;
            for (int i = 0; i < OVERSAMPLE; ++i) {
                while (phase_ >= TABLE) phase_ -= TABLE;
                const int    at   = static_cast<int>(phase_);
                const double frac = phase_ - at;
                const std::vector<double>& saw    = waves_->saw.mip[table];
                const std::vector<double>& square = waves_->square.mip[table];
                const double a = saw[at] + frac * (saw[at + 1] - saw[at]);
                const double b = square[at] + frac * (square[at + 1] - square[at]);
                phase_ += increment;
                s = -((1.0 - blend) * a + blend * 0.5 * b);
                s = core_.highpass1.getSample(s);
                s = core_.filter.getSample(s);
                s = core_.antiAlias.getSample(s);
            }
            s = core_.allpass.getSample(s);
            s = core_.highpass2.getSample(s);
            s = core_.notch.getSample(s);
            out[n]  = static_cast<float>(level * std::tanh(gain * s * amp));
            loudest = std::max(loudest, std::fabs(amp));
        }
        // Released, or a held note that has decayed: nothing comes back without a new note.
        if (frames > 0 && loudest < SILENT) finished_ = true;
    }

    bool finished() const override { return finished_; }

    // The accent sweep's charge. On the 303 it is one capacitor for every note, so an accent that comes
    // before the last one has drained starts from what is left.
    void save(Carry& c) const override {
        std::memcpy(c.bytes, &sweep_, sizeof sweep_);
        c.valid = true;
    }

    void load(const Carry& c, bool sounding) override {
        if (!c.valid || !sounding) return;   // nothing sounds: 15 ms have drained it
        std::memcpy(&sweep_, c.bytes, sizeof sweep_);
        core_.rc2.setState(sweep_);
    }

private:
    double frequency(float midiNote) const {
        return std::clamp(440.0 * std::pow(2.0, (midiNote + tune_ - 69.0) / 12.0), 1.0, 20000.0);
    }

    // The 303's measured mapping of CUTOFF and ENVMOD to the sweep (Open303,
    // calculateEnvModScalerAndOffset).
    void envelope_mod() {
        const double e   = value_[ENVMOD] / 255.0;
        const double c   = value_[CUTOFF] / 255.0;
        const double low = 3.773996325111173 * e + 0.736965594166206;
        const double top = 4.194548788411135 * e + 0.864344900642434;
        envScaler_ = (1.0 - c) * low + c * top;
        envOffset_ = 0.048292930943553 * c + 0.294391201442418;
    }

    void apply(int param) {
        const double x = value_[param] / 255.0;
        switch (param) {
            case CUTOFF:
                cutoffHz_ = exp_map(x, 313.8152786059267, 2394.411986817546);
                envelope_mod();
                break;
            case RESO: core_.filter.setResonance(100.0 * x); break;
            case ENVMOD: envelope_mod(); break;
            case DECAY:
                decayMs_ = exp_map(x, 200.0, 2000.0);
                if (!accented_) core_.mainEnv.setDecayTimeConstant(decayMs_);
                break;
            case ACCENT: accent_ = x; break;
            // 0..200 ms; the glide's time constant is a fifth of it, as Open303's.
            case SLIDE: core_.slew.setTimeConstant(0.2 * 200.0 * x); break;
            case TUNE: tune_ = (value_[TUNE] - 128) / 128.0; break;   // up to a semitone either way
            case DRIVE: drive_ = x; break;
            default: break;   // WAVE is read by render()
        }
    }

    double       rate_ = 44100.0;
    const Waves* waves_ = nullptr;
    Core         core_{44100.0};
    uint8_t      value_[COUNT] = {};
    double       phase_ = 0.0, cutoffHz_ = 1000.0, envScaler_ = 0.0, envOffset_ = 0.0;
    double       decayMs_ = 500.0, accent_ = 0.0, tune_ = 0.0, drive_ = 0.0, sweep_ = 0.0;
    bool         accented_ = false, sliding_ = false, held_ = false, finished_ = true;
};

}  // namespace

const Engine& acid_engine() {
    static const Engine e{"ACID", ACID_PARAMS, COUNT, ACID_PRESETS,
                          static_cast<int>(std::size(ACID_PRESETS)),
                          []() -> std::unique_ptr<Voice> { return std::make_unique<Acid>(); }};
    return e;
}

}  // namespace synth::va
