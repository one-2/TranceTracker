// pt-bench: drives the real engine offline through processLiveBlock and times each block.
// 48 kHz, 256 frames: the deadline is 256 / 48000 = 5.333 ms. See README.md for the loads.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#if defined(__linux__)
#include <sched.h>
#endif

#include "audio-engine.h"
#include "songcore/engine_setup.h"
#include "songcore/voice_derive.h"

#if defined(__ANDROID__)
// The NDK has no static liblog. The engine's log lines go to stderr here; only errors are kept.
#include <android/log.h>
#include <cstdarg>
extern "C" int __android_log_print(int prio, const char* tag, const char* fmt, ...) {
    if (prio < ANDROID_LOG_ERROR) return 0;
    va_list args;
    va_start(args, fmt);
    std::fprintf(stderr, "[%s] ", tag);
    std::vfprintf(stderr, fmt, args);
    std::fputc('\n', stderr);
    va_end(args);
    return 0;
}
#endif

namespace {

constexpr int RATE     = 48000;
constexpr int FRAMES   = 256;
constexpr int TRACKS   = 8;
constexpr int TEMPO    = 128;
constexpr int STEP     = RATE * 60 / TEMPO / 4;   // one 16th note, in frames
constexpr int HOLD     = STEP * 4;                // each track retriggers every 4 steps
constexpr double DEADLINE_US = 1e6 * FRAMES / RATE;

enum class Load { STANDARD, HEAVY };

struct Options {
    double seconds = 30.0, warmup = 2.0;
    int    runs = 5, cpu = -1;
    bool   paced = false;
};

struct Result {
    std::string load;
    size_t blocks = 0;
    int    runs = 0;
    double meanUs = 0, sdUs = 0, p99Us = 0, worstUs = 0, runMeanMinUs = 0, runMeanMaxUs = 0;
    double voicesMean = 0, rms = 0, sendPeak = 0;
    bool   finite = true;
};

// Tracks 0-2 sampler, 3-5 FM (six operators), 6-7 MACRO. Sends, master EQ, OTT and limiter are on.
songcore::Project make_project(Load load) {
    using namespace songcore;
    Project p = make_default_project();
    p.tempo = TEMPO;

    p.reverbWet      = 0x80;
    p.reverb.decay   = 0xA0;
    p.reverb.algo    = load == Load::HEAVY ? 2 : 0;
    p.delayWet       = 0x80;
    p.delay.sync     = true;
    p.delay.time     = 2;      // 1/4 note
    p.delay.feedback = 0x80;
    p.delay.reverbSend = 0x40;
    p.masterEqSlot   = 0;
    p.masterBusFx    = 0;      // OTT
    p.ottDepth       = 0x80;
    p.limiterPreGain = 0x40;

    const int eqType[3] = {1, 3, 4};   // low shelf, bell, high shelf
    const int eqFreq[3] = {0x40, 0x80, 0xC0};
    for (int b = 0; b < 3; ++b) {
        EqBand& band = p.eqPresets[0].bands[b];
        band.type = eqType[b];
        band.freq = eqFreq[b];
        band.gain = 150;
    }

    for (int t = 0; t < TRACKS; ++t) {
        Instrument& ins = p.instruments[t];
        ins.volume     = 0xA0;
        ins.reverbSend = 0x60;
        ins.delaySend  = 0x40;
        if (load == Load::HEAVY) ins.eqSlot = 0;
        if (t < 3) {
            ins.sampleFilePath = std::string("bench");   // never opened: the PCM is loaded from memory
            ins.loopMode   = "fwd";
            ins.filterType = "lp";
            ins.filterCut  = 0xA0;
            ins.filterRes  = 0x60;
            ins.drive      = 0x40;
            ins.modSlots[0].type    = ModType::LFO;
            ins.modSlots[0].dest    = ModDest::FILTER_CUTOFF;
            ins.modSlots[0].amount  = 0x60;
            ins.modSlots[0].lfoFreq = 0x60;
        } else if (t < 6) {
            ins.instrumentType = InstrumentType::FM;
            ins.fm.patch.algorithm = FM_ALG_DX7 + 4;   // DX7 algorithm 5: three carrier/modulator pairs
            ins.fm.patch.feedback  = 5;
            for (int op = 0; op < FM_OPS; ++op) {
                ins.fm.patch.op[op].out  = static_cast<uint8_t>(fm_dx7_out(op % 2 ? 99 : 80));
                ins.fm.patch.op[op].freq = (op / 2) << 23;   // ratios 1, 1.41, 2
            }
        } else {
            ins.instrumentType = InstrumentType::MACRO;
            ins.macroModel  = t == 6 ? 0 : 14;   // CSAW, SWRM
            ins.macroTimbre = 0x90;
            ins.macroColor  = 0x60;
        }
    }
    return p;
}

void trigger(AudioEngine& engine, const songcore::Project& project, const songcore::Routing& routing,
             bool* tableLoaded, Load load, int track, int64_t frame, int count) {
    using namespace songcore;
    static const int SCALE[8] = {0, 3, 5, 7, 10, 12, 15, 17};
    Event ev{};
    ev.frame      = frame;
    ev.track      = static_cast<uint8_t>(track);
    ev.instrument = static_cast<int16_t>(track);
    NoteOnPayload n{};
    n.note        = static_cast<uint8_t>(48 + SCALE[(track * 3 + count) % 8]);
    n.velocity    = 100;
    n.velGainBits = f32_bits((100.0f / 127.0f) * (100.0f / 127.0f));
    n.volGainBits = f32_bits(1.0f);
    n.panBits     = f32_bits(0.2f + 0.08f * static_cast<float>(track));
    n.start = n.slice = n.tableId = n.tableRow = -1;
    if (load == Load::HEAVY && (track < 3 || track >= 6)) {
        n.chordCount = 4;
        const int8_t chord[4] = {0, 4, 7, 11};
        for (int i = 0; i < 4; ++i) {
            n.chord[i]      = chord[i];
            n.strumOrder[i] = static_cast<uint8_t>(i);
        }
    }
    ev.noteOn = n;
    plan_note_on(engine, ev, project, routing, tableLoaded);
}

Result run_load(Load load, const Options& opt) {
    Result r;
    r.load = load == Load::HEAVY ? "heavy" : "standard";
    r.runs = opt.runs;

    // A one-second band-limited saw: the sampler tracks' PCM.
    std::vector<float> pcm(RATE);
    for (int i = 0; i < RATE; ++i) {
        double v = 0;
        for (int h = 1; h <= 20; ++h) v += std::sin(2.0 * 3.14159265358979 * 131.0 * h * i / RATE) / h;
        pcm[i] = static_cast<float>(v * 0.3);
    }

    const int warm     = static_cast<int>(opt.warmup * RATE / FRAMES);
    const int measured = std::max(1, static_cast<int>(opt.seconds * RATE / FRAMES));
    std::vector<double> times;
    times.reserve(static_cast<size_t>(measured) * opt.runs);
    double voices = 0, energy = 0;

    for (int run = 0; run < opt.runs; ++run) {
        const songcore::Project project = make_project(load);
        const songcore::Routing routing;
        auto engine = std::make_unique<AudioEngine>();
        for (int t = 0; t < 3; ++t) engine->loadSample(t, pcm.data(), RATE);
        songcore::push_live_params(*engine, project, routing);
        bool tableLoaded[songcore::POOL_TABLES] = {false};

        int64_t next[TRACKS];
        int     count[TRACKS] = {0};
        for (int t = 0; t < TRACKS; ++t) next[t] = t * (STEP / 2);

        float  out[FRAMES * 2];
        double runSum = 0;
        auto   due = std::chrono::steady_clock::now();
        for (int block = 0; block < warm + measured; ++block) {
            const int64_t start = engine->getCurrentFrame();
            // Scheduling is the sequencer thread's work, so it is outside the timed region.
            for (int t = 0; t < TRACKS; ++t) {
                if (next[t] < start + FRAMES) {
                    trigger(*engine, project, routing, tableLoaded, load, t, next[t], count[t]++);
                    next[t] += HOLD;
                }
            }
            if (opt.paced) {
                // Sleep between blocks as a device does, so the CPU governor sees a real duty cycle.
                std::this_thread::sleep_until(due);
                due += std::chrono::microseconds(static_cast<int64_t>(DEADLINE_US));
            }
            const auto a = std::chrono::steady_clock::now();
            engine->processLiveBlock(out, FRAMES, 2, static_cast<float>(RATE));
            const auto b = std::chrono::steady_clock::now();
            if (block < warm) continue;

            const double us = std::chrono::duration<double, std::micro>(b - a).count();
            times.push_back(us);
            runSum += us;
            voices += engine->getActiveVoiceCount();
            for (int i = 0; i < FRAMES * 2; ++i) {
                if (!std::isfinite(out[i])) r.finite = false;
                else energy += static_cast<double>(out[i]) * out[i];
            }
            float peaks[4] = {0, 0, 0, 0};
            engine->getSendPeaks(peaks);
            r.sendPeak = std::max<double>(r.sendPeak, std::max(peaks[0], peaks[2]));
        }
        const double runMean = runSum / measured;
        if (run == 0 || runMean < r.runMeanMinUs) r.runMeanMinUs = runMean;
        if (run == 0 || runMean > r.runMeanMaxUs) r.runMeanMaxUs = runMean;
    }

    r.blocks = times.size();
    for (double t : times) r.meanUs += t;
    r.meanUs /= static_cast<double>(r.blocks);
    for (double t : times) r.sdUs += (t - r.meanUs) * (t - r.meanUs);
    r.sdUs = std::sqrt(r.sdUs / static_cast<double>(r.blocks));
    std::sort(times.begin(), times.end());
    r.p99Us      = times[static_cast<size_t>(0.99 * static_cast<double>(r.blocks - 1))];
    r.worstUs    = times.back();
    r.voicesMean = voices / static_cast<double>(r.blocks);
    r.rms        = std::sqrt(energy / (static_cast<double>(r.blocks) * FRAMES * 2));
    return r;
}

// A budget met by an engine that plays nothing is not a result.
bool sane(const Result& r) {
    return r.finite && r.rms > 0.01 && r.voicesMean > 7.5 && r.sendPeak > 0.001;
}

void write_json(std::FILE* f, const std::vector<Result>& results, const Options& opt) {
    std::fprintf(f, "{\"rate\":%d,\"frames\":%d,\"deadline_us\":%.3f,\"paced\":%s,\"cpu\":%d,\"loads\":[",
                 RATE, FRAMES, DEADLINE_US, opt.paced ? "true" : "false", opt.cpu);
    for (size_t i = 0; i < results.size(); ++i) {
        const Result& r = results[i];
        std::fprintf(f,
                     "%s\n{\"load\":\"%s\",\"runs\":%d,\"n\":%zu,\"mean_us\":%.3f,\"sd_us\":%.3f,"
                     "\"p99_us\":%.3f,\"worst_us\":%.3f,\"run_mean_min_us\":%.3f,\"run_mean_max_us\":%.3f,"
                     "\"voices_mean\":%.3f,\"rms\":%.5f,\"send_peak\":%.5f,\"sane\":%s}",
                     i ? "," : "", r.load.c_str(), r.runs, r.blocks, r.meanUs, r.sdUs, r.p99Us, r.worstUs,
                     r.runMeanMinUs, r.runMeanMaxUs, r.voicesMean, r.rms, r.sendPeak,
                     sane(r) ? "true" : "false");
    }
    std::fprintf(f, "\n]}\n");
}

}  // namespace

