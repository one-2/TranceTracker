// DESK DRIVE (effects/modules/desk-drive.h) against the curve of the Airwindows Mackity it is ported
// from. `drive_test --report` also prints level, aliasing and CPU figures.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <vector>

#include "effects/modules/desk-drive.h"

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            std::exit(1);                                                        \
        }                                                                        \
    } while (0)

static constexpr double PI = 3.14159265358979323846;

struct Stereo {
    std::vector<float> l, r;
};

static Stereo sine(double hz, double rate, int n, float level) {
    Stereo s;
    s.l.resize(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) s.l[static_cast<size_t>(i)] = level * static_cast<float>(std::sin(2.0 * PI * hz * i / rate));
    s.r = s.l;
    for (float& v : s.r) v *= 0.5f;
    return s;
}

static void run(DeskDrive& d, Stereo& s, int block = 256) {
    const int n = static_cast<int>(s.l.size());
    for (int at = 0; at < n; at += block)
        d.process(s.l.data() + at, s.r.data() + at, std::min(block, n - at));
}

static double rms(const std::vector<float>& v, size_t from) {
    double sum = 0.0;
    for (size_t i = from; i < v.size(); ++i) sum += static_cast<double>(v[i]) * v[i];
    return std::sqrt(sum / static_cast<double>(v.size() - from));
}

// MackityProc.cpp, processDoubleReplacing, one channel, without dither. A is IN TRIM, B is OUT PAD.
static std::vector<double> mackity(const std::vector<float>& in, double rate, double A, double B) {
    const double overallscale = rate / 44100.0;
    double inTrim = A * 10.0;
    inTrim *= inTrim;
    const double iirA = 0.001860867 / overallscale, iirB = 0.000287496 / overallscale;
    double qa[15] = {}, qb[15] = {};
    qa[0] = qb[0] = 19160.0 / rate;
    qa[1] = 0.431684981684982;
    qb[1] = 1.1582298;
    for (double* q : {qa, qb}) {
        const double K = std::tan(PI * q[0]), norm = 1.0 / (1.0 + K / q[1] + K * K);
        q[2] = K * K * norm;
        q[3] = 2.0 * q[2];
        q[4] = q[2];
        q[5] = 2.0 * (K * K - 1.0) * norm;
        q[6] = (1.0 - K / q[1] + K * K) * norm;
    }
    auto df1 = [](double* q, double x) {
        const double y = q[2] * x + q[3] * q[7] + q[4] * q[8] - q[5] * q[9] - q[6] * q[10];
        q[8] = q[7];
        q[7] = x;
        q[10] = q[9];
        q[9] = y;
        return y;
    };
    double sa = 0.0, sb = 0.0;
    std::vector<double> out;
    for (const float v : in) {
        double x = v;
        sa = sa * (1.0 - iirA) + x * iirA;
        x -= sa;
        if (inTrim != 1.0) x *= inTrim;
        x = df1(qa, x);
        if (x > 1.0) x = 1.0;
        if (x < -1.0) x = -1.0;
        x -= std::pow(x, 5) * 0.1768;
        x = df1(qb, x);
        sb = sb * (1.0 - iirB) + x * iirB;
        x -= sb;
        if (B != 1.0) x *= B;
        out.push_back(x);
    }
    return out;
}

// Tolerance: 1e-5 of full scale on every sample (-100 dBFS).
static void test_reference() {
    for (const double rate : {44100.0, 48000.0}) {
        for (const int drive : {1, 64, 128, 255}) {
            for (const float level : {0.01f, 0.25f, 0.9f}) {
                Stereo s = sine(220.0, rate, 8192, level);
                const Stereo dry = s;
                DeskDrive d;
                d.reset(static_cast<float>(rate));
                d.setDrive(drive);
                run(d, s);
                const double A = std::sqrt(static_cast<double>(DeskDrive::inGain(drive))) / 10.0;
                const double B = DeskDrive::outPad(drive);
                const std::vector<double> l = mackity(dry.l, rate, A, B), r = mackity(dry.r, rate, A, B);
                for (size_t i = 0; i < l.size(); ++i) {
                    CHECK(std::fabs(s.l[i] - l[i]) < 1e-5);
                    CHECK(std::fabs(s.r[i] - r[i]) < 1e-5);
                }
            }
        }
    }
}

