// Every built engine under synths/va, on its own: it sounds, repeats exactly, stops, stays finite at the
// ends of every parameter, and allocates nothing after prepare().
#include "../../native/synths/va/va-voice.h"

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

int main() {
    test_steps();
    test_acid_carry();
    test_mono_carry();
    for (int i = 0; i < ENGINES; ++i) {
        const Engine& e = engine(i);
        if (e.paramCount == 0) std::printf("%s not built\n", e.name);
        else test_engine(e);
    }
    return g_failures == 0 ? 0 : 1;
}
