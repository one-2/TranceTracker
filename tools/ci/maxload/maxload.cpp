// pt-maxload: the heaviest project this tree can write to a .ptp, played through the real sequencer and
// the live audio path, with every block timed against its deadline (48 kHz, 256 frames, 5.333 ms).
//
//   pt-maxload gen <variant> <out.ptp> <sample.wav> [sample path to store in the project]
//   pt-maxload run <project.ptp> [--seconds S] [--warmup S] [--paced] [--json FILE]
//   pt-maxload noop            does nothing: the memory baseline of the binary (and of qemu)
//
// variant: sampler | fm | macro | mixed. All have 8 tracks with chords, 8 buses, master EQ, OTT, DUST
// and the limiter. Not covered: SoundFont voices, MIDI, large samples (the sample is one second).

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
#include <sys/resource.h>
#endif

#include "songcore/effect_codes.h"
#include "songcore/host.h"
#include "songcore/project_ops.h"
#include "songcore/wav_writer.h"

namespace {

using namespace songcore;

constexpr int    RATE        = 48000;
constexpr int    FRAMES      = 256;
constexpr double DEADLINE_US = 1e6 * FRAMES / RATE;

bool write_sample(const std::string& path) {
    std::vector<float> pcm(RATE * 2);
    for (int i = 0; i < RATE; ++i) {
        double v = 0;
        for (int h = 1; h <= 20; ++h) v += std::sin(2.0 * 3.14159265358979 * 131.0 * h * i / RATE) / h;
        pcm[i * 2] = pcm[i * 2 + 1] = static_cast<float>(v * 0.3);
    }
    WavStreamWriter writer(path, RATE);
    if (!writer.is_open()) return false;
    writer.append_interleaved(pcm.data(), RATE);
    return writer.finish();
}

Project make_project(const std::string& variant, const std::string& samplePath) {
    Project p = make_default_project();
    new_project(p);
    p.name  = "MAXLOAD";
    p.tempo = 128;

    p.reverbWet        = 0x80;
    p.reverb.algo      = 2;
    p.reverb.decay     = 0xA0;
    p.delayWet         = 0x80;
    p.delay.sync       = true;
    p.delay.time       = 2;
    p.delay.feedback   = 0x80;
    p.delay.reverbSend = 0x40;
    p.masterEqSlot     = 0;
    p.masterBusFx      = 0;   // OTT
    p.ottDepth         = 0x80;
    p.dustDepth        = 0x60;
    p.limiterPreGain   = 0x40;

    const int eqType[3] = {1, 3, 4};
    const int eqFreq[3] = {0x40, 0x80, 0xC0};
    for (int b = 0; b < 3; ++b) {
        EqBand& band = p.eqPresets[0].bands[b];
        band.type = eqType[b];
        band.freq = eqFreq[b];
        band.gain = 150;
    }

    // Buses 3..8: five reverbs (algorithms 0-4) and a delay, each feeding the next.
    for (int bus = BUS_EXTRA_FIRST; bus < BUS_COUNT; ++bus) {
        BusSlot& s = p.fxSlots[static_cast<size_t>(bus)];
        s.type         = bus == BUS_COUNT - 1 ? BUS_DELAY : BUS_REVERB;
        s.wet          = 0x80;
        s.inputEq      = 0;
        s.reverb.algo  = (bus - BUS_EXTRA_FIRST) % 5;
        s.reverb.decay = 0xA0;
        s.delay.time   = 0x20;
    }
    for (int bus = BUS_EXTRA_FIRST; bus + 1 < BUS_COUNT; ++bus) set_bus_send(p, bus, bus + 1, 0x60);

    const int macroModels[8] = {14, 15, 24, 27, 30, 32, 44, 45};   // SWRM COMB HARM WTFM BLOW BELL CLOU PRTC
    for (int t = 0; t < POOL_TRACKS; ++t) {
        Instrument& ins = p.instruments[static_cast<size_t>(t)];
        ins.volume     = 0x60;
        ins.reverbSend = 0x60;
        ins.delaySend  = 0x40;
        ins.fxSends.fill(0x60);
        ins.eqSlot     = 0;
        ins.filterType = "lp";
        ins.filterCut  = 0xA0;
        ins.filterRes  = 0x60;
        ins.drive      = 0x40;
        for (ModSlot& m : ins.modSlots) {
            m.type    = ModType::LFO;
            m.dest    = ModDest::FILTER_CUTOFF;
            m.amount  = 0x20;
            m.lfoFreq = 0x60;
        }

        const bool fm    = variant == "fm" || (variant == "mixed" && t >= 3 && t < 6);
        const bool macro = variant == "macro" || (variant == "mixed" && t >= 6);
        if (fm) {
            ins.instrumentType     = InstrumentType::FM;
            ins.fm.patch.algorithm = FM_ALG_DX7 + 4;
            ins.fm.patch.feedback  = 5;
            for (int op = 0; op < FM_OPS; ++op) {
                ins.fm.patch.op[op].out  = static_cast<uint8_t>(fm_dx7_out(op % 2 ? 99 : 80));
                ins.fm.patch.op[op].freq = (op / 2) << 23;
            }
        } else if (macro) {
            ins.instrumentType = InstrumentType::MACRO;
            ins.macroModel     = macroModels[t];
            ins.macroTimbre    = 0x90;
            ins.macroColor     = 0x60;
        } else {
            ins.sampleFilePath = samplePath;
            ins.loopMode       = "fwd";
        }

        // A note with a four-note chord on every second step.
        Phrase& phrase = p.phrases[static_cast<size_t>(t)];
        for (int s = 0; s < PHRASE_ROWS; s += 2) {
            PhraseStep& step = phrase.steps[static_cast<size_t>(s)];
            step.note       = note_from_midi(48 + (t * 3 + s) % 17);
            step.instrument = t;
            step.fx[0].type  = FX_CHD;
            step.fx[0].value = 0x60;   // MAJOR 7
        }
        Chain& chain = p.chains[static_cast<size_t>(t)];
        for (int row = 0; row < CHAIN_ROWS; ++row) chain.phraseRefs[static_cast<size_t>(row)] = t;
        p.tracks[static_cast<size_t>(t)].chainRefs = {t, t, t, t};
    }
    return p;
}

int generate(int argc, char** argv) {
    if (argc < 5) {
        std::fprintf(stderr, "usage: pt-maxload gen <variant> <out.ptp> <sample.wav> [stored path]\n");
        return 64;
    }
    const std::string variant = argv[2], out = argv[3], sample = argv[4];
    if (variant != "sampler" && variant != "fm" && variant != "macro" && variant != "mixed") {
        std::fprintf(stderr, "unknown variant: %s\n", variant.c_str());
        return 64;
    }
    if (!write_sample(sample)) {
        std::fprintf(stderr, "cannot write %s\n", sample.c_str());
        return 1;
    }
    const std::string bytes = serialize_project(make_project(variant, argc > 5 ? argv[5] : sample));
    std::FILE* f = std::fopen(out.c_str(), "wb");
    if (!f) {
        std::fprintf(stderr, "cannot write %s\n", out.c_str());
        return 1;
    }
    const bool ok = std::fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size();
    return std::fclose(f) == 0 && ok ? 0 : 1;
}

int run(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: pt-maxload run <project.ptp> [--seconds S] [--warmup S] [--paced] [--json F]\n");
        return 64;
    }
    double      seconds = 30, warmup = 2;
    bool        paced = false;
    std::string json;
    for (int i = 3; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--paced") paced = true;
        else if (a == "--seconds" && i + 1 < argc) seconds = std::atof(argv[++i]);
        else if (a == "--warmup" && i + 1 < argc) warmup = std::atof(argv[++i]);
        else if (a == "--json" && i + 1 < argc) json = argv[++i];
        else {
            std::fprintf(stderr, "unknown argument: %s\n", a.c_str());
            return 64;
        }
    }

