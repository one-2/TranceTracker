// bus_tests <old_project.ptp> — the send buses: loops, save and load, what reaches the output, and
// buses built and freed while audio runs.
#include <atomic>
#include <chrono>
#include <cmath>
#include <thread>

#include "common.h"
#include "songcore/effect_codes.h"
#include "songcore/render.h"
#include "ui/mixer_cell_layout.h"
#include "ui/platform_caps.h"

using namespace songcore;

static void test_loops(const Project& base) {
    Project p = base;
    add_bus(p, 2, BUS_REVERB);
    add_bus(p, 3, BUS_DELAY);
    add_bus(p, 4, BUS_REVERB);
    CHECK(!set_bus_send(p, 2, 2, 0x80));          // itself
    CHECK(!set_bus_send(p, 2, 7, 0x80));          // no bus there
    CHECK(set_bus_send(p, 2, 3, 0x80));
    CHECK(!set_bus_send(p, 3, 2, 0x40));          // back again
    CHECK(set_bus_send(p, 3, 4, 0x80));
    CHECK(!set_bus_send(p, 4, 2, 0x40));          // round three
    CHECK(p.fxSlots[4].send[2] == 0);
    p.delay.reverbSend = 0x40;                    // DEL → REV, the old field
    CHECK(!set_bus_send(p, BUS_REV, BUS_DEL, 0x40));
    p.delay.reverbSend = 0;
    CHECK(set_bus_send(p, BUS_REV, BUS_DEL, 0x40));
    CHECK(!set_bus_send(p, BUS_DEL, BUS_REV, 0x40));
    CHECK(set_bus_send(p, BUS_REV, BUS_DEL, 0));  // turning one off is never a loop

    // A mapped knob takes the same check: REV → DEL, then REV → 3 → DEL.
    const MidiMapping knob{1, static_cast<uint8_t>(MapDestId::DLY_SEND), 0, 0, 255};
    p.delay.reverbSend = 0;
    CHECK(set_bus_send(p, BUS_REV, BUS_DEL, 0x40));
    CHECK(!write_mapped(p, knob, 0x40));
    CHECK(p.delay.reverbSend == 0);
    CHECK(set_bus_send(p, BUS_REV, BUS_DEL, 0));
    CHECK(set_bus_send(p, BUS_REV, 2, 0x40));
    CHECK(set_bus_send(p, 2, BUS_DEL, 0x40));
    CHECK(!write_mapped(p, knob, 0x40));
    CHECK(p.delay.reverbSend == 0);
    CHECK(set_bus_send(p, BUS_REV, 2, 0));
    CHECK(write_mapped(p, knob, 0x40));
    CHECK(p.delay.reverbSend == 0x40);

    // Sources first, whatever their numbers.
    BusMatrix m{};
    m[6][3] = 1;
    m[3][BUS_REV] = 1;
    m[BUS_REV][BUS_DEL] = 1;
    const BusOrder order = bus_order(m);
    int pos[BUS_COUNT] = {};
    for (int i = 0; i < BUS_COUNT; ++i) pos[order[static_cast<size_t>(i)]] = i;
    CHECK(pos[6] < pos[3] && pos[3] < pos[BUS_REV] && pos[BUS_REV] < pos[BUS_DEL]);
    CHECK(bus_order(BusMatrix{}) == BUS_DEFAULT_ORDER);
}

static void test_round_trip(const Project& base) {
    Rig rig;
    rig.load(base);
    const std::string plain = serialize_project(rig.host.project());
    CHECK(plain.find("fxSlots") == std::string::npos);
    CHECK(plain.find("fxSends") == std::string::npos);
    CHECK(plain.find("\"version\":3") != std::string::npos);

    Project p = base;
    add_bus(p, 2, BUS_REVERB);
    add_bus(p, 5, BUS_DELAY);
    BusSlot& r = p.fxSlots[2];
    r.reverb.algo = 1; r.reverb.size = 0x11; r.reverb.decay = 0x22; r.reverb.damp = 0x33;
    r.reverb.pre = 0x44; r.reverb.width = 0x55; r.reverb.mod = 0x66;
    r.inputEq = 3; r.mute = true; r.preset = "HALL";
    BusSlot& d = p.fxSlots[5];
    d.delay.pong = true; d.delay.sync = true; d.delay.time = 4; d.delay.feedback = 0x70;
    d.delay.tone = 0x80; d.delay.wobble = 0x10;
    CHECK(set_bus_send(p, 5, 2, 0x99));
    CHECK(set_bus_send(p, BUS_REV, 5, 0x12));
    p.instruments[0].fxSends = {0x10, 0, 0, 0x40, 0, 0};

    rig.load(p);
    const Project& back = rig.host.project();
    for (size_t i = 0; i < p.fxSlots.size(); ++i) CHECK(back.fxSlots[i] == p.fxSlots[i]);
    CHECK(back.instruments[0].fxSends == p.instruments[0].fxSends);
    CHECK(serialize_project(back) == serialize_project(p));

    remove_bus(p, 2);   // a hole: bus 6 (index 5) stays where it is
    CHECK(p.fxSlots[2] == BusSlot{});
    CHECK(p.fxSlots[5].type == BUS_DELAY && p.fxSlots[5].send[2] == 0);
    CHECK(p.instruments[0].fxSends[0] == 0 && p.instruments[0].fxSends[3] == 0x40);
}

