// pt-bench: drives the real engine offline through processLiveBlock and times each block.
// 48 kHz, 256 frames: the deadline is 256 / 48000 = 5.333 ms. See README.md for the loads and parts.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#if defined(__linux__)
#include <sched.h>
#endif

#include "audio-engine.h"
#include "effects/modules/mverb-programs.h"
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

// One measured row: a project and how many of its tracks play.
struct Spec {
    std::string name;
    std::string baseline;              // the row to subtract to get one part's cost; empty for a load
    songcore::Project project;
    int    tracks    = TRACKS;         // tracks 0..tracks-1 play instruments 0..tracks-1
    unsigned chords  = 0;              // bit t: track t plays four-note chords
    double minVoices = 0.0;            // a run with fewer sounding voices is invalid
    double minRms    = 0.01;           // 0 = silence is right
    bool   needSends = false;          // REV and DEL must sound
    int    fxBuses   = 0;              // optional buses 2..2+fxBuses-1 must sound
    double warmup    = 0.0;            // at least this many seconds before the timing starts
};

struct Options {
    double seconds = 30.0, warmup = 2.0;
    int    runs = 5, cpu = -1;
    bool   paced = false;
};

struct Result {
    std::string load, baseline;
    bool   sane = false;
    size_t blocks = 0;
    int    runs = 0;
    double meanUs = 0, sdUs = 0, p99Us = 0, worstUs = 0, runMeanMinUs = 0, runMeanMaxUs = 0;
    double voicesMean = 0, rms = 0, sendPeak = 0, fxPeak = 0;
    bool   finite = true;
};

// A looped sampler track. The PCM is loaded from memory, so the path is never opened.
void set_sampler(songcore::Instrument& ins) {
    ins.sampleFilePath = std::string("bench");
    ins.loopMode       = "fwd";
}

void set_sampler_fx(songcore::Instrument& ins) {
    ins.filterType = "lp";
    ins.filterCut  = 0xA0;
    ins.filterRes  = 0x60;
    ins.drive      = 0x40;
    ins.modSlots[0].type    = songcore::ModType::LFO;
    ins.modSlots[0].dest    = songcore::ModDest::FILTER_CUTOFF;
    ins.modSlots[0].amount  = 0x60;
    ins.modSlots[0].lfoFreq = 0x60;
}

void set_fm(songcore::Instrument& ins) {
    using namespace songcore;
    ins.instrumentType = InstrumentType::FM;
    ins.fm.patch.algorithm = FM_ALG_DX7 + 4;   // DX7 algorithm 5: three carrier/modulator pairs
    ins.fm.patch.feedback  = 5;
    for (int op = 0; op < FM_OPS; ++op) {
        ins.fm.patch.op[op].out  = static_cast<uint8_t>(fm_dx7_out(op % 2 ? 99 : 80));
        ins.fm.patch.op[op].freq = (op / 2) << 23;   // ratios 1, 1.41, 2
    }
}

// The reverb and delay sends, the master EQ, OTT and the limiter.
void set_song_effects(songcore::Project& p) {
    p.reverbWet      = 0x80;
    p.reverb.decay   = 0xA0;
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
        songcore::EqBand& band = p.eqPresets[0].bands[b];
        band.type = eqType[b];
        band.freq = eqFreq[b];
        band.gain = 150;
    }
}

// An optional send bus, its cells at the type's defaults.
songcore::BusSlot& add_bus(songcore::Project& p, int bus, int type) {
    songcore::init_bus(p, bus, type);
    songcore::BusSlot& s = p.fxSlots[static_cast<size_t>(bus)];
    s.wet = 0xC0;
    return s;
}

// The gate: a song with six samplers (three with filter, drive and an LFO), ACID, POLY, reverb, delay,
// COMP on the first three samplers, CHORUS on POLY, master EQ, OTT and the limiter.
Spec standard_load() {
    using namespace songcore;
    Spec spec;
    spec.name = "standard";
    Project& p = spec.project = make_default_project();
    p.tempo = TEMPO;
    set_song_effects(p);
    add_bus(p, BUS_EXTRA_FIRST, BUS_COMP);
    add_bus(p, BUS_EXTRA_FIRST + 1, BUS_CHORUS);
    for (int t = 0; t < TRACKS; ++t) {
        Instrument& ins = p.instruments[t];
        ins.volume     = 0xA0;
        ins.reverbSend = 0x60;
        ins.delaySend  = 0x40;
        if (t < 6) set_sampler(ins);
        if (t < 3) {
            set_sampler_fx(ins);
            ins.fxSends[0] = 0x80;
        }
    }
    Instrument& acid = p.instruments[6];
    acid.instrumentType = InstrumentType::ACID;
    va_apply_preset(acid, synth::va::acid_engine(), 4);   // SQUELCH
    Instrument& poly = p.instruments[7];
    poly.instrumentType = InstrumentType::POLY;
    va_apply_preset(poly, synth::va::poly_engine(), 1);   // PAD
    poly.fxSends[1] = 0xC0;
    spec.minVoices = 7.5;
    spec.needSends = true;
    spec.fxBuses   = 2;
    return spec;
}