    auto         engine = std::make_unique<AudioEngine>();
    SongcoreHost host(engine.get(), RATE);
    if (!host.load_project_file(argv[2], "")) {
        std::fprintf(stderr, "cannot load %s\n", argv[2]);
        return 1;
    }
    host.play_song(0);

    const int warm     = static_cast<int>(warmup * RATE / FRAMES);
    const int measured = std::max(1, static_cast<int>(seconds * RATE / FRAMES));
    std::vector<double> times;
    times.reserve(static_cast<size_t>(measured));
    double voices = 0, energy = 0;
    bool   finite = true;
    int    over = 0, xruns = 0;
    float  out[FRAMES * 2];

    const auto period = std::chrono::nanoseconds(static_cast<int64_t>(DEADLINE_US * 1000));
    auto       due    = std::chrono::steady_clock::now();
    for (int block = 0; block < warm + measured; ++block) {
        if (block % 3 == 0) host.poll();   // the frame loop's work: ~16 ms of audio
        if (paced) std::this_thread::sleep_until(due);
        const auto a = std::chrono::steady_clock::now();
        engine->processLiveBlock(out, FRAMES, 2, static_cast<float>(RATE));
        const auto b = std::chrono::steady_clock::now();

        // Paced: a block is wanted one period after it is due. Later than that is an xrun, and the
        // schedule restarts from now, as a device does.
        bool xrun = false;
        if (paced) {
            xrun = b > due + period;
            due  = xrun ? b : due + period;
        }
        if (block < warm) continue;

        const double us = std::chrono::duration<double, std::micro>(b - a).count();
        times.push_back(us);
        if (us > DEADLINE_US) ++over;
        if (xrun) ++xruns;
        voices += engine->getActiveVoiceCount();
        for (int i = 0; i < FRAMES * 2; ++i) {
            if (!std::isfinite(out[i])) finite = false;
            else energy += static_cast<double>(out[i]) * out[i];
        }
    }
    host.stop();