// A type from a newer build: it keeps its slot, its sends and its own keys, and `+` passes it by.
static void test_unknown_type(const Project& base) {
    Project p = base;
    p.fxSlots[2].type          = 99;
    p.fxSlots[2].send[BUS_DEL] = 0x40;
    std::string saved = serialize_project(p);
    const size_t at = saved.find("\"type\":99");
    CHECK(at != std::string::npos);
    saved.insert(at, "\"futureKnob\":7,");
    Rig rig;
    CHECK(rig.host.push_project(saved));
    const Project& back = rig.host.project();
    CHECK(!bus_exists(back, 2));
    CHECK(pt::ui::mixer_add_column(back) == 3);
    CHECK(back.fxSlots[2].send[BUS_DEL] == 0x40);
    const std::string again = serialize_project(back);
    CHECK(again.find("\"type\":99") != std::string::npos);
    CHECK(again.find("\"futureKnob\":7") != std::string::npos);
}

// A hand-edited file: 3 ↔ 4 is a loop, 3 → DEL is not part of it.
static void test_load_loop(const Project& base) {
    Project p = base;
    add_bus(p, 2, BUS_REVERB);
    add_bus(p, 3, BUS_DELAY);
    p.fxSlots[2].send[3]       = 0x80;
    p.fxSlots[3].send[2]       = 0x40;
    p.fxSlots[2].send[BUS_DEL] = 0x20;
    Rig rig;
    rig.load(p);
    const Project& back = rig.host.project();
    CHECK(back.fxSlots[2].send[3] == 0 && back.fxSlots[3].send[2] == 0);
    CHECK(back.fxSlots[2].send[BUS_DEL] == 0x20);
    CHECK(back.delay.reverbSend == base.delay.reverbSend);
}

static void test_output(const Project& base) {
    Rig rig;
    const std::string dry = rig.render(base);
    CHECK(audible(dry));
    CHECK(rig.render(base) == dry);   // the comparison below means something

    for (const int type : {BUS_REVERB, BUS_DELAY}) {
        Project p = base;
        add_bus(p, 2, type);
        CHECK(rig.render(p) == dry);               // a bus nothing feeds is silent
        p.instruments[0].fxSends[0] = 0xC0;
        const std::string wet = rig.render(p);
        CHECK(wet != dry);
        CHECK(audible(rig.render(p, 11)));          // its stem
        CHECK(rig.render(p, 1) == rig.render(base, 1));   // a track stem has no returns
        p.fxSlots[2].mute = true;
        CHECK(rig.render(p) != wet);
    }

    // Bus to bus, a higher number feeding a lower one.
    Project p = base;
    add_bus(p, 6, BUS_DELAY);
    add_bus(p, 3, BUS_REVERB);
    p.instruments[0].fxSends[6 - BUS_EXTRA_FIRST] = 0xC0;
    p.fxSlots[6].wet = 0;                          // bus 7 is heard only through what it feeds
    const std::string silentReturn = rig.render(p);
    CHECK(set_bus_send(p, 6, 3, 0xC0));
    CHECK(rig.render(p) != silentReturn);
    CHECK(audible(rig.render(p, 11 + 3 - BUS_EXTRA_FIRST)));

    // Into REV from an extra bus changes REV's stem.
    const std::string revStem = rig.render(p, 9);
    CHECK(set_bus_send(p, 3, BUS_REV, 0xC0));
    CHECK(rig.render(p, 9) != revStem);

    CHECK(rig.render(base) == dry);                // every bus gone again
}

