// condition_test <sounds folder> [bench] — the condition of the user's own synths (ticket #80): each synth
// renders the same bytes as before with no condition or no tabletop, other bytes when worn, and the same
// bytes again from the same stored character. SETTINGS keeps it. `bench` times a render with it and without.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>

#include "common.h"
#include "ui/settings_store.h"
#include "ui/std_filesystem.h"

using namespace songcore;
namespace unit = synth::unit;

static std::string g_sounds;

static const InstrumentType KINDS[unit::UNITS] = {InstrumentType::ACID, InstrumentType::POLY,
                                                  InstrumentType::MONO, InstrumentType::HOOVER,
                                                  InstrumentType::BOOM};   // by unit::Unit

// A bar of notes on track `u` for the synth of each unit in `mask`; POLY and SUCKER play two.
static Project song(unsigned mask, bool tabletop) {
    Project p = make_default_project();
    p.tabletop.present = tabletop;
    for (int u = 0; u < unit::UNITS; ++u) {
        if (!(mask >> u & 1)) continue;
        p.instruments[static_cast<size_t>(u)].instrumentType = KINDS[u];
        p.tracks[static_cast<size_t>(u)].chainRefs = {u};
        p.chains[static_cast<size_t>(u)].phraseRefs[0] = u;
        for (int row : {0, 4, 8, 12}) {
            PhraseStep& s = p.phrases[static_cast<size_t>(u)].steps[static_cast<size_t>(row)];
            s.note = u == unit::BOOM ? Note{0, 2} : Note{0, 4};
            s.instrument = u;
        }
    }
    return p;
}

static std::string render(const Project& p, const uint32_t (&units)[unit::UNITS], double* seconds = nullptr) {
    Rig rig;
    rig.load(p);
    if (p.instruments[unit::BOOM].instrumentType == InstrumentType::BOOM)
        CHECK(rig.engine->loadDrumBank(g_sounds + "/Samples/Factory/BOOM"));
    for (int u = 0; u < unit::UNITS; ++u) rig.engine->setUnitCondition(u, units[u]);
    const auto from = std::chrono::steady_clock::now();
    CHECK(rig.host.render_song_to_wav("condition.wav").ok);
    if (seconds) *seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - from).count();
    const std::string bytes = read_file("condition.wav");
    CHECK(bytes.size() > 44u + 48000u);
    CHECK(std::any_of(bytes.begin() + 44, bytes.end(), [](char c) { return c != 0; }));
    return bytes;
}

static void test_wear() {
    for (int u = 0; u < unit::UNITS; ++u) {
        const unit::Wear off = unit::wear(u, 0, 0);
        CHECK(off.semitones == 0.0f && off.cutoff == 0 && off.gain == 1.0f);
        for (uint32_t seed = 1; seed < 500; ++seed) {
            float before = -1.0f;
            for (int age = 0; age < unit::AGES; ++age) {
                const unit::Wear w = unit::wear(u, unit::pack(seed, age, false), 0);
                const float cents = std::fabs(w.semitones) * 100.0f;
                CHECK(cents >= before && cents <= 60.0f);   // an older unit is never better in tune
                CHECK(std::abs(w.cutoff) <= unit::CUTOFF_STEPS[age]);
                CHECK(w.gain <= 1.0f && w.gain >= 1.0f - unit::LEVEL_LOSS[age] - 1e-6f);
                before = cents;
                // The fault is ACID's alone.
                const unit::Wear f = unit::wear(u, unit::pack(seed, age, true), 0);
                CHECK((f.gain != w.gain) == (u == unit::ACID) && (f.semitones != w.semitones) == (u == unit::ACID));
            }
        }
    }
    // A DCO has one tune for every note of a chord.
    const uint32_t busted = unit::pack(7, unit::BUSTED, false);
    CHECK(unit::wear(unit::POLY, busted, 0).semitones == unit::wear(unit::POLY, busted, 3).semitones);
    CHECK(unit::wear(unit::POLY, busted, 0).gain != unit::wear(unit::POLY, busted, 3).gain);
}

static void test_renders() {
    for (int u = 0; u < unit::UNITS; ++u) {
        const uint32_t none[unit::UNITS] = {};
        uint32_t worn[unit::UNITS] = {}, other[unit::UNITS] = {};
        worn[u]  = unit::pack(1234, unit::BEAT_UP, false);
        other[u] = unit::pack(4321, unit::BEAT_UP, false);
        const Project table = song(1u << u, true), tracker = song(1u << u, false);
        const std::string clean = render(table, none);
        const std::string once = render(table, worn);
        CHECK(once != clean);
        CHECK(once == render(table, worn));
        CHECK(once != render(table, other));
        CHECK(render(tracker, worn) == render(tracker, none));   // no tabletop: as before
        std::printf("unit %d: worn differs, repeats, tracker unchanged\n", u);
    }
}

static void test_settings() {
    pt::ui::SettingsValues v;
    CHECK(pt::ui::draw_unit_seeds(v, 99));
    CHECK(!pt::ui::draw_unit_seeds(v, 100));   // a unit keeps its character
    for (int u = 0; u < unit::UNITS; ++u) CHECK(v.unitSeed[u] > 0 && v.unitSeed[u] <= 0x00FFFFFF);
    CHECK(v.unitSeed[0] != v.unitSeed[1]);
    v.unitAge[unit::MONO] = unit::BUSTED;
    v.acidBattery = 1;
    pt::ui::StdFileSystem fs("condition-settings");
    pt::ui::Theme theme;
    CHECK(pt::ui::save_settings(fs, v, theme));
    pt::ui::SettingsValues back;
    CHECK(pt::ui::load_settings(fs, back, theme));
    for (int u = 0; u < unit::UNITS; ++u)
        CHECK(pt::ui::unit_condition(back, u) == pt::ui::unit_condition(v, u));
    CHECK(unit::fault_of(pt::ui::unit_condition(back, unit::ACID)));
    CHECK(unit::age_of(pt::ui::unit_condition(back, unit::MONO)) == unit::BUSTED);
}

// The median and range of ten renders of all five synths, in turn without a condition and BUSTED.
static void bench() {
    const Project p = song((1u << unit::UNITS) - 1, true);
    const uint32_t none[unit::UNITS] = {};
    uint32_t busted[unit::UNITS];
    for (int u = 0; u < unit::UNITS; ++u) busted[u] = unit::pack(1234u + u, unit::BUSTED, true);
    std::vector<double> t[2];
    for (int n = 0; n < 20; ++n) {
        double s = 0;
        render(p, n % 2 ? busted : none, &s);
        t[n % 2].push_back(s * 1000.0);
    }
    for (int i = 0; i < 2; ++i) {
        std::sort(t[i].begin(), t[i].end());
        std::printf("%-6s render ms, n=10: median %.1f, range %.1f to %.1f\n", i ? "BUSTED" : "none",
                    (t[i][4] + t[i][5]) / 2, t[i].front(), t[i].back());
    }
}

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: condition_test <sounds folder> [bench]\n");
        return 2;
    }
    g_sounds = argv[1];
    test_wear();
    test_renders();
    test_settings();
    if (argc > 2 && std::strcmp(argv[2], "bench") == 0) bench();
    std::printf("condition_test: OK\n");
    return 0;
}