static void test_off_is_bit_exact() {
    std::vector<float> l = {0.0f, -0.0f, 1.0f, -3.5f, 1e-42f, std::numeric_limits<float>::infinity(),
                            std::numeric_limits<float>::quiet_NaN(), 0.123456789f};
    std::vector<float> r = l;
    const std::vector<float> was = l;
    DeskDrive d;
    d.reset(48000.0f);
    d.setDrive(0);
    d.process(l.data(), r.data(), static_cast<int>(l.size()));
    CHECK(std::memcmp(l.data(), was.data(), was.size() * sizeof(float)) == 0);
    CHECK(std::memcmp(r.data(), was.data(), was.size() * sizeof(float)) == 0);

    // On and off again: bit-exact once the glide is over.
    Stereo s = sine(1000.0, 48000.0, 4096, 0.5f);
    d.setDrive(200);
    run(d, s);
    d.setDrive(0);
    s = sine(1000.0, 48000.0, 4096, 0.5f);
    const Stereo dry = s;
    run(d, s);
    for (size_t i = GLIDE_SAMPLES; i < s.l.size(); ++i) CHECK(s.l[i] == dry.l[i] && s.r[i] == dry.r[i]);
}

static void test_extremes() {
    for (const float rate : {44100.0f, 48000.0f}) {
        DeskDrive d;
        d.reset(rate);
        const float bad[] = {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(),
                             3e38f, -3e38f, 1e-42f, 1.0f, -1.0f, 0.0f};
        for (const int drive : {255, 1, 255, 0, 255, -7, 999}) {
            d.setDrive(drive);
            float l[256], r[256];
            for (int i = 0; i < 256; ++i) l[i] = r[i] = bad[i % 8];
            d.process(l, r, 256);
            // The first GLIDE_SAMPLES after 00 still hold the dry input.
            if (drive > 0)
                for (int i = 0; i < 256; ++i)
                    CHECK(std::isfinite(l[i]) && (i < GLIDE_SAMPLES || std::fabs(l[i]) < 4.0f));
        }
        // The filters recover, and a full-scale square stays bounded.
        d.setDrive(255);
        Stereo s = sine(1000.0, rate, static_cast<int>(rate) * 4, 0.25f);
        run(d, s);
        for (const float v : s.l) CHECK(std::isfinite(v) && std::fabs(v) < 4.0f);
        const double level = rms(s.l, s.l.size() - static_cast<size_t>(rate));
        CHECK(level > 0.14 && level < 0.22);
    }
}

// The reference sine keeps its level within 1 dB at every DRIVE, and the block size changes nothing.
static void test_level_and_blocks() {
    for (const float rate : {44100.0f, 48000.0f}) {
        const Stereo dry = sine(1000.0, rate, 16384, DeskDrive::LEVEL_REFERENCE);
        for (int drive = 1; drive <= 255; ++drive) {
            DeskDrive d;
            d.reset(rate);
            d.setDrive(drive);
            Stereo s = dry;
            run(d, s);
            CHECK(std::fabs(20.0 * std::log10(rms(s.l, 8192) / rms(dry.l, 8192))) < 1.0);
        }
        DeskDrive a, b;
        a.reset(rate);
        b.reset(rate);
        a.setDrive(100);
        b.setDrive(100);
        Stereo one = dry, two = dry;
        run(a, one, 256);
        run(b, two, 7);
        CHECK(one.l == two.l && one.r == two.r);
    }
}

// ─── The report ──────────────────────────────────────────────────────────────────────────────────

static void report_level() {
    std::puts("level change, 1 kHz sine, 48000 Hz (dB RMS, out - in)");
    std::puts("  drive   -36 dBFS   -24 dBFS   -12 dBFS    -6 dBFS     0 dBFS");
    for (const int drive : {1, 32, 64, 128, 192, 255}) {
        std::printf("  %5d", drive);
        for (const float db : {-36.0f, -24.0f, -12.0f, -6.0f, 0.0f}) {
            Stereo s = sine(1000.0, 48000.0, 48000, std::pow(10.0f, db / 20.0f));
            const Stereo dry = s;
            DeskDrive d;
            d.reset(48000.0f);
            d.setDrive(drive);
            run(d, s);
            std::printf("  %+9.2f", 20.0 * std::log10(rms(s.l, 24000) / rms(dry.l, 24000)));
        }
        std::puts("");
    }
}