// Report only. Tracks 0-2 sampler, 3-5 FM (six operators), 6-7 MACRO, chords, an EQ per instrument and
// the Dragonfly reverb.
Spec heavy_load() {
    using namespace songcore;
    Spec spec;
    spec.name = "heavy";
    Project& p = spec.project = make_default_project();
    p.tempo = TEMPO;
    set_song_effects(p);
    p.reverb.algo = 2;
    for (int t = 0; t < TRACKS; ++t) {
        Instrument& ins = p.instruments[t];
        ins.volume     = 0xA0;
        ins.reverbSend = 0x60;
        ins.delaySend  = 0x40;
        ins.eqSlot     = 0;
        if (t < 3) {
            set_sampler(ins);
            set_sampler_fx(ins);
        } else if (t < 6) {
            set_fm(ins);
        } else {
            ins.instrumentType = InstrumentType::MACRO;
            ins.macroModel  = t == 6 ? 0 : 14;   // CSAW, SWRM
            ins.macroTimbre = 0x90;
            ins.macroColor  = 0x60;
        }
    }
    spec.chords    = 0xC7;             // the sampler and MACRO tracks
    spec.minVoices = 7.5;
    spec.needSends = true;
    return spec;
}

// ─── Parts: one new thing at a time ──────────────────────────────────────────────────────────────

constexpr double PART_WARMUP = 4.0;   // the unused REV and DEL are asleep after 2 s of silence

// An empty engine (`sampler` false) or one plain sampler voice with no sends and no master effect.
Spec base_part(const std::string& name, bool sampler) {
    Spec spec;
    spec.name    = name;
    spec.project = songcore::make_default_project();
    spec.project.tempo = TEMPO;
    spec.tracks  = sampler ? 1 : 0;
    spec.warmup  = PART_WARMUP;
    spec.minRms  = sampler ? 0.001 : 0.0;
    spec.minVoices = sampler ? 0.5 : 0.0;
    if (sampler) {
        spec.project.instruments[0].volume = 0xA0;
        set_sampler(spec.project.instruments[0]);
    }
    return spec;
}

// base-source plus one send bus that the voice feeds. `set` changes the bus's cells.
Spec bus_part(const std::string& name, int type, const std::function<void(songcore::BusSlot&)>& set) {
    Spec spec = base_part(name, true);
    spec.baseline = "base-source";
    set(add_bus(spec.project, songcore::BUS_EXTRA_FIRST, type));
    spec.project.instruments[0].fxSends[0] = 0xC0;
    spec.fxBuses = 1;
    return spec;
}

// `voices` voices of one virtual-analog engine at its default parameters, over an empty engine.
Spec synth_part(songcore::InstrumentType type, const synth::va::Engine& e, int voices) {
    Spec spec = base_part(std::string(e.name) + " x" + std::to_string(voices), false);
    spec.baseline  = "base-idle";
    spec.tracks    = voices;
    spec.minRms    = 0.001;
    spec.minVoices = voices - 0.5;
    for (int t = 0; t < voices; ++t) {
        songcore::Instrument& ins = spec.project.instruments[t];
        ins.volume         = 0xA0;
        ins.instrumentType = type;
        // HOOVER's default envelope falls to silence. Hold it, so the voice renders all the time.
        for (int i = 0; type == songcore::InstrumentType::HOOVER && i < e.paramCount; ++i)
            if (!std::strcmp(e.params[i].name, "L2") || !std::strcmp(e.params[i].name, "L3"))
                songcore::va_set(ins, e, i, 0xFF);
    }
    return spec;
}

// The program of `unit` that takes the longest per tick here: the fastest of 3 passes over one second
// of noise, for every program.
int dearest_mverb_program(int unit) {
    MverbMachine machine;
    int    dearest = 0;
    double most    = 0;
    for (int program = 0; program < MverbMachine::programs(unit); ++program) {
        double fastest = 0;
        for (int pass = 0; pass < 3; ++pass) {
            machine.select(unit, program);
            uint32_t noise = 1;
            int16_t  l = 0, r = 0;
            const auto a = std::chrono::steady_clock::now();
            for (int i = 0; i < static_cast<int>(MverbMachine::RATE); ++i) {
                noise = noise * 1664525u + 1013904223u;
                machine.tick(static_cast<int16_t>(static_cast<int>(noise >> 20) - 2048), l, r);
            }
            const auto b = std::chrono::steady_clock::now();
            const double us = std::chrono::duration<double, std::micro>(b - a).count();
            if (pass == 0 || us < fastest) fastest = us;
        }
        if (fastest > most) {
            most    = fastest;
            dearest = program;
        }
    }
    return dearest;
}