    const size_t n = times.size();
    double mean = 0, sd = 0;
    for (double t : times) mean += t;
    mean /= static_cast<double>(n);
    for (double t : times) sd += (t - mean) * (t - mean);
    sd = std::sqrt(sd / static_cast<double>(n));
    std::sort(times.begin(), times.end());
    const double p99       = times[static_cast<size_t>(0.99 * static_cast<double>(n - 1))];
    const double worst     = times.back();
    const double voiceMean = voices / static_cast<double>(n);
    const double rms       = std::sqrt(energy / (static_cast<double>(n) * FRAMES * 2));
    const bool   sane      = finite && rms > 0.01 && voiceMean > 4.0;

    long rssKb = 0;
#if defined(__linux__)
    rusage usage{};
    if (getrusage(RUSAGE_SELF, &usage) == 0) rssKb = usage.ru_maxrss;
#endif

    char line[600];
    std::snprintf(line, sizeof line,
                  "{\"n\":%zu,\"paced\":%s,\"mean_us\":%.1f,\"sd_us\":%.1f,\"p99_us\":%.1f,"
                  "\"worst_us\":%.1f,\"deadline_us\":%.1f,\"over_deadline\":%d,\"xruns\":%d,"
                  "\"voices_mean\":%.2f,\"rms\":%.4f,\"maxrss_kb\":%ld,\"sane\":%s}",
                  n, paced ? "true" : "false", mean, sd, p99, worst, DEADLINE_US, over, xruns, voiceMean,
                  rms, rssKb, sane ? "true" : "false");
    std::puts(line);
    if (!json.empty()) {
        std::FILE* f = std::fopen(json.c_str(), "w");
        if (!f) {
            std::fprintf(stderr, "cannot write %s\n", json.c_str());
            return 1;
        }
        std::fprintf(f, "%s\n", line);
        std::fclose(f);
    }
    return sane ? 0 : 2;
}

}  // namespace

int main(int argc, char** argv) {
    const std::string mode = argc > 1 ? argv[1] : "";
    if (mode == "noop") return 0;
    if (mode == "gen") return generate(argc, argv);
    if (mode == "run") return run(argc, argv);
    std::fprintf(stderr, "usage: pt-maxload gen|run|noop ...\n");
    return 64;
}