// SN3 on a step feeds bus 3 with no instrument send; the stems plan lists it.
static void test_note_send(const Project& base) {
    Rig rig;
    Project p = base;
    add_bus(p, 2, BUS_REVERB);
    const size_t before = stems_plan(p).size();
    const std::string dry = rig.render(p);
    for (auto& phrase : p.phrases)
        for (auto& step : phrase.steps)
            if (step_has_note(step)) step.fx[2] = FxSlot{FX_SN3, 0xC0, false};
    CHECK(rig.render(p) != dry);
    CHECK(audible(rig.render(p, 11)));
    const std::vector<StemPass> passes = stems_plan(p);
    CHECK(passes.size() == before + 1);
    CHECK(passes.back().stemsMode == 11 && passes.back().suffix == "_bus3");
}

// Bursts of noise through one bus effect on its own; every sample out must be finite. Returns what
// came out, so two settings can be compared.
static std::vector<float> run_fx(int type, const BusFxCells& cells, float sampleRate, int blocks = 200) {
    auto bus = std::make_unique<FxBus>(type, sampleRate);
    CHECK(bus->fx != nullptr);
    bus->fx->setParams(cells);
    std::vector<float> out;
    out.reserve(static_cast<size_t>(blocks) * FxBus::BLOCK * 2);
    uint32_t noise = 1;
    for (int block = 0; block < blocks; ++block) {
        const bool loud = (block / 25) % 2 == 0;
        for (int i = 0; i < FxBus::BLOCK; ++i) {
            noise = noise * 1664525u + 1013904223u;
            const float x = static_cast<float>(static_cast<int32_t>(noise)) / 2147483648.0f;
            bus->inL[i] = x * (loud ? 1.0f : 0.02f);
            bus->inR[i] = bus->inL[i] * 0.5f;
        }
        bus->process(FxBus::BLOCK);
        for (int i = 0; i < FxBus::BLOCK; ++i) {
            for (const float v : {bus->wetL[i], bus->wetR[i]}) {
                CHECK(std::isfinite(v) && std::fabs(v) < 64.0f);
                out.push_back(v);
            }
        }
    }
    return out;
}

// Every type after DELAY: finite at every cell's ends, every cell heard, silent input gives silence.
static void test_fx_cells() {
    for (const BusFxType& t : BUS_FX_TYPES) {
        for (const float sampleRate : {44100.0f, 48000.0f, 192000.0f}) {
            // Every combination of each cell's two ends.
            for (int ends = 0; ends < (1 << t.params); ++ends) {
                BusFxCells cells = bus_fx_defaults(t.type);
                for (int i = 0; i < t.params; ++i)
                    cells[static_cast<size_t>(i)] = (ends >> i) & 1 ? t.param[i].count - 1 : 0;
                run_fx(t.type, cells, sampleRate);
            }
        }
        for (int i = 0; i < t.params; ++i) {
            BusFxCells low = bus_fx_defaults(t.type), high = low;
            low[static_cast<size_t>(i)]  = 0;
            high[static_cast<size_t>(i)] = t.param[i].count - 1;
            if (t.type == BUS_MVERB && i == BUS_MVERB_DEFEAT) low[0] = high[0] = 0;   // only I has the button
            if (run_fx(t.type, low, 48000.0f) == run_fx(t.type, high, 48000.0f)) {
                std::fprintf(stderr, "%s cell %s changes nothing\n", t.name, t.param[i].label);
                CHECK(false);
            }
        }
        auto bus = std::make_unique<FxBus>(t.type, 48000.0f);
        bus->fx->setParams(bus_fx_defaults(t.type));
        // Longer than the longest quiet span of a type.
        for (int block = 0; block < 15 * 48000 / FxBus::BLOCK; ++block) bus->process(FxBus::BLOCK);
        CHECK(bus->fx->sleep.asleep);
        for (int i = 0; i < FxBus::BLOCK; ++i) CHECK(bus->wetL[i] == 0.0f && bus->wetR[i] == 0.0f);
    }
}

// A 300 Hz sine into a bus on its own, from phase 0; the left wet.
static std::vector<float> run_sine(FxBus& bus, float sampleRate, int blocks, float level) {
    std::vector<float> out;
    out.reserve(static_cast<size_t>(blocks) * FxBus::BLOCK);
    for (int block = 0; block < blocks; ++block) {
        for (int i = 0; i < FxBus::BLOCK; ++i) {
            const int n = block * FxBus::BLOCK + i;
            bus.inL[i] = bus.inR[i] =
                level * std::sin(BusFx::TWO_PI * 300.0f * static_cast<float>(n) / sampleRate);
        }
        bus.process(FxBus::BLOCK);
        out.insert(out.end(), bus.wetL, bus.wetL + FxBus::BLOCK);
    }
    return out;
}

