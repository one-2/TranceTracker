// pt-tabletop-load: a TABLETOP song on all eight tracks through the sequencer and the live audio path,
// with each block timed. Each TABLETOP feature can be on or off, to measure what it costs.
//
//   pt-tabletop-load <sounds dir> [--on LIST] [--box TYPE] [--seconds S] [--stop-after S]
//                    [--again S] [--playing N] [--out FILE] [--save FILE.ptp]
//
// LIST: all (the default), none, or names with commas: condition swing click drive patch strips inserts.
// The song itself (in all cases): BOOM, ACID, MONO, POLY, SUCKER, FM, MACRO and CRATE, chords where
// the synth plays them, every channel feeding REV, DEL and six AUX boxes.
// --box puts one box type (1..6) in every jack; else the jacks take the six types in turn.
// --playing N: only the first N tracks have notes; the other strips get silence.
// --stop-after stops the transport after S seconds: the tails ring on. --again starts it after S. --out takes the raw float blocks.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

#include "songcore/effect_codes.h"
#include "songcore/groove_bank.h"
#include "songcore/host.h"
#include "songcore/project_ops.h"
#include "tabletop/crate.h"

namespace {

using namespace songcore;

constexpr int RATE = 48000, FRAMES = 256;

const char* const FEATURES[] = {"condition", "swing", "click", "drive", "patch", "strips", "inserts"};
enum Feature { CONDITION, SWING, CLICK, DRIVE, PATCH, STRIPS, INSERTS, FEATURE_COUNT };
struct Load {
    bool on[FEATURE_COUNT] = {};
    int  box = 0;
    int  playing = 8;
};

const int AUX_TYPES[BUS_EXTRA_COUNT] = {BUS_FILTER, BUS_COMP, BUS_CHORUS, BUS_FLANGER, BUS_MVERB, BUS_BBD};

int box_type(const Load& load, int jack) { return load.box ? load.box : INSERT_COMP + jack % INSERT_TYPE_LAST; }

void va_preset(Instrument& ins, int engine, const char* name) {
    const synth::va::Engine& e = synth::va::engine(engine);
    for (int k = 0; k < e.presetCount; ++k)
        if (std::string(e.presets[k].name) == name)
            for (int i = 0; i < e.paramCount; ++i) va_set(ins, e, i, e.presets[k].value[i]);
}

Project make_project(const std::string& sounds, const Load& load) {
    Project p = make_default_project();
    new_project(p);
    p.name              = "TABLETOP LOAD";
    p.tempo             = 128;
    p.tabletop.present  = true;
    p.reverbWet         = 0x80;
    p.reverb.decay      = 0xA0;
    p.delayWet          = 0x80;
    for (int bus = BUS_EXTRA_FIRST; bus < BUS_COUNT; ++bus) {
        BusSlot& s = p.fxSlots[static_cast<size_t>(bus)];
        s.type     = AUX_TYPES[bus - BUS_EXTRA_FIRST];
        s.fx       = bus_fx_defaults(s.type);
        s.wet      = 0x60;
    }

    const InstrumentType types[8] = {InstrumentType::BOOM,   InstrumentType::ACID, InstrumentType::MONO,
                                     InstrumentType::POLY,   InstrumentType::HOOVER, InstrumentType::FM,
                                     InstrumentType::MACRO,  InstrumentType::SAMPLER};
    const int notes[8] = {36, 36, 48, 60, 48, 48, 48, 60};
    Groove* swing = nullptr;
    if (load.on[SWING]) {
        swing = &p.grooves[1];
        groove_apply_bank(*swing, 6);   // 16TH 75
    }
    for (int t = 0; t < 8; ++t) {
        Instrument& ins    = p.instruments[static_cast<size_t>(t)];
        ins.instrumentType = types[t];
        ins.volume         = 0x60;
        ins.reverbSend     = 0x40;
        ins.delaySend      = 0x30;
        ins.fxSends.fill(0x30);
        if (types[t] == InstrumentType::FM) {
            ins.fm.patch.algorithm = FM_ALG_DX7 + 4;
            ins.fm.patch.feedback  = 5;
            for (int op = 0; op < FM_OPS; ++op) {
                ins.fm.patch.op[op].out  = static_cast<uint8_t>(fm_dx7_out(op % 2 ? 99 : 80));
                ins.fm.patch.op[op].freq = (op / 2) << 23;
            }
        } else if (types[t] == InstrumentType::MACRO) {
            ins.macroModel = 14;   // SWRM
        } else if (types[t] == InstrumentType::SAMPLER) {
            const auto& kit = pt::tabletop::CRATE_KITS[load.on[PATCH] ? 1 : 0];
            ins.sampleFilePath = sounds + "/Samples/Factory/" + kit.file[6];   // a cymbal: the longest
            ins.loopMode       = "fwd";
        }
        if (load.on[PATCH] && types[t] == InstrumentType::POLY) va_preset(ins, 1, "SWEEP PAD");

        Phrase& phrase = p.phrases[static_cast<size_t>(t)];
        for (int s = 0; s < PHRASE_ROWS && t < load.playing; ++s) {
            PhraseStep& step = phrase.steps[static_cast<size_t>(s)];
            if (types[t] == InstrumentType::BOOM) {   // every drum on each beat, the hats between
                step.note       = note_from_midi(36);
                step.instrument = t;
                step.hits       = s % 4 == 0 ? (1 << synth::drums::VOICES) - 1 : 1 << synth::drums::CH;
                continue;
            }
            if (s % 2) continue;
            step.note       = note_from_midi(notes[t] + (s * 5) % 12);
            step.instrument = t;
            if (t >= 3) {
                step.fx[0].type  = FX_CHD;
                step.fx[0].value = 0x60;   // MAJOR 7
            }
        }
        if (swing) {
            PhraseStep& first = phrase.steps[0];
            first.fx.back()   = FxSlot{FX_GRV, 1, false};
        }
        Chain& chain = p.chains[static_cast<size_t>(t)];
        for (int row = 0; row < CHAIN_ROWS; ++row) chain.phraseRefs[static_cast<size_t>(row)] = t;
        p.tracks[static_cast<size_t>(t)].chainRefs = std::vector<int>(4, t);   // 2 minutes: short enough to render
    }

    // The jacks: the tracks, the returns, MIX.
    if (load.on[DRIVE]) {
        for (Track& t : p.tracks) t.drive = 0x60;
        for (BusSlot& s : p.fxSlots) s.drive = 0x60;
        p.masterDrive = 0x40;
    }
    if (load.on[STRIPS]) {
        for (int bus = 0; bus < BUS_COUNT; ++bus) {
            BusSlot& s = p.fxSlots[static_cast<size_t>(bus)];
            s.eqSlot   = 1;
            s.filter   = bus % 2 ? KNOB_MID + 0x30 : KNOB_MID - 0x30;
            s.pan      = KNOB_MID + 0x20;
            s.sendPost = true;
            if (bus > BUS_DEL) {
                s.send[BUS_REV] = 0x20;
                s.send[BUS_DEL] = 0x20;
            }
        }
        p.masterEqSlot = 2;
        p.masterFilter = KNOB_MID + 0x20;
        p.masterPan    = KNOB_MID - 0x20;
        for (int slot = 1; slot <= 2; ++slot) {
            EqPreset& eq = p.eqPresets[static_cast<size_t>(slot)];
            const int shape[3] = {EQ_LOW_SHELF, EQ_BELL, EQ_HIGH_SHELF};
            for (int b = 0; b < 3; ++b) eq.bands[static_cast<size_t>(b)] = EqBand{shape[b], 0x40 + b * 0x40, 150, 0x80};
        }
    }
    if (load.on[INSERTS]) {
        for (int t = 0; t < 8; ++t) p.tracks[static_cast<size_t>(t)].insert = insert_box(box_type(load, t));
        for (int bus = 0; bus < BUS_COUNT; ++bus)
            p.fxSlots[static_cast<size_t>(bus)].insert = insert_box(box_type(load, 8 + bus));
        p.masterInsert = insert_box(box_type(load, 8 + BUS_COUNT));
    }
    return p;
}

bool parse_features(const std::string& list, Load& load) {
    for (size_t at = 0; at <= list.size();) {
        const size_t comma = std::min(list.find(',', at), list.size());
        const std::string name = list.substr(at, comma - at);
        at = comma + 1;
        if (name == "none") continue;
        bool known = false;
        for (int f = 0; f < FEATURE_COUNT; ++f)
            if (name == "all" || name == FEATURES[f]) load.on[f] = known = true;
        if (!known) return false;
    }
    return true;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: pt-tabletop-load <sounds dir> [--on LIST] [--box N] [--seconds S]\n"
                             "       [--stop-after S] [--again S] [--playing N] [--out FILE] [--save FILE.ptp]\n");
        return 64;
    }
    const std::string sounds = argv[1];
    std::string       features = "all", out, save;
    double            seconds = 20, stopAfter = -1, again = -1;
    Load              load;
    for (int i = 2; i + 1 < argc; i += 2) {
        const std::string a = argv[i];
        if (a == "--on") features = argv[i + 1];
        else if (a == "--box") load.box = std::atoi(argv[i + 1]);
        else if (a == "--seconds") seconds = std::atof(argv[i + 1]);
        else if (a == "--again") again = std::atof(argv[i + 1]);
        else if (a == "--playing") load.playing = std::atoi(argv[i + 1]);
        else if (a == "--stop-after") stopAfter = std::atof(argv[i + 1]);
        else if (a == "--out") out = argv[i + 1];
        else if (a == "--save") save = argv[i + 1];
        else return 64;
    }
    if (!parse_features(features, load)) return 64;

    const Project project = make_project(sounds, load);
    const std::string path = save.empty() ? "/tmp/pt-tabletop-load." + std::to_string(::time(nullptr)) + "." +
                                                std::to_string(std::rand()) + ".ptp"
                                          : save;
    {
        const std::string bytes = serialize_project(project);
        std::FILE*        f     = std::fopen(path.c_str(), "wb");
        if (!f || std::fwrite(bytes.data(), 1, bytes.size(), f) != bytes.size() || std::fclose(f) != 0) return 1;
    }
    auto engine = std::make_unique<AudioEngine>();
    if (!engine->loadDrumBank(sounds + "/Samples/Factory/BOOM")) {
        std::fprintf(stderr, "no drum bank in %s\n", sounds.c_str());
        return 1;
    }
    SongcoreHost host(engine.get(), RATE);
    const bool loaded = host.load_project_file(path, "");
    if (save.empty()) std::remove(path.c_str());
    if (!loaded) return 1;
    if (load.on[CONDITION])
        for (int u = 0; u < synth::unit::UNITS; ++u)
            engine->setUnitCondition(u, synth::unit::pack(0x1234u + u, synth::unit::BUSTED, true));
    if (load.on[CLICK]) engine->setMetronome(true, 0.5f);
    host.play_song(0);

    std::FILE* raw = out.empty() ? nullptr : std::fopen(out.c_str(), "wb");
    const int  blocks = std::max(1, static_cast<int>(seconds * RATE / FRAMES));
    const int  warm = std::min(blocks / 4, 2 * RATE / FRAMES);
    const int  stopAt = stopAfter < 0 ? -1 : static_cast<int>(stopAfter * RATE / FRAMES);
    const int  againAt = again < 0 ? -1 : static_cast<int>(again * RATE / FRAMES);
    std::vector<double> times;
    double energy = 0, voices = 0;
    float  block[FRAMES * 2];
    for (int i = 0; i < blocks; ++i) {
        if (i == stopAt) host.stop();
        if (i == againAt) host.play_song(0);
        if (i % 3 == 0) host.poll();
        const auto a = std::chrono::steady_clock::now();
        engine->processLiveBlock(block, FRAMES, 2, static_cast<float>(RATE));
        const auto b = std::chrono::steady_clock::now();
        if (raw) std::fwrite(block, sizeof(float), FRAMES * 2, raw);
        for (const float s : block) energy += std::isfinite(s) ? static_cast<double>(s) * s : 0.0;
        if (i < warm) continue;
        times.push_back(std::chrono::duration<double, std::micro>(b - a).count());
        voices += engine->getActiveVoiceCount();
    }
    if (raw) std::fclose(raw);
    double mean = 0;
    for (const double t : times) mean += t;
    mean /= static_cast<double>(times.size());
    std::sort(times.begin(), times.end());
    std::printf("n=%zu mean_us=%.1f median_us=%.1f p99_us=%.1f voices=%.2f rms=%.4f\n", times.size(), mean,
                times[times.size() / 2], times[times.size() * 99 / 100], voices / static_cast<double>(times.size()),
                std::sqrt(energy / (static_cast<double>(blocks) * FRAMES * 2)));
    return 0;
}