int main(int argc, char** argv) {
    Options     opt;
    std::string load = "all", json;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        const auto value = [&]() -> const char* {
            if (i + 1 >= argc) {
                std::fprintf(stderr, "%s needs a value\n", a.c_str());
                std::exit(64);
            }
            return argv[++i];
        };
        if (a == "--load") load = value();
        else if (a == "--seconds") opt.seconds = std::atof(value());
        else if (a == "--runs") opt.runs = std::max(1, std::atoi(value()));
        else if (a == "--warmup") opt.warmup = std::atof(value());
        else if (a == "--cpu") opt.cpu = std::atoi(value());
        else if (a == "--paced") opt.paced = true;
        else if (a == "--json") json = value();
        else if (a == "--smoke") { opt.seconds = 4; opt.runs = 1; opt.warmup = 1; load = "standard"; }
        else {
            std::fprintf(stderr, "usage: pt-bench [--load standard|heavy|all] [--seconds S] [--runs N] "
                                 "[--warmup S] [--paced] [--cpu N] [--smoke] [--json FILE]\n");
            return 64;
        }
    }
    if (load != "all" && load != "standard" && load != "heavy") {
        std::fprintf(stderr, "unknown load: %s\n", load.c_str());
        return 64;
    }
    if (opt.cpu >= 0) {
#if defined(__linux__)
        cpu_set_t set;
        CPU_ZERO(&set);
        CPU_SET(opt.cpu, &set);
        if (sched_setaffinity(0, sizeof set, &set) != 0) {
            std::fprintf(stderr, "cannot pin to cpu %d\n", opt.cpu);
            return 1;
        }
#else
        std::fprintf(stderr, "--cpu is Linux and Android only\n");
        return 64;
#endif
    }

    std::vector<Result> results;
    if (load == "all" || load == "standard") results.push_back(run_load(Load::STANDARD, opt));
    if (load == "all" || load == "heavy") results.push_back(run_load(Load::HEAVY, opt));

    bool ok = true;
    for (const Result& r : results) {
        const auto pct = [](double us) { return 100.0 * us / DEADLINE_US; };
        std::printf("%-8s n=%zu runs=%d  mean %.1f us (%.2f%%, sd %.1f, run means %.1f-%.1f)  "
                    "p99 %.1f us (%.2f%%)  worst %.1f us (%.2f%%)  voices %.2f  rms %.4f  %s\n",
                    r.load.c_str(), r.blocks, r.runs, r.meanUs, pct(r.meanUs), r.sdUs, r.runMeanMinUs,
                    r.runMeanMaxUs, r.p99Us, pct(r.p99Us), r.worstUs, pct(r.worstUs), r.voicesMean, r.rms,
                    sane(r) ? "ok" : "INVALID (silent, non-finite or too few voices)");
        ok = ok && sane(r);
    }
    if (!json.empty()) {
        std::FILE* f = std::fopen(json.c_str(), "w");
        if (!f) {
            std::fprintf(stderr, "cannot write %s\n", json.c_str());
            return 1;
        }
        write_json(f, results, opt);
        std::fclose(f);
    }
    return ok ? 0 : 2;
}
