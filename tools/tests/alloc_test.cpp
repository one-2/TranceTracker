// alloc_test <old_project.ptp> — counts operator new / delete on the rendering thread while the
// engine renders a block at a time: with no extra bus, then with all six. ⚠️ malloc from C code is not
// counted.
#include <cstddef>
#include <new>
#include <vector>

#include "common.h"

namespace {
thread_local bool counting = false;
thread_local long allocations = 0, frees = 0;
void* take(std::size_t n) {
    if (counting) ++allocations;
    if (void* p = std::malloc(n ? n : 1)) return p;
    throw std::bad_alloc();
}
void give(void* p) {
    if (counting && p) ++frees;
    std::free(p);
}
}  // namespace

void* operator new(std::size_t n) { return take(n); }
void* operator new[](std::size_t n) { return take(n); }
void operator delete(void* p) noexcept { give(p); }
void operator delete[](void* p) noexcept { give(p); }
void operator delete(void* p, std::size_t) noexcept { give(p); }
void operator delete[](void* p, std::size_t) noexcept { give(p); }

using namespace songcore;

struct Count { long allocations, frees; };

// `during` runs after the first block and before the count: what a player sends while it plays.
static Count measure(const Project& p, void (*during)(AudioEngine&) = nullptr) {
    Rig rig;
    rig.load(p);
    rig.host.prepare_render(0, 0);
    const int64_t frames = rig.host.schedule_song_range(0, 0, nullptr);
    CHECK(frames > 0);
    float out[256 * 2];
    rig.engine->renderOffline(256, out, 48000);   // the first block settles lazy statics
    if (during) during(*rig.engine);
    allocations = frees = 0;
    counting = true;
    for (int64_t at = 256; at < frames + 48000; at += 256) rig.engine->renderOffline(256, out, 48000);
    counting = false;
    const Count c{allocations, frees};
    rig.host.finish_render();
    return c;
}

int main(int argc, char** argv) {
    CHECK(argc == 2);
    Project base;
    {
        Rig rig;
        base = rig.open(argv[1]);
    }
    Project full = base;
    for (int bus = BUS_EXTRA_FIRST; bus < BUS_COUNT; ++bus) {
        add_bus(full, bus, bus % 2 ? BUS_DELAY : BUS_REVERB);
        full.fxSlots[static_cast<size_t>(bus)].reverb.algo = bus == 2 ? 1 : 0;
    }
    for (int bus = BUS_EXTRA_FIRST; bus + 1 < BUS_COUNT; ++bus) CHECK(set_bus_send(full, bus, bus + 1, 0x60));
    for (Instrument& i : full.instruments) i.fxSends.fill(0x60);

    // And the types after DELAY, six at a time until each has had a turn.
    constexpr int FX_COUNT = BUS_TYPE_LAST - BUS_DELAY;
    std::vector<Project> turns;
    for (int first = 0; first < FX_COUNT; first += BUS_EXTRA_COUNT) {
        Project p = full;
        for (int k = 0; k < BUS_EXTRA_COUNT; ++k)
            add_bus(p, BUS_EXTRA_FIRST + k, BUS_DELAY + 1 + (first + k) % FX_COUNT);
        // A new bus comes with no sends: feed each again, in a chain.
        for (int bus = BUS_EXTRA_FIRST; bus + 1 < BUS_COUNT; ++bus) CHECK(set_bus_send(p, bus, bus + 1, 0x60));
        for (Instrument& i : p.instruments) i.fxSends.fill(0x60);
        turns.push_back(p);
    }

    const Count without = measure(base);
    const Count with    = measure(full);
    std::printf("no extra bus: %ld new, %ld delete\n", without.allocations, without.frees);
    std::printf("six extra buses: %ld new, %ld delete\n", with.allocations, with.frees);
    CHECK(with.allocations == without.allocations);
    CHECK(with.frees == without.frees);
    for (const Project& p : turns) {
        const Count c = measure(p);
        std::printf("new bus types: %ld new, %ld delete\n", c.allocations, c.frees);
        CHECK(c.allocations == without.allocations);
        CHECK(c.frees == without.frees);
    }

    // A strummed chord on POLY and HOOVER, against one note on each.
    Project notes = make_default_project();
    notes.instruments[0].instrumentType = InstrumentType::POLY;
    notes.instruments[1].instrumentType = InstrumentType::HOOVER;
    for (int t = 0; t < 2; ++t) {
        notes.tracks[static_cast<size_t>(t)].chainRefs = {t};
        notes.chains[static_cast<size_t>(t)].phraseRefs[0] = t;
        for (int row : {0, 4, 8}) {
            PhraseStep& step = notes.phrases[static_cast<size_t>(t)].steps[static_cast<size_t>(row)];
            step.note       = Note{0, 4};
            step.instrument = t;
        }
    }
    Project chords = notes;
    for (int t = 0; t < 2; ++t)
        for (int row : {0, 4, 8}) {
            PhraseStep& step = chords.phrases[static_cast<size_t>(t)].steps[static_cast<size_t>(row)];
            fx_slot_ref(step, 1) = FxSlot{FX_CHD, 0x60};
            fx_slot_ref(step, 2) = FxSlot{FX_ARC, 0x03};
        }
    const Count single = measure(notes);
    const Count chord  = measure(chords);
    std::printf("synth chords: %ld new, %ld delete (one note: %ld, %ld)\n", chord.allocations, chord.frees,
                single.allocations, single.frees);
    CHECK(chord.allocations == single.allocations);
    CHECK(chord.frees == single.frees);

    // Knob changes on steps (songcore/param_lock.h), then a knob turned by hand and all let go.
    Project locked = notes;
    for (int t = 0; t < 2; ++t)
        for (int row : {0, 4, 8}) {
            auto& locks = locked.phrases[static_cast<size_t>(t)].steps[static_cast<size_t>(row)].locks;
            const synth::va::Engine& e = synth::va::engine(va_engine_index(locked.instruments[static_cast<size_t>(t)].instrumentType));
            for (int i = 0; i < e.paramCount; ++i) locks[std::string(e.key()) + ":" + e.params[i].name] = 0x20 + row;
        }
    const Count changes = measure(locked, [](AudioEngine& e) {
        const uint8_t values[16] = {0x10, 0x20, 0x30};
        e.holdSynthParams(0, va_engine_index(InstrumentType::POLY), 7, values, 48000);
        e.clearSynthParams();
        e.holdSynthParams(1, va_engine_index(InstrumentType::HOOVER), 7, values, 48000);
    });
    std::printf("knob changes: %ld new, %ld delete\n", changes.allocations, changes.frees);
    CHECK(changes.allocations == single.allocations);
    CHECK(changes.frees == single.frees);

    // A new UNIT or PROG while the bus runs.
    auto bus = std::make_unique<FxBus>(BUS_MVERB, 48000.0f);
    BusFxCells cells = bus_fx_defaults(BUS_MVERB);
    bus->fx->setParams(cells);
    allocations = frees = 0;
    counting = true;
    for (int block = 0; block < 300; ++block) {
        cells[0] = (block / 20) % 3;
        cells[1] = (block / 7) % 100;
        bus->fx->setParams(cells);
        for (int i = 0; i < FxBus::BLOCK; ++i) bus->inL[i] = bus->inR[i] = (i & 16) ? 0.5f : -0.5f;
        bus->process(FxBus::BLOCK);
    }
    counting = false;
    std::printf("mverb program changes: %ld new, %ld delete\n", allocations, frees);
    CHECK(allocations == 0 && frees == 0);
    return 0;
}