// A slept bus wakes on its input. COMP then plays a hit as a new bus does: no reduction is left over.
static void test_wake() {
    for (const BusFxType& t : BUS_FX_TYPES) {
        auto bus = std::make_unique<FxBus>(t.type, 48000.0f);
        bus->fx->setParams(bus_fx_defaults(t.type));
        run_sine(*bus, 48000.0f, 15 * 48000 / FxBus::BLOCK, 0.0f);   // longer than the longest span
        CHECK(bus->fx->sleep.asleep);
        bool heard = false;
        for (const float v : run_sine(*bus, 48000.0f, 200, 0.5f)) heard = heard || v != 0.0f;
        CHECK(heard && !bus->fx->sleep.asleep);
    }

    for (const int release : {bus_fx_defaults(BUS_COMP)[3], 0xFF}) {
        BusFxCells cells = bus_fx_defaults(BUS_COMP);
        cells[3] = release;
        auto used  = std::make_unique<FxBus>(BUS_COMP, 48000.0f);
        auto fresh = std::make_unique<FxBus>(BUS_COMP, 48000.0f);
        used->fx->setParams(cells);
        fresh->fx->setParams(cells);
        run_sine(*used, 48000.0f, 200, 0.5f);
        run_sine(*used, 48000.0f, 15 * 48000 / FxBus::BLOCK, 0.0f);   // longer than the longest span
        CHECK(used->fx->sleep.asleep);
        const std::vector<float> again = run_sine(*used, 48000.0f, 50, 0.5f);
        const std::vector<float> first = run_sine(*fresh, 48000.0f, 50, 0.5f);
        for (size_t i = 0; i < first.size(); ++i) CHECK(std::fabs(again[i] - first[i]) < 0.01f);
    }
}

// MAN FF and DPTH FF reach 40 ms at every rate. A ramp in seconds goes in, so a sample out says how
// long ago it went in. RATE FF is 10 Hz: the sweep's top is at 50 ms.
static void test_flanger_reach() {
    for (const float sampleRate : {48000.0f, 192000.0f}) {
        BusFxCells cells = bus_fx_defaults(BUS_FLANGER);
        cells[0] = 0xFF; cells[1] = 0xFF; cells[2] = 0x80; cells[3] = 0xFF;
        auto bus = std::make_unique<FxBus>(BUS_FLANGER, sampleRate);
        bus->fx->setParams(cells);
        const int top = static_cast<int>(sampleRate) / 20 - 1;
        float out = -1.0f;
        for (int block = 0; block * FxBus::BLOCK <= top; ++block) {
            for (int i = 0; i < FxBus::BLOCK; ++i)
                bus->inL[i] = bus->inR[i] = static_cast<float>(block * FxBus::BLOCK + i) / sampleRate;
            bus->process(FxBus::BLOCK);
            if (top / FxBus::BLOCK == block) out = bus->wetL[top % FxBus::BLOCK];
        }
        CHECK(std::fabs(static_cast<float>(top) / sampleRate - out - 0.040f) < 0.001f);
    }
}

// The same 300 Hz sine sounds as loud from every effect at every rate, within 2 dB.
static void test_rates_sound_alike() {
    for (const BusFxType& t : BUS_FX_TYPES) {
        double reference = 0.0;
        for (const float sampleRate : {48000.0f, 44100.0f, 192000.0f}) {
            auto bus = std::make_unique<FxBus>(t.type, sampleRate);
            bus->fx->setParams(bus_fx_defaults(t.type));
            const std::vector<float> out =
                run_sine(*bus, sampleRate, static_cast<int>(2.0f * sampleRate) / FxBus::BLOCK, 0.25f);
            double sum = 0.0;   // the second half, once it has settled
            for (size_t i = out.size() / 2; i < out.size(); ++i) sum += static_cast<double>(out[i]) * out[i];
            const double rms = std::sqrt(sum / static_cast<double>(out.size() - out.size() / 2));
            CHECK(rms > 0.0);
            if (reference == 0.0) reference = rms;
            const double db = 20.0 * std::log10(rms / reference);
            if (std::fabs(db) > 2.0) {
                std::fprintf(stderr, "%s at %.0f Hz is %+.2f dB from 48000 Hz\n", t.name,
                             static_cast<double>(sampleRate), db);
                CHECK(false);
            }
        }
    }
}

