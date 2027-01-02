// Every built engine under synths/va, on its own: it sounds, repeats exactly, stops, stays finite at the
// ends of every parameter, and allocates nothing after prepare().
#include "../../native/synths/va/va-voice.h"
#include "../../native/synths/va/mono/mz101/Decimator.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <vector>

static std::atomic<bool> g_counting{false};
static std::atomic<long> g_allocations{0};

void* operator new(std::size_t n) {
    if (g_counting.load()) g_allocations.fetch_add(1);
    if (void* p = std::malloc(n ? n : 1)) return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t n) { return operator new(n); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

using namespace synth::va;

static int g_failures = 0;
#define CHECK(c, what) \
    do { if (!(c)) { std::printf("FAIL %s: %s (line %d)\n", what, #c, __LINE__); ++g_failures; } } while (0)

constexpr int RATE = 48000, BLOCK = 128;

// One second held, then released until finished (at most 30 s). Appends to `out`.
static bool play(Voice& v, float note, int velocity, std::vector<float>& out) {
    float block[BLOCK];
    v.noteOn(note, velocity, false);
    for (int i = 0; i < RATE / BLOCK; ++i) {
        v.render(block, BLOCK, note);
        out.insert(out.end(), block, block + BLOCK);
    }
    v.noteOff();
    for (int i = 0; i < 30 * RATE / BLOCK && !v.finished(); ++i) {
        v.render(block, BLOCK, note);
        out.insert(out.end(), block, block + BLOCK);
    }
    return v.finished();
}

static float peak(const std::vector<float>& s) {
    float p = 0.0f;
    for (float x : s) {
        if (!std::isfinite(x)) return INFINITY;
        if (std::fabs(x) > p) p = std::fabs(x);
    }
    return p;
}

static void test_engine(const Engine& e) {
    CHECK(e.paramCount > 0 && e.paramCount <= PARAMS, e.name);
    CHECK(e.presetCount > 0, e.name);
    // One name each on the INSTRUMENT screen, whose other rows have these.
    static const char* const SCREEN[] = {"TYPE",  "NAME",   "ROOT",    "DETUNE", "TIC", "VOL", "PAN", "TSP", "PRESET", "DRIVE",
                                         "FILTER", "CRUSH", "FREQ",    "DWNSMPL", "RES", "REV", "DEL", "EQ"};
    for (int i = 0; i < e.paramCount; ++i) {
        CHECK(std::strlen(e.params[i].name) <= 6, e.name);
        for (const char* other : SCREEN) CHECK(std::strcmp(e.params[i].name, other) != 0, e.name);
        for (int j = 0; j < i; ++j) CHECK(std::strcmp(e.params[i].name, e.params[j].name) != 0, e.name);
    }

    auto v = e.make();
    v->prepare(RATE);
    std::vector<float> first, second;
    first.reserve(32 * RATE);
    second.reserve(32 * RATE);

    for (int preset = 0; preset < e.presetCount; ++preset) {
        CHECK(std::strlen(e.presets[preset].name) <= 12, e.name);
        for (int i = 0; i < e.paramCount; ++i) {
            CHECK(takes(e.params[i].def, e.params[i].top), e.params[i].name);
            CHECK(takes(e.presets[preset].value[i], e.params[i].top), e.presets[preset].name);
        }
        first.clear();
        second.clear();
        g_counting = true;
        v->reset();
        for (int i = 0; i < e.paramCount; ++i) v->set(i, e.presets[preset].value[i]);
        const bool stopped = play(*v, 48.0f, 100, first);
        v->reset();
        for (int i = 0; i < e.paramCount; ++i) v->set(i, e.presets[preset].value[i]);
        play(*v, 48.0f, 100, second);
        g_counting = false;
        CHECK(stopped, e.name);
        CHECK(peak(first) > 0.01f && peak(first) <= 2.0f, e.name);
        CHECK(first == second, e.name);
    }

    // Each parameter at each end, and all of them together.
    for (int which = -1; which < e.paramCount; ++which) {
        for (int value : {0, 255}) {
            first.clear();
            g_counting = true;
            v->reset();
            for (int i = 0; i < e.paramCount; ++i)
                v->set(i, static_cast<uint8_t>(which < 0 || which == i ? value : e.params[i].def));
            for (float note : {12.0f, 108.0f}) {
                float block[BLOCK];
                v->noteOn(note, 127, false);
                for (int i = 0; i < RATE / 4 / BLOCK; ++i) {
                    v->render(block, BLOCK, note);
                    first.insert(first.end(), block, block + BLOCK);
                }
                v->noteOn(note - 7.0f, 1, true);
                v->render(block, 1, note - 7.0f);
                first.push_back(block[0]);
                v->noteOff();
            }
            g_counting = false;
            CHECK(peak(first) <= 8.0f, e.name);
        }
    }
    CHECK(g_allocations.load() == 0, e.name);
    std::printf("%s checked: %d params, %d presets\n", e.name, e.paramCount, e.presetCount);
}

// The first 100 ms of an accented note on `v`, fresh from reset() and `carry`.
static std::vector<float> accent_after(Voice& v, const Engine& e, const Carry& carry, bool sounding) {
    std::vector<float> out(RATE / 10);
    v.reset();
    for (int i = 0; i < e.paramCount; ++i) v.set(i, e.presets[0].value[i]);
    v.load(carry, sounding);
    v.noteOn(36.0f, 127, false);
    v.render(out.data(), static_cast<int>(out.size()), 36.0f);
    return out;
}

// ACID's accent charge goes on into the next note, while the last one sounds.
static void test_acid_carry() {
    const Engine& e = acid_engine();
    auto first = e.make(), next = e.make();
    first->prepare(RATE);
    next->prepare(RATE);
    accent_after(*first, e, Carry{}, false);
    Carry carry;
    first->save(carry);
    CHECK(carry.valid, "ACID carry");
    const std::vector<float> alone = accent_after(*next, e, Carry{}, false);
    CHECK(accent_after(*next, e, carry, true) != alone, "ACID carry");
    CHECK(accent_after(*next, e, carry, false) == alone, "ACID carry");
}

// MONO's RANDOM wave and noise go on from the last note; without a carry each note repeats them.
static void test_mono_carry() {
    const Engine& e = mono_engine();
    auto first = e.make(), next = e.make();
    first->prepare(RATE);
    next->prepare(RATE);
    // NOISE HIT for the noise; a saw swept by the RANDOM wave for the LFO.
    uint8_t swept[PARAMS] = {};
    for (int i = 0; i < e.paramCount; ++i) swept[i] = e.params[i].def;
    swept[8] = 0xFF;    // MOD: the LFO on the cutoff
    swept[9] = 0xC0;    // LFO rate
    swept[15] = 0x20;   // SW: the RANDOM wave
    for (const uint8_t* value : {e.presets[4].value, static_cast<const uint8_t*>(swept)}) {
        const auto play_note = [&e, value](Voice& v, const Carry& carry) {
            std::vector<float> out(RATE / 2);
            v.reset();
            for (int i = 0; i < e.paramCount; ++i) v.set(i, value[i]);
            v.load(carry, false);
            v.noteOn(48.0f, 100, false);
            v.render(out.data(), static_cast<int>(out.size()), 48.0f);
            return out;
        };
        const std::vector<float> alone = play_note(*first, Carry{});
        Carry carry;
        first->save(carry);
        CHECK(play_note(*next, Carry{}) == alone, "MONO reset");
        CHECK(play_note(*next, carry) != alone, "MONO carry");
    }
}

// MONO's sound against its former model (lemus), so that a saved byte keeps its meaning. The reference
// numbers are computed from that model's component values (synths/va/mono/README.md, "Mapping"); they are
// not recordings. The measuring method is that of one-2/trance-mono, ci/sound.cpp.

// `seconds` of one note from a fresh voice, released at `off` seconds (< 0: held).
static std::vector<float> mono_note(const uint8_t* patch, int note, double seconds, double off = -1.0) {
    const Engine& e = mono_engine();
    auto v = e.make();
    v->prepare(RATE);
    for (int i = 0; i < e.paramCount; ++i) v->set(i, patch[i]);
    std::vector<float> out(static_cast<size_t>(seconds * RATE));
    const size_t release = off < 0 ? out.size() : static_cast<size_t>(off * RATE);
    v->noteOn(static_cast<float>(note), 100, false);
    for (size_t at = 0; at < out.size();) {
        if (at == release) v->noteOff();
        size_t n = std::min<size_t>(BLOCK, out.size() - at);
        if (at < release) n = std::min(n, release - at);
        v->render(out.data() + at, static_cast<int>(n), static_cast<float>(note));
        at += n;
    }
    return out;
}

// Rising crossings of the mean, armed below -30 % of the peak and confirmed above +30 %. 0: no period.
static double frequency(const std::vector<float>& x, double from) {
    const size_t a = static_cast<size_t>(from * RATE), b = x.size();
    double mean = 0, top = 0;
    for (size_t i = a; i < b; ++i) mean += x[i];
    mean /= static_cast<double>(b - a);
    for (size_t i = a; i < b; ++i) top = std::max(top, std::fabs(x[i] - mean));
    if (top < 1e-4) return 0;
    bool armed = false;
    double zero = -1, first = -1, last = -1;
    int count = 0;
    for (size_t i = a + 1; i < b; ++i) {
        const double p = x[i - 1] - mean, q = x[i] - mean;
        if (q < -0.3 * top) {
            armed = true;
            zero = -1;
        }
        if (armed && p < 0 && q >= 0) zero = static_cast<double>(i - 1) + p / (p - q);
        if (armed && q > 0.3 * top && zero >= 0) {
            if (first < 0) first = zero;
            else ++count;
            last = zero;
            armed = false;
        }
    }
    return count > 1 ? count * RATE / (last - first) : 0;
}

// The peak of each 2.5 ms: two periods of note 81 (880 Hz).
constexpr size_t WINDOW = RATE / 400;
static std::vector<float> envelope(const std::vector<float>& x) {
    std::vector<float> e;
    for (size_t i = 0; i + WINDOW <= x.size(); i += WINDOW) {
        float p = 0;
        for (size_t k = i; k < i + WINDOW; ++k) p = std::max(p, std::fabs(x[k]));
        e.push_back(p);
    }
    return e;
}

static void check_near(const char* what, int byte, double got, double want, bool ok) {
    std::printf("MONO %s %02X: %.4f, former model %.4f%s\n", what, byte, got, want, ok ? "" : "  <- FAIL");
    if (!ok) ++g_failures;
}

static void test_mono_sound() {
    // A saw, the filter open and without envelope, full sustain.
    //                 OSC   PW    SUB   NOISE FREQ  RES   ENV   KYBD  MOD   LFO   A     D     S     R     PORTA SW
    const uint8_t base[PARAMS] = {0xF0, 0x00, 0x00, 0x00, 0xFF, 0x00, 0x00, 0x00, 0x80, 0x60, 0x00, 0x00, 0xFF, 0x00, 0x00, 0x00};
    enum { OSC = 0, SUB = 2, FREQ = 4, RES = 5, KYBD = 7, ATTACK = 10, DECAY = 11, SUSTN = 12, RELSE = 13, SW = 15 };
    uint8_t p[PARAMS];
    const auto patch = [&p, &base] { std::memcpy(p, base, sizeof p); };

    // Level, within 3 dB: saw, square, sub.
    struct Level { int osc, sub; double db; };
    for (const Level& l : {Level{0xF0, 0x00, -11.9}, Level{0x0F, 0x00, -10.1}, Level{0x00, 0x54, -12.5}}) {
        patch();
        p[OSC] = static_cast<uint8_t>(l.osc);
        p[SUB] = static_cast<uint8_t>(l.sub);
        const auto x = mono_note(p, 48, 1.0);
        double sum = 0;
        for (size_t i = x.size() / 2; i < x.size(); ++i) sum += static_cast<double>(x[i]) * x[i];
        const double db = 10 * std::log10(sum / static_cast<double>(x.size() / 2) + 1e-18);
        check_near("level, dBFS rms, OSC/SUB", l.osc | l.sub, db, l.db, std::fabs(db - l.db) <= 3.0);
    }

    // Self-oscillation, within 0.08 octave (one semitone): CUTOFF, then KYBD FF over three notes.
    struct Osc { int cutoff, kybd, note; double hz; };
    for (const Osc& o : {Osc{0x40, 0x00, 60, 32.2}, Osc{0x60, 0x00, 60, 83}, Osc{0x80, 0x00, 60, 208},
                         Osc{0xA0, 0x00, 60, 532}, Osc{0xC0, 0x00, 60, 1442}, Osc{0x80, 0xFF, 48, 416},
                         Osc{0x80, 0xFF, 60, 832}, Osc{0x80, 0xFF, 72, 1664}}) {
        patch();
        p[OSC] = 0x00;
        p[RES] = 0xFF;
        p[SW] = 0x03;   // the VCA on GATE
        p[FREQ] = static_cast<uint8_t>(o.cutoff);
        p[KYBD] = static_cast<uint8_t>(o.kybd);
        const double f = frequency(mono_note(p, o.note, 5.0), 3.5);
        check_near(o.kybd ? "self-oscillation with KYBD FF, Hz, note" : "self-oscillation, Hz, CUTOFF",
             o.kybd ? o.note : o.cutoff, f, o.hz, f > 0 && std::fabs(std::log2(f / o.hz)) <= 0.08);
    }

    // Envelope times, within 20 %.
    struct Time { int byte; double seconds; };
    const auto close = [](double got, double want) { return got >= 0.8 * want && got <= 1.2 * want; };
    const double window = static_cast<double>(WINDOW) / RATE;
    for (const Time& t : {Time{0x80, 0.44}, Time{0xC0, 1.18}}) {
        patch();
        p[ATTACK] = static_cast<uint8_t>(t.byte);
        const auto e = envelope(mono_note(p, 81, 4.0));
        const float level = *std::max_element(e.end() - 80, e.end());
        size_t i = 0;
        while (i < e.size() && e[i] < 0.9f * level) ++i;
        const double got = static_cast<double>(i) * window;
        check_near("attack to 90 %, s, ATTACK", t.byte, got, t.seconds, close(got, t.seconds));
    }
    const Time falls[] = {{0x40, 0.368}, {0x80, 1.235}, {0xC0, 3.31}};
    for (const Time& t : falls) {
        patch();
        p[DECAY] = static_cast<uint8_t>(t.byte);
        p[SUSTN] = 0x00;
        const auto e = envelope(mono_note(p, 81, 6.0));
        const auto top = std::max_element(e.begin(), e.end());
        auto i = top;
        while (i != e.end() && *i > 0.1f * *top) ++i;
        const double got = static_cast<double>(i - top) * window;
        check_near("decay to -20 dB, s, DECAY", t.byte, got, t.seconds, close(got, t.seconds));
    }
    for (const Time& t : falls) {
        patch();
        p[RELSE] = static_cast<uint8_t>(t.byte);
        const auto e = envelope(mono_note(p, 81, 7.0, 1.0));
        const auto off = e.begin() + static_cast<std::ptrdiff_t>(1.0 / window);
        const float level = *std::max_element(off - 80, off);
        auto i = off;
        while (i != e.end() && *i > 0.1f * level) ++i;
        const double got = static_cast<double>(i - off) * window;
        check_near("release to -20 dB, s, RELSE", t.byte, got, t.seconds, close(got, t.seconds));
    }
}

// Every value of the digits that select something gives its own sound.
struct Digits {
    int     param, shift, count;               // the digit swept, and how many values it has
    uint8_t base;                              // the byte's other digit
    int     also, alsoValue, more, moreValue;  // other parameters set for it (-1: none)
};

static void test_digits(const Engine& e, const Digits& d) {
    auto v = e.make();
    v->prepare(RATE);
    std::vector<std::vector<float>> heard;
    for (int n = 0; n < d.count; ++n) {
        std::vector<float> out(RATE / 2);
        v->reset();
        for (int i = 0; i < e.paramCount; ++i) v->set(i, e.params[i].def);
        if (d.also >= 0) v->set(d.also, static_cast<uint8_t>(d.alsoValue));
        if (d.more >= 0) v->set(d.more, static_cast<uint8_t>(d.moreValue));
        const uint8_t value = static_cast<uint8_t>(d.base | n << d.shift);
        CHECK(takes(value, e.params[d.param].top), e.name);
        v->set(d.param, value);
        v->noteOn(48.0f, 100, false);
        v->render(out.data(), static_cast<int>(out.size()), 48.0f);
        for (const std::vector<float>& other : heard) CHECK(out != other, e.params[d.param].name);
        heard.push_back(std::move(out));
    }
}

static void test_steps() {
    const Engine& hoover = hoover_engine();
    for (const Digits& d : {Digits{0, 0, 6, 0x00, -1, 0, -1, 0},     // saw
                            Digits{0, 4, 8, 0x00, -1, 0, -1, 0},     // pulse, pitch envelope
                            Digits{1, 0, 4, 0x00, -1, 0, -1, 0},     // sub level
                            Digits{1, 4, 12, 0x03, -1, 0, -1, 0},    // sub wave, VCA
                            Digits{2, 0, 4, 0x00, -1, 0, -1, 0},     // HPF
                            Digits{2, 4, 4, 0x01, -1, 0, -1, 0}})    // noise
        test_digits(hoover, d);
    const Engine& poly = poly_engine();
    test_digits(poly, Digits{0, 4, 4, 0x02, -1, 0, -1, 0});          // HPF
    test_digits(poly, Digits{0, 0, 16, 0x10, 1, 0x40, 2, 0x80});     // waveform, VCA
    test_digits(mono_engine(), Digits{15, 4, 4, 0x00, 8, 0xFF, 9, 0xC0});   // LFO wave

    CHECK(snap(0x05, 0x06, 0x75) == 0x10, "snap");
    CHECK(snap(0x10, 0x0F, 0x75) == 0x05, "snap");
    CHECK(snap(0x71, 0x81, 0x75) == 0x75, "snap");
    CHECK(snap(0x75, 0x65, 0x75) == 0x65, "snap");
}

// MONO's filter uses a ratio of polynomials for tan (#101), and its decimator adds the taps in 16 sums
// (#97). Both stay close to the plain forms.
static void test_mono_math() {
    double worst = 0.0;
    for (int i = 1; i <= 100000; ++i) {
        const float x = static_cast<float>(0.35 * sh101::pi * i / 100000);
        worst = std::max(worst, std::fabs(sh101::tanPrewarp(x) / std::tan(static_cast<double>(x)) - 1.0));
    }
    CHECK(worst < 1.0e-6, "MONO tan");

    for (const int factor : {2, 4}) {
        sh101::Decimator d;
        d.prepare(factor, RATE);
        const int taps = 64 * factor;
        std::vector<float> h(taps);
        d.push(1.0f);                       // the impulse response is the taps, newest first
        for (int n = 0; n < taps; ++n) { h[n] = d.output(); d.push(0.0f); }
        d.clear();
        std::vector<float> in(taps);
        for (int n = 0; n < taps; ++n) d.push(in[n] = static_cast<float>(std::sin(0.7 * n * n)));
        double sum = 0.0;
        for (int n = 0; n < taps; ++n) sum += static_cast<double>(h[n]) * in[taps - 1 - n];
        CHECK(std::fabs(d.output() - sum) < 1.0e-5, "MONO decimator");
    }
}

int main() {
    test_mono_math();
    test_steps();
    test_acid_carry();
    test_mono_carry();
    test_mono_sound();
    for (int i = 0; i < ENGINES; ++i) {
        const Engine& e = engine(i);
        if (e.paramCount == 0) std::printf("%s not built\n", e.name);
        else test_engine(e);
    }
    return g_failures == 0 ? 0 : 1;
}
