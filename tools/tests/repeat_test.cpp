// repeat_test <song.ptp> — two exports of one song in one process are the same bytes, whatever effect
// is on it (#116).
#include "common.h"
#include "songcore/render.h"

using namespace songcore;

static int failures = 0;

// `p` is exported twice by one engine. `dry` is the export without the effect: an effect that changes
// nothing would compare equal and prove nothing.
static void twice(const char* name, const Project& p, const std::string& dry) {
    Rig rig;
    const std::string first  = rig.render(p);
    const std::string second = rig.render(p);
    const bool heard = first != dry;
    size_t differ = first.size() == second.size() ? 0 : 1;
    for (size_t i = 0; i < first.size() && i < second.size(); ++i) differ += first[i] != second[i];
    std::printf("%-14s %s  %zu of %zu bytes differ%s\n", name, differ == 0 && heard ? "ok  " : "FAIL",
                differ, first.size(), heard ? "" : "  (the effect is not heard)");
    if (differ != 0 || !heard) ++failures;
}

int main(int argc, char** argv) {
    CHECK(argc >= 2);
    Project base;
    {
        Rig rig;
        base = rig.open(argv[1]);
    }
    std::string dry;
    {
        Rig rig;
        dry = rig.render(base);
        CHECK(audible(dry));
    }

    Project p = base;
    p.masterBusFx = 1;
    p.dustDepth   = 0x80;
    twice("master DUST", p, dry);
    p = base;
    p.masterBusFx = 0;
    p.ottDepth    = 0x80;
    twice("master OTT", p, dry);

    const char* reverbs[] = {"REV 0", "REV 1", "REV 2", "REV 3", "REV 4"};
    for (int algo = 0; algo < 5; ++algo) {
        p = base;
        p.reverb.algo = algo;
        p.reverb.mod  = 0x80;
        // REV is in `dry` already; the new ALGO or MOD is what makes these differ from it.
        twice(reverbs[algo], p, dry);
    }
    p = base;   // two ROOMs share rand()
    p.reverb.algo = 2;
    add_bus(p, BUS_EXTRA_FIRST, BUS_REVERB);
    p.fxSlots[BUS_EXTRA_FIRST].reverb.algo = 2;
    for (Instrument& i : p.instruments) i.fxSends[0] = 0xC0;
    twice("two ROOMs", p, dry);
    p = base;
    p.delay.wobble = 0x80;
    twice("DEL WOBL", p, dry);

    const struct { int type; const char* name; } buses[] = {
        {BUS_REVERB, "bus REVERB"}, {BUS_DELAY, "bus DELAY"},   {BUS_FILTER, "bus FILTER"},
        {BUS_COMP, "bus COMP"},     {BUS_CHORUS, "bus CHORUS"}, {BUS_FLANGER, "bus FLANGER"},
        {BUS_PREAMP, "bus PREAMP"}, {BUS_MVERB, "bus MVERB"},   {BUS_BBD, "bus BBD"},
    };
    for (const auto& bus : buses) {
        p = base;
        add_bus(p, BUS_EXTRA_FIRST, bus.type);
        for (Instrument& i : p.instruments) i.fxSends[0] = 0xC0;
        twice(bus.name, p, dry);
    }

    for (int type = INSERT_COMP; type <= INSERT_TYPE_LAST; ++type) {
        p = base;
        const std::string name = std::string("insert ") + insert_type(type)->name;
        for (auto& t : p.tracks) {
            t.insert = insert_box(type);
            if (type == INSERT_LIMIT) t.insert.fx[0] = 0xC0;   // at 00 it may never reach its ceiling
        }
        twice(name.c_str(), p, dry);
    }
    return failures == 0 ? 0 : 1;
}