std::vector<Spec> part_specs() {
    using namespace songcore;
    std::vector<Spec> specs;
    specs.push_back(base_part("base-idle", false));
    specs.push_back(base_part("base-source", true));

    static const char* const ALGOS[] = {"DEFAULT", "HALL", "ROOM", "PLATE", "FOIL"};
    for (int algo = 0; algo < 5; ++algo)
        specs.push_back(bus_part(std::string("REVERB ") + ALGOS[algo], BUS_REVERB, [algo](BusSlot& s) {
            s.reverb.algo  = algo;
            s.reverb.decay = 0xA0;
        }));
    specs.push_back(bus_part("DELAY", BUS_DELAY, [](BusSlot& s) {
        s.delay.sync     = true;
        s.delay.time     = 2;
        s.delay.feedback = 0x80;
        s.delay.pong     = true;
        s.delay.wobble   = 0x40;
    }));
    for (int mode = 0; mode < 2; ++mode)
        specs.push_back(bus_part(mode ? "FILTER HP" : "FILTER LP", BUS_FILTER, [mode](BusSlot& s) {
            s.fx[0] = mode;
            s.fx[3] = 0x80;   // DRIV
        }));
    specs.push_back(bus_part("COMP", BUS_COMP, [](BusSlot&) {}));
    specs.push_back(bus_part("CHORUS I+II", BUS_CHORUS, [](BusSlot& s) { s.fx[0] = 2; }));
    specs.push_back(bus_part("FLANGER", BUS_FLANGER, [](BusSlot&) {}));
    specs.push_back(bus_part("PREAMP", BUS_PREAMP, [](BusSlot&) {}));
    specs.push_back(bus_part("BBD", BUS_BBD, [](BusSlot&) {}));
    specs.push_back(bus_part("BBD TIME 00", BUS_BBD, [](BusSlot& s) { s.fx[0] = 0; }));   // the fastest clock
    for (int unit = 0; unit < MverbMachine::UNITS; ++unit) {
        const int program = dearest_mverb_program(unit);
        const std::string name = std::string("MVERB ") + BUS_MVERB_UNITS[unit] + " " +
                                 std::to_string(bus_mverb_first(unit) + program) + " " +
                                 bus_mverb_name(unit, program);
        specs.push_back(bus_part(name, BUS_MVERB, [unit, program](BusSlot& s) {
            s.fx[0] = unit;
            s.fx[BUS_MVERB_PROG] = program;
        }));
    }

    const std::pair<InstrumentType, const synth::va::Engine*> engines[] = {
        {InstrumentType::ACID, &synth::va::acid_engine()},
        {InstrumentType::POLY, &synth::va::poly_engine()},
        {InstrumentType::MONO, &synth::va::mono_engine()},
        {InstrumentType::HOOVER, &synth::va::hoover_engine()},
    };
    for (const auto& [type, e] : engines)
        for (const int voices : {1, 8}) {
            specs.push_back(synth_part(type, *e, voices));
            if (!e->chords) continue;
            Spec chord = synth_part(type, *e, voices);
            chord.name += " chord";
            chord.chords = 0xFF;
            specs.push_back(chord);
        }
    return specs;
}