// BBD: the echo comes at TIME, and FDBK FF repeats die, at TIME 00 and TONE FF too, where the line
// gains most.
static void test_bbd() {
    CHECK(bus_bbd_time_text(0) == "80MS" && bus_bbd_time_text(bus_fx_defaults(BUS_BBD)[0]) == "359MS" &&
          bus_bbd_time_text(0xFF) == "2.00S");
    for (const float sampleRate : {44100.0f, 48000.0f}) {
        for (const int time : {0x00, 0x60, 0x77}) {
            BusFxCells cells = bus_fx_defaults(BUS_BBD);
            cells[0] = time; cells[1] = 0x00; cells[2] = 0xFF;
            auto bus = std::make_unique<FxBus>(BUS_BBD, sampleRate);
            bus->fx->setParams(cells);
            int   loudestAt = 0;
            float loudest   = 0.0f;
            for (int block = 0; block * FxBus::BLOCK < static_cast<int>(sampleRate); ++block) {
                for (int i = 0; i < FxBus::BLOCK; ++i) bus->inL[i] = bus->inR[i] = block == 0 && i == 0 ? 1.0f : 0.0f;
                bus->process(FxBus::BLOCK);
                for (int i = 0; i < FxBus::BLOCK; ++i)
                    if (std::fabs(bus->wetL[i]) > loudest) {
                        loudest   = std::fabs(bus->wetL[i]);
                        loudestAt = block * FxBus::BLOCK + i;
                    }
            }
            const float ms = 1000.0f * static_cast<float>(loudestAt) / sampleRate;
            CHECK(loudest > 0.01f && std::fabs(ms - bus_bbd_ms(time)) < 0.5f + 0.01f * bus_bbd_ms(time));
        }
        for (const int time : {0x00, 0x40, 0x77}) {
            BusFxCells cells = bus_fx_defaults(BUS_BBD);
            cells[0] = time; cells[1] = 0xFF; cells[2] = 0xFF;
            auto bus = std::make_unique<FxBus>(BUS_BBD, sampleRate);
            bus->fx->setParams(cells);
            float peak = 0.0f, late = 0.0f;
            const int blocks = static_cast<int>(12.0f * sampleRate) / FxBus::BLOCK;
            for (int block = 0; block < blocks; ++block) {
                for (int i = 0; i < FxBus::BLOCK; ++i)   // one second at full scale, then nothing
                    bus->inL[i] = bus->inR[i] = block * FxBus::BLOCK < static_cast<int>(sampleRate) ? 1.0f : 0.0f;
                bus->process(FxBus::BLOCK);
                for (int i = 0; i < FxBus::BLOCK; ++i) {
                    CHECK(std::isfinite(bus->wetL[i]));
                    peak = std::fmax(peak, std::fabs(bus->wetL[i]));
                    if (block > blocks * 3 / 4) late = std::fmax(late, std::fabs(bus->wetL[i]));
                }
            }
            CHECK(peak < 4.0f && late < 0.01f);
        }
    }
}

// MVERB: every program of every unit sounds (DEFEAT alone does not), on its own and through the bus.
static void test_mverb() {
    MverbMachine machine;
    for (int unit = 0; unit < MverbMachine::UNITS; ++unit) {
        // I's ROM has one more: the program DEFEAT runs.
        CHECK(MverbMachine::programs(unit) == bus_mverb_programs(unit) + (bus_mverb_has_defeat(unit) ? 1 : 0));
        for (int index = 0; index < MverbMachine::programs(unit); ++index) {
            machine.select(unit, index);
            uint32_t noise = 1;
            bool     heard = false;
            for (int i = 0; i < 40000; ++i) {
                noise = noise * 1664525u + 1013904223u;
                int16_t l = 0, r = 0;
                machine.tick(static_cast<int16_t>(static_cast<int>(noise >> 20) - 2048), l, r);
                heard = heard || l != 0 || r != 0;
            }
            const std::string name = unit == 0 && index == BUS_MVERB_DEFEAT_PROGRAM ? std::string("DEFEAT")
                                                                                    : bus_mverb_name(unit, index);
            if (!heard && name != "DEFEAT" && name != "Defeat") {
                std::fprintf(stderr, "MVERB unit %d program %d (%s) is silent\n", unit, index, name.c_str());
                CHECK(false);
            }
        }
        // Every program through the bus at 48 kHz.
        for (int index = 0; index < bus_mverb_programs(unit); ++index) {
            BusFxCells cells = bus_fx_defaults(BUS_MVERB);
            cells[0] = unit;
            cells[1] = index;
            bool heard = false;
            for (const float v : run_fx(BUS_MVERB, cells, 48000.0f, 48000 / FxBus::BLOCK))
                heard = heard || v != 0.0f;
            const std::string name = bus_mverb_name(unit, index);
            if (!heard && name != "DEFEAT" && name != "Defeat") {
                std::fprintf(stderr, "MVERB unit %d program %d (%s) is silent on the bus\n", unit, index,
                             name.c_str());
                CHECK(false);
            }
        }
        // Some at the other rates too, and twice. 20 runs on an LFO on II.
        for (const int index : {0, 20, 49, 55, 63, 68, 99}) {
            if (index >= bus_mverb_programs(unit)) continue;
            for (const float sampleRate : {44100.0f, 48000.0f, 192000.0f}) {
                BusFxCells cells = bus_fx_defaults(BUS_MVERB);
                cells[0] = unit;
                cells[1] = index;
                // 1.5 s: longer than the programs' 0.7 s of memory, at every rate.
                const int blocks = static_cast<int>(sampleRate * 1.5f) / FxBus::BLOCK;
                const std::vector<float> out = run_fx(BUS_MVERB, cells, sampleRate, blocks);
                bool heard = false;
                for (const float v : out) heard = heard || v != 0.0f;
                const std::string name = bus_mverb_name(unit, index);
                if (!heard && name != "DEFEAT" && name != "Defeat") {
                    std::fprintf(stderr, "MVERB unit %d program %d (%s) is silent at %.0f Hz\n", unit, index,
                                 name.c_str(), static_cast<double>(sampleRate));
                    CHECK(false);
                }
                CHECK(run_fx(BUS_MVERB, cells, sampleRate, blocks) == out);   // a render repeats
            }
        }
    }
}