// The amplitude at `hz` over one second: whole cycles, so the bins do not leak into each other.
static double amplitude(const std::vector<float>& v, size_t from, int hz, int rate) {
    double re = 0.0, im = 0.0;
    for (int i = 0; i < rate; ++i) {
        const double p = 2.0 * PI * static_cast<double>(static_cast<long long>(hz) * i % rate) / rate;
        re += v[from + static_cast<size_t>(i)] * std::cos(p);
        im += v[from + static_cast<size_t>(i)] * std::sin(p);
    }
    return 2.0 * std::sqrt(re * re + im * im) / rate;
}

static void report_aliasing() {
    std::puts("aliasing at drive 255, -12 dBFS sine");
    for (const int rate : {44100, 48000}) {
        for (const int hz : {5001, 9001, 13001}) {
            Stereo s = sine(hz, rate, 2 * rate, 0.25f);
            DeskDrive d;
            d.reset(static_cast<float>(rate));
            d.setDrive(255);
            run(d, s);
            const size_t from = static_cast<size_t>(rate);
            double total = 0.0;
            for (int i = 0; i < rate; ++i) total += static_cast<double>(s.l[from + i]) * s.l[from + i];
            total /= rate;
            const double fundamental = amplitude(s.l, from, hz, rate);
            double harmonics = 0.0;
            for (int k = 1; k * hz < rate / 2; ++k) {
                const double a = amplitude(s.l, from, k * hz, rate);
                harmonics += 0.5 * a * a;
            }
            double worst = 0.0;
            int worstHz = 0;
            for (int k = 2; k <= 60; ++k) {
                if (k * hz < rate / 2) continue;
                int f = static_cast<int>(static_cast<long long>(k) * hz % rate);
                if (f > rate / 2) f = rate - f;
                bool harmonic = f == 0;
                for (int j = 1; j * hz < rate / 2; ++j) harmonic = harmonic || f == j * hz;
                if (harmonic) continue;
                const double a = amplitude(s.l, from, f, rate);
                if (a > worst) worst = a, worstHz = f;
            }
            std::printf("  %d Hz at %d Hz: all aliases %.1f dB, largest %.1f dB at %d Hz (re fundamental)\n",
                        hz, rate, 10.0 * std::log10(std::max(total - harmonics, 1e-30) / (0.5 * fundamental * fundamental)),
                        20.0 * std::log10(worst / fundamental), worstHz);
        }
    }
}

static void report_cpu() {
    constexpr int SECONDS = 10, RUNS = 9, RATE = 48000;
    for (const int drive : {0, 128, 255}) {
        std::vector<double> us;
        for (int k = 0; k < RUNS; ++k) {
            Stereo s = sine(997.0, RATE, SECONDS * RATE, 0.25f);
            DeskDrive d;
            d.reset(static_cast<float>(RATE));
            d.setDrive(drive);
            const auto a = std::chrono::steady_clock::now();
            run(d, s);
            const auto b = std::chrono::steady_clock::now();
            CHECK(std::isfinite(s.l.back()));
            us.push_back(std::chrono::duration<double, std::micro>(b - a).count() / SECONDS);
        }
        std::sort(us.begin(), us.end());
        std::printf("cpu drive %3d: %.0f us per stereo second at 48000 Hz (median, n=%d, %.0f..%.0f); "
                    "15 stages %.2f %% of one core\n",
                    drive, us[RUNS / 2], RUNS, us.front(), us.back(), 15.0 * us[RUNS / 2] / 1e4);
    }
}

int main(int argc, char** argv) {
    test_reference();
    std::puts("reference ok");
    test_off_is_bit_exact();
    std::puts("off bit exact ok");
    test_extremes();
    std::puts("extremes ok");
    test_level_and_blocks();
    std::puts("level and blocks ok");
    if (argc > 1 && std::strcmp(argv[1], "--report") == 0) {
        report_level();
        report_aliasing();
        report_cpu();
    }
    return 0;
}