void trigger(AudioEngine& engine, const songcore::Project& project, const songcore::Routing& routing,
             bool* tableLoaded, unsigned chords, int track, int64_t frame, int count) {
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
    if (chords >> track & 1) {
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

Result run_spec(const Spec& spec, const Options& opt) {
    Result r;
    r.load     = spec.name;
    r.baseline = spec.baseline;
    r.runs     = opt.runs;

    // A one-second band-limited saw: the sampler tracks' PCM.
    std::vector<float> pcm(RATE);
    for (int i = 0; i < RATE; ++i) {
        double v = 0;
        for (int h = 1; h <= 20; ++h) v += std::sin(2.0 * 3.14159265358979 * 131.0 * h * i / RATE) / h;
        pcm[i] = static_cast<float>(v * 0.3);
    }

    const int warm     = static_cast<int>(std::max(opt.warmup, spec.warmup) * RATE / FRAMES);
    const int measured = std::max(1, static_cast<int>(opt.seconds * RATE / FRAMES));
    std::vector<double> times;
    times.reserve(static_cast<size_t>(measured) * opt.runs);
    double voices = 0, energy = 0;
    float  busPeak[songcore::BUS_EXTRA_COUNT] = {};

    for (int run = 0; run < opt.runs; ++run) {
        const songcore::Project& project = spec.project;
        const songcore::Routing routing;
        auto engine = std::make_unique<AudioEngine>();
        for (int t = 0; t < TRACKS; ++t)
            if (project.instruments[t].sampleFilePath) engine->loadSample(t, pcm.data(), RATE);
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
            for (int t = 0; t < spec.tracks; ++t) {
                if (next[t] < start + FRAMES) {
                    trigger(*engine, project, routing, tableLoaded, spec.chords, t, next[t], count[t]++);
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
            float fx[songcore::BUS_EXTRA_COUNT * 2] = {};
            engine->getFxBusPeaks(fx);
            for (int k = 0; k < spec.fxBuses; ++k) busPeak[k] = std::max(busPeak[k], fx[k * 2]);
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

    // A budget met by an engine that plays nothing is not a result.
    r.sane = r.finite && (spec.minRms == 0.0 || r.rms > spec.minRms) && r.voicesMean >= spec.minVoices &&
             (!spec.needSends || r.sendPeak > 0.001);
    for (int k = 0; k < spec.fxBuses; ++k) {
        r.sane   = r.sane && busPeak[k] > 0.001f;
        r.fxPeak = std::max<double>(r.fxPeak, busPeak[k]);
    }
    return r;
}

std::string json_text(const std::string& in) {
    std::string out;
    for (const char c : in) {
        if (c == '"' || c == '\\') out += '\\';
        if (static_cast<unsigned char>(c) >= 0x20) out += c;
    }
    return out;
}

void write_json(std::FILE* f, const std::vector<Result>& results, const Options& opt) {
    std::fprintf(f, "{\"rate\":%d,\"frames\":%d,\"deadline_us\":%.3f,\"paced\":%s,\"cpu\":%d,\"loads\":[",
                 RATE, FRAMES, DEADLINE_US, opt.paced ? "true" : "false", opt.cpu);
    for (size_t i = 0; i < results.size(); ++i) {
        const Result& r = results[i];
        std::fprintf(f,
                     "%s\n{\"load\":\"%s\",\"baseline\":\"%s\",\"runs\":%d,\"n\":%zu,\"mean_us\":%.3f,\"sd_us\":%.3f,"
                     "\"p99_us\":%.3f,\"worst_us\":%.3f,\"run_mean_min_us\":%.3f,\"run_mean_max_us\":%.3f,"
                     "\"voices_mean\":%.3f,\"rms\":%.5f,\"send_peak\":%.5f,\"fx_peak\":%.5f,\"sane\":%s}",
                     i ? "," : "", json_text(r.load).c_str(), r.baseline.c_str(), r.runs, r.blocks, r.meanUs, r.sdUs, r.p99Us, r.worstUs,
                     r.runMeanMinUs, r.runMeanMaxUs, r.voicesMean, r.rms, r.sendPeak, r.fxPeak,
                     r.sane ? "true" : "false");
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
            std::fprintf(stderr, "usage: pt-bench [--load standard|heavy|parts|report|all] [--seconds S] [--runs N] "
                                 "[--warmup S] [--paced] [--cpu N] [--smoke] [--json FILE]\n");
            return 64;
        }
    }
    if (load != "all" && load != "standard" && load != "heavy" && load != "parts" && load != "report") {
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
    // `report` = everything that cannot fail a CI run.
    if (load == "all" || load == "standard") results.push_back(run_spec(standard_load(), opt));
    if (load == "all" || load == "report" || load == "heavy") results.push_back(run_spec(heavy_load(), opt));
    if (load == "all" || load == "report" || load == "parts")
        for (const Spec& spec : part_specs()) results.push_back(run_spec(spec, opt));

    bool ok = true;
    for (const Result& r : results) {
        const auto pct = [](double us) { return 100.0 * us / DEADLINE_US; };
        std::printf("%-24s n=%zu runs=%d  mean %.1f us (%.2f%%, sd %.1f, run means %.1f-%.1f)  "
                    "p99 %.1f us (%.2f%%)  worst %.1f us (%.2f%%)  voices %.2f  rms %.4f  %s\n",
                    r.load.c_str(), r.blocks, r.runs, r.meanUs, pct(r.meanUs), r.sdUs, r.runMeanMinUs,
                    r.runMeanMaxUs, r.p99Us, pct(r.p99Us), r.worstUs, pct(r.worstUs), r.voicesMean, r.rms,
                    r.sane ? "ok" : "INVALID (silent, non-finite or too few voices)");
        std::fflush(stdout);
        ok = ok && r.sane;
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