// DEFEAT: no reverb on I, whatever PROG says. A song that stored I's program 64 loads with it on.
static void test_mverb_defeat(const Project& base) {
    for (int unit = 0; unit < 2; ++unit) {
        BusFxCells cells = bus_fx_defaults(BUS_MVERB);
        cells[0] = unit;
        cells[BUS_MVERB_DEFEAT] = 1;
        bool heard = false;
        for (const float v : run_fx(BUS_MVERB, cells, 48000.0f, 48000 / FxBus::BLOCK)) heard = heard || v != 0.0f;
        CHECK(heard == (unit != 0));   // II has no button: the cell says nothing there
    }
    Project p = base;
    add_bus(p, 2, BUS_MVERB);
    p.fxSlots[2].fx[0] = 0;
    p.fxSlots[2].fx[BUS_MVERB_PROG] = 63;   // what an old song stored
    const Project old = parse_project(json::parse(serialize_project(p)));
    CHECK(old.fxSlots[2].fx[BUS_MVERB_DEFEAT] == 1);
    CHECK(old.fxSlots[2].fx[BUS_MVERB_PROG] == bus_fx_defaults(BUS_MVERB)[BUS_MVERB_PROG]);
    const std::string saved = serialize_project(old);
    CHECK(serialize_project(parse_project(json::parse(saved))) == saved);
    p.fxSlots[2].fx[BUS_MVERB_PROG] = 62;
    CHECK(parse_project(json::parse(serialize_project(p))).fxSlots[2].fx[BUS_MVERB_DEFEAT] == 0);
}

// Every type after DELAY in a song: it sounds, it has a stem, and its cells come back from the file.
static void test_fx_types(const Project& base) {
    Rig rig;
    const std::string dry = rig.render(base);
    for (const BusFxType& t : BUS_FX_TYPES) {
        Project p = base;
        add_bus(p, 2, t.type);
        CHECK(bus_exists(p, 2));
        const std::string untouched = serialize_project(p);
        for (int i = 0; i < t.params; ++i)   // a cell at its default is not written
            CHECK(untouched.find(std::string("\"") + t.param[i].key + "\"") == std::string::npos);
        CHECK(rig.render(p) == dry);
        p.instruments[0].fxSends[0] = 0xC0;
        CHECK(rig.render(p) != dry);
        CHECK(audible(rig.render(p, 11)));
        CHECK(rig.render(p, 1) == rig.render(base, 1));

        for (int i = 0; i < t.params; ++i) p.fxSlots[2].fx[static_cast<size_t>(i)] = t.param[i].count - 1;
        // The last program of I and of FEX is DEFEAT, which is silent.
        if (t.type == BUS_MVERB) p.fxSlots[2].fx[BUS_MVERB_PROG] = 20;
        rig.load(p);
        CHECK(rig.host.project().fxSlots[2] == p.fxSlots[2]);
        CHECK(serialize_project(rig.host.project()) == serialize_project(p));

        const std::string wet = rig.render(p);
        p.fxSlots[2].mute = true;
        CHECK(rig.render(p) != wet);
    }
    CHECK(rig.render(base) == dry);
}

