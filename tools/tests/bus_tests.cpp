// bus_tests <old_project.ptp> — the send buses: loops, save and load, what reaches the output, and
// buses built and freed while audio runs.
#include <atomic>
#include <thread>

#include "common.h"
#include "songcore/effect_codes.h"
#include "songcore/render.h"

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

// Buses freed and built under a running audio thread; CI runs this under AddressSanitizer too.
// Bus 3+k holds type (pass + k) % 3, so every call but a few of the first pass frees or builds one.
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

        rig.engine->setFxBus(BUS_EXTRA_FIRST + k, (pass + k) % 3, cells, 120.0f);
    }
    stop.store(true);
    audio.join();
    for (const bool h : heard) CHECK(h);   // audio did go through every bus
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
    test_output(base);
    std::puts("output ok");
    test_note_send(base);
    std::puts("note send ok");
    test_swap_while_running(base);
    std::puts("swap ok");
    return 0;
}