// What a note into a synced delay on bus 3 sounds like, with a clock at `clockBpm` leading (0 = none).
static std::vector<float> synced_echo(const Project& p, int clockBpm) {
    Rig rig;
    rig.load(p);
    if (clockBpm > 0) rig.host.set_clock_tempo(clockBpm);
    rig.host.preview_note(0, p.phrases[0].steps[0].note, 4800);
    std::vector<float> out(3 * AudioEngine::SAMPLE_RATE * 2);
    rig.engine->renderOffline(3 * AudioEngine::SAMPLE_RATE, out.data(), AudioEngine::SAMPLE_RATE);
    return out;
}

// A leading clock's tempo moves the delays of buses 3..8, as it moves DEL.
static void test_clock_tempo(const Project& base) {
    Project p = base;
    add_bus(p, 2, BUS_DELAY);
    p.fxSlots[2].delay.sync = true;
    p.fxSlots[2].delay.time = 4;
    p.instruments[0].reverbSend = p.instruments[0].delaySend = 0;
    p.instruments[0].fxSends[0] = 0xC0;
    Project slow = p;
    p.tempo    = 128;
    slow.tempo = 60;
    const std::vector<float> followed = synced_echo(p, 60);
    CHECK(followed == synced_echo(slow, 0));
    CHECK(followed != synced_echo(p, 0));
}

// The CPU budget: buses in number order while they fit; the project keeps the others.
static void test_budget(const Project& base) {
    Project p = base;
    add_bus(p, 2, BUS_REVERB);
    add_bus(p, 3, BUS_CHORUS);
    add_bus(p, 4, BUS_FILTER);
    p.instruments[0].fxSends = {0xC0, 0xC0, 0xC0, 0, 0, 0};
    const int budget = bus_cost(BUS_REVERB) + bus_cost(BUS_FILTER);
    CHECK(bus_cost(BUS_CHORUS) > bus_cost(BUS_FILTER));
    CHECK(bus_runs(p, BUS_REV, 0) && bus_runs(p, BUS_DEL, 0));
    CHECK(bus_runs(p, 2, budget) && !bus_runs(p, 3, budget) && bus_runs(p, 4, budget));
    CHECK(!bus_runs(p, 2, 0) && !bus_runs(p, 5, BUS_BUDGET_NONE));
    CHECK(bus_budget_used(p, budget) == budget);
    CHECK(pt::ui::platform_bus_budget() >= BUS_EXTRA_COUNT * bus_cost(BUS_REVERB));   // this is a desktop
    for (int type = BUS_REVERB; type <= BUS_TYPE_LAST; ++type) CHECK(bus_cost(type) > 0);

    Rig rig;
    const std::string all = rig.render(p);
    Project fitting = p;
    remove_bus(fitting, 3);
    const std::string without = rig.render(fitting);
    CHECK(all != without);

    rig.engine->setBusBudget(budget);
    rig.load(p);
    CHECK(rig.engine->hasFxBus(2) && !rig.engine->hasFxBus(3) && rig.engine->hasFxBus(4));   // bus 4 is left out
    CHECK(serialize_project(rig.host.project()) == serialize_project(p));                   // and nothing is lost

    // An export writes it all the same, and leaves the live engine as it was.
    CHECK(rig.render(p) == all);
    CHECK(audible(rig.render(p, 11 + 3 - BUS_EXTRA_FIRST)));
    CHECK(rig.engine->busBudget() == budget && !rig.engine->hasFxBus(3));

    rig.host.set_bus_budget(BUS_BUDGET_NONE);
    CHECK(rig.engine->busBudget() == BUS_BUDGET_NONE);
    CHECK(rig.render(p) == all);
}

// Buses freed and built under a running audio thread; CI runs this under AddressSanitizer too.
// Bus 3+k holds type (pass + k) % the number of types (empty among them), so every call but a few of the first pass frees or builds one.
// A voice sends into all six and they feed each other. Each swap follows the start of a new block,
// so the audio thread holds the old pointer: a free without the block wait is then a use-after-free.
static void test_swap_while_running(const Project& base) {
    Project p = base;
    for (auto& instrument : p.instruments) instrument.fxSends.fill(0x80);
    Rig rig;
    rig.load(p);
    const Note note = p.phrases[0].steps[0].note;
    CHECK(note_is_pitch(note));

    std::atomic<bool> stop{false};
    std::atomic<int>  blocks{0};
    std::thread audio([&] {
        float out[256 * 2];
        while (!stop.load()) {
            rig.engine->processLiveBlock(out, 256, 2, 48000.0f);
            blocks.fetch_add(1);
        }
    });
    BusCells cells;
    cells.delay.time = 0x20;
    cells.fx         = {1, 0x80, 0x80, 0x80, 0x80};   // a setting every type passes sound at
    bool heard[BUS_EXTRA_COUNT] = {};
    for (int i = 0; i < 300; ++i) {
        const int pass = i / BUS_EXTRA_COUNT, k = i % BUS_EXTRA_COUNT;
        rig.host.preview_note(i % 3, note, 0);

        // A chain through the extra buses into REV, turned round every other pass.
        BusMatrix m{};
        for (int bus = BUS_EXTRA_FIRST; bus + 1 < BUS_COUNT; ++bus) {
            if (pass % 2 == 0) m[static_cast<size_t>(bus)][static_cast<size_t>(bus + 1)] = 0x80;
            else               m[static_cast<size_t>(bus + 1)][static_cast<size_t>(bus)] = 0x80;
        }
        m[pass % 2 == 0 ? BUS_COUNT - 1 : BUS_EXTRA_FIRST][BUS_REV] = 0x80;
        rig.engine->setBusRouting(m);

        // Four blocks with this routing and these buses, then swap one at the start of the next.
        const int from = blocks.load();
        while (blocks.load() < from + 4) std::this_thread::yield();
        float peaks[BUS_EXTRA_COUNT * 2];
        rig.engine->getFxBusPeaks(peaks);
        for (int e = 0; e < BUS_EXTRA_COUNT; ++e)
            if (peaks[e * 2] > 0.0f || peaks[e * 2 + 1] > 0.0f) heard[e] = true;

        rig.engine->setFxBus(BUS_EXTRA_FIRST + k, (pass + k) % (BUS_TYPE_LAST + 1), cells, 120.0f);
    }
    stop.store(true);
    audio.join();
    for (const bool h : heard) CHECK(h);   // audio did go through every bus
}

// Holds the audio thread inside a block, after it has taken the block's bus pointers.
struct BlockGate : AudioEngine::LiveInputSource {
    std::atomic<bool> hold{true}, inside{false};
    void drainLiveInput(int64_t, const AudioEngine::LiveClock&) override {
        inside.store(true);
        while (hold.load()) std::this_thread::yield();
    }
    void discardLiveInput() override {}
};

// Freeing a bus waits for the block that may hold it. No timing decides a correct run: the free cannot
// end while the gate is shut.
static void test_free_waits_for_block(const Project& base) {
    Project p = base;
    add_bus(p, 2, BUS_REVERB);
    BlockGate gate;
    Rig rig;
    rig.load(p);
    rig.engine->setLiveInput(&gate);
    std::thread audio([&] {
        float out[256 * 2];
        rig.engine->processLiveBlock(out, 256, 2, 48000.0f);
    });
    while (!gate.inside.load()) std::this_thread::yield();

    std::atomic<bool> freed{false};
    std::thread control([&] {
        rig.engine->setFxBus(2, BUS_EMPTY, BusCells{}, 120.0f);
        freed.store(true);
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(200));   // ample for a free that does not wait
    CHECK(!freed.load());
    gate.hold.store(false);
    control.join();
    audio.join();
    CHECK(freed.load() && !rig.engine->hasFxBus(2));
    rig.engine->setLiveInput(nullptr);
}

int main(int argc, char** argv) {
    CHECK(argc == 2);
    Project base;
    {
        Rig rig;
        base = rig.open(argv[1]);
    }
    test_loops(base);
    std::puts("loops ok");
    test_round_trip(base);
    std::puts("round trip ok");
    test_load_loop(base);
    std::puts("load loop ok");
    test_unknown_type(base);
    std::puts("unknown type ok");
    test_output(base);
    std::puts("output ok");
    test_note_send(base);
    std::puts("note send ok");
    test_fx_cells();
    std::puts("fx cells ok");
    test_wake();
    std::puts("wake ok");
    test_flanger_reach();
    std::puts("flanger reach ok");
    test_rates_sound_alike();
    std::puts("rates alike ok");
    test_bbd();
    std::puts("bbd ok");
    test_mverb();
    std::puts("mverb ok");
    test_mverb_defeat(base);
    test_fx_types(base);
    std::puts("fx types ok");
    test_clock_tempo(base);
    std::puts("clock tempo ok");
    test_budget(base);
    std::puts("budget ok");
    test_free_waits_for_block(base);
    std::puts("free waits ok");
    test_swap_while_running(base);
    std::puts("swap ok");
    return 0;
}
