// desk_test <sounds folder> — DESK DRIVE as the mixer wires it: drive, then fader, then sends; a LIVE 4
// channel as one stage; the send buses and MIX; off changes no byte; and what the file keeps.
#include <algorithm>
#include <cmath>

#include "common.h"
#include "tabletop/live.h"

using namespace songcore;
namespace tt = pt::tabletop;

static std::string g_sounds;
constexpr int BLOCK = 256, BLOCKS = 100;

static const InstrumentType KINDS[] = {InstrumentType::SAMPLER, InstrumentType::SOUNDFONT, InstrumentType::MONO,
                                       InstrumentType::ACID,    InstrumentType::POLY,      InstrumentType::BOOM};

// C-4 on tracks 1 and 2 (`both`), each sending to REV, DEL and one added bus; the returns are shut, so
// the output is the dry sound.
static Project song(InstrumentType type, bool both = false) {
    Project p = make_default_project();
    p.tempo = 60;
    add_bus(p, BUS_EXTRA_FIRST, BUS_DELAY);
    p.fxSlots[BUS_EXTRA_FIRST].wet = 0;
    p.reverbWet = p.delayWet = 0;
    for (int i = 0; i < 2; ++i) {
        Instrument& ins    = p.instruments[static_cast<size_t>(i)];
        ins.instrumentType = type;
        if (type == InstrumentType::SAMPLER) ins.sampleFilePath = "sine.wav";   // loaded by hand, below
        ins.reverbSend = ins.delaySend = ins.fxSends[0] = 0x80;
    }
    for (int t = 0; t < (both ? 2 : 1); ++t) {
        p.tracks[static_cast<size_t>(t)].chainRefs = {t};
        p.chains[static_cast<size_t>(t)].phraseRefs[0] = t;
        for (int row : {0, 4, 8, 12}) {
            PhraseStep& s = p.phrases[static_cast<size_t>(t)].steps[static_cast<size_t>(row)];
            s.note        = t == 0 ? Note{0, 4} : Note{7, 4};
            s.instrument  = t;
        }
    }
    return p;
}

struct Heard {
    std::vector<float> out, send[3];   // the left side of the mix, and of REV's, DEL's and the box's input
};

static void load_sounds(Rig& rig, const Project& p) {
    for (int i = 0; i < 2; ++i) {
        const InstrumentType type = p.instruments[static_cast<size_t>(i)].instrumentType;
        if (type == InstrumentType::SAMPLER) {
            std::vector<float> data(6 * AudioEngine::SAMPLE_RATE);
            for (size_t k = 0; k < data.size(); ++k)
                data[k] = 0.25f * std::sin(6.2831853f * (i ? 330.0f : 220.0f) * static_cast<float>(k % 48000) / 48000.0f);
            CHECK(rig.engine->loadSample(i, data.data(), static_cast<int>(data.size())));
        }
        if (type == InstrumentType::SOUNDFONT)
            CHECK(rig.host.load_soundfont(i, g_sounds + "/Soundfonts/Factory.sf2"));
    }
    if (p.instruments[0].instrumentType == InstrumentType::BOOM)
        CHECK(rig.engine->loadDrumBank(g_sounds + "/Samples/Factory/BOOM"));
}

// The mix as it was before the master's limiter (DaisySP: 0.7 times the sample, then a soft clip; these
// songs are too quiet for it to turn down).
static float unlimit(float y) {
    float x = y;
    for (int i = 0; i < 8; ++i) x = y * (27.0f + 9.0f * x * x) / (27.0f + x * x);
    return x / 0.7f;
}

static Heard play(const Project& p) {
    Rig rig;
    rig.load(p);
    load_sounds(rig, p);
    rig.host.push_globals();
    rig.engine->resetEffectState();
    float      out[BLOCK * 2];
    const auto block = [&] {
        rig.host.poll();
        rig.engine->processLiveBlock(out, BLOCK, 2, static_cast<float>(AudioEngine::SAMPLE_RATE));
    };
    for (int i = 0; i < 20; ++i) block();   // the gates and faders settle
    rig.host.play_song(0);
    Heard h;
    for (int b = 0; b < BLOCKS; ++b) {
        block();
        for (int i = 0; i < BLOCK; ++i) h.out.push_back(unlimit(out[i * 2]));
        const int bus[3] = {BUS_REV, BUS_DEL, BUS_EXTRA_FIRST};
        for (int s = 0; s < 3; ++s) {
            const float* in = rig.engine->busInput(bus[s], 0);
            CHECK(in);
            h.send[s].insert(h.send[s].end(), in, in + BLOCK);
        }
    }
    return h;
}

static float loudest(const std::vector<float>& v) {
    float peak = 0.0f;
    for (const float x : v) peak = std::max(peak, std::fabs(x));
    return peak;
}
// The largest difference between `a` and `scale` times `b`.
static float off_by(const std::vector<float>& a, const std::vector<float>& b, float scale) {
    CHECK(a.size() == b.size());
    float worst = 0.0f;
    for (size_t i = 0; i < a.size(); ++i) worst = std::max(worst, std::fabs(a[i] - scale * b[i]));
    return worst;
}

static int g_failed = 0;
static void expect(const char* kind, const char* what, bool ok, float got) {
    if (!ok) {
        std::printf("FAIL %s: %s (%g)\n", kind, what, static_cast<double>(got));
        ++g_failed;
    }
}

static Project driven(Project p, int drive, int fader = 0xFF, bool post = true) {
    p.tracks[0].drive    = drive;
    p.tracks[0].volume   = fader;
    p.tracks[0].sendPost = post;
    return p;
}

static void test_channel() {
    for (const InstrumentType type : KINDS) {
        const char*   kind = INSTRUMENT_TYPE_NAMES[static_cast<int>(type)];
        const Project p    = song(type);
        const Heard   dry  = play(p);
        const Heard   on   = play(driven(p, 0x80));
        expect(kind, "the song sounds", loudest(dry.out) > 0.01f, loudest(dry.out));
        float d = off_by(on.out, dry.out, 1.0f);
        expect(kind, "DRIVE changes the sound", d > 0.01f, d);
        // The sends carry the driven sound: each is the mix times the send's level.
        for (int s = 0; s < 3; ++s) {
            d = off_by(on.send[s], on.out, hex_to_float(0x80));
            expect(kind, "a send is the driven sound", d < 2e-3f * std::max(1.0f, loudest(on.out)), d);
        }
        // The fader is after the stage: it only scales.
        const Heard low = play(driven(p, 0x80, 0x40));
        d = off_by(low.out, on.out, hex_to_float(0x40));
        expect(kind, "DRIVE, then fader", d < 1e-5f, d);
        d = off_by(low.send[0], on.send[0], hex_to_float(0x40));
        expect(kind, "a POST send follows the fader", d < 1e-5f, d);
        const Heard pre = play(driven(p, 0x80, 0x40, false));
        d = off_by(pre.send[0], on.send[0], 1.0f);
        expect(kind, "a PRE send does not", d < 1e-5f, d);
        Project muted = driven(p, 0x80);
        muted.tracks[0].mute = true;
        const Heard m = play(muted);
        // At most the stage's own high-pass running out, under -74 dB.
        d = std::max(loudest(m.out), loudest(m.send[0]));
        expect(kind, "muted: nothing", d < 2e-4f, d);
    }
}

// LIVE 4's channel: the tracks of one group share one stage.
static void test_group() {
    const Project p   = song(InstrumentType::SAMPLER, true);
    Project       one = driven(song(InstrumentType::SAMPLER), 0x80), grouped = one;
    grouped.tracks[0].driveGroup = 2;
    float d = off_by(play(grouped).out, play(one).out, 1.0f);
    expect("group", "of one track: as a track of its own", d == 0.0f, d);

    Project apart = p, together = p;
    for (int t = 0; t < 2; ++t) {
        apart.tracks[static_cast<size_t>(t)].drive    = together.tracks[static_cast<size_t>(t)].drive = 0xC0;
        together.tracks[static_cast<size_t>(t)].driveGroup = 2;
    }
    const Heard sum = play(together);
    d = off_by(sum.out, play(apart).out, 1.0f);
    expect("group", "two tracks meet in the stage", d > 0.01f, d);
    d = off_by(sum.send[0], sum.out, hex_to_float(0x80));
    expect("group", "and the send carries it", d < 2e-3f, d);
    for (int t = 0; t < 2; ++t) together.tracks[static_cast<size_t>(t)].volume = 0x80;
    d = off_by(play(together).out, sum.out, hex_to_float(0x80));
    expect("group", "both faders down: the stage is driven as hard", d < 1e-5f, d);
}

static void test_returns_and_mix() {
    Project p = song(InstrumentType::SAMPLER);
    Rig     rig;
    load_sounds(rig, p);
    // Each send's DRIVE, on its own return.
    for (const int bus : {BUS_REV, BUS_DEL, BUS_EXTRA_FIRST}) {
        Project wet = p;
        wet.reverbWet = wet.delayWet = 0x80;
        wet.fxSlots[BUS_EXTRA_FIRST].wet = 0x80;
        wet.fxSlots[BUS_EXTRA_FIRST].delay.time = 0x20;
        const Heard before = play(wet);
        wet.fxSlots[static_cast<size_t>(bus)].drive = 0xC0;
        const float d = off_by(play(wet).out, before.out, 1.0f);
        expect("return", "DRIVE changes what the bus gives back", d > 1e-3f, d);
    }
    Project     master = p;
    const Heard dry    = play(p);
    master.masterDrive = 0x40;
    const Heard on     = play(master);
    float       d      = off_by(on.out, dry.out, 1.0f);
    expect("MIX", "DRIVE changes the mix", d > 1e-3f, d);
    d = off_by(on.send[0], dry.send[0], 1.0f);
    expect("MIX", "and no send", d == 0.0f, d);
    master.masterVolume = 0x40;
    d = off_by(play(master).out, on.out, hex_to_float(0x40));
    expect("MIX", "DRIVE, then fader", d < 1e-4f, d);
}

// Off: an engine that has had DRIVE on exports the same bytes as one that never had.
static void test_export() {
    Project p = song(InstrumentType::MONO);
    p.reverbWet = 0x80;
    for (const int mode : {0, 1, 9}) {
        Rig               rig;
        const std::string plain = rig.render(p, mode);
        CHECK(audible(plain));
        Project all = driven(p, 0xA0);
        all.masterDrive      = 0xA0;
        all.fxSlots[0].drive = 0xA0;
        const std::string on = rig.render(all, mode);
        expect("export", "DRIVE is in it", on != plain, static_cast<float>(mode));
        expect("export", "and twice the same", rig.render(all, mode) == on, static_cast<float>(mode));
        expect("export", "off again: the plain bytes", rig.render(p, mode) == plain, static_cast<float>(mode));
    }
}

static void test_file() {
    Project           p     = make_default_project();
    const std::string plain = serialize_project(p);
    for (const char* key : {"\"drive\"", "\"driveGroup\"", "masterDrive", "deskDrive", "\"drives\""})
        CHECK(plain.find(key) == std::string::npos);   // off writes nothing: an old song keeps its bytes
    p.tracks[2].drive      = 0x21;
    p.tracks[2].driveGroup = 3;
    p.masterDrive          = 0x43;
    p.fxSlots[0].drive     = 0x65;
    p.tabletop.present     = true;
    p.tabletop.mixer       = "LIVE 4";
    p.tabletop.drives      = {0, 0x87, 0, 0};
    Rig rig;
    CHECK(rig.host.push_project(serialize_project(p)));
    const Project& q = rig.host.project();
    CHECK(q.tracks[2].drive == 0x21 && q.tracks[2].driveGroup == 3 && q.masterDrive == 0x43);
    CHECK(q.fxSlots[0].drive == 0x65 && q.tabletop.drives == p.tabletop.drives);
    CHECK(tt::song_rig(q).drive[1] == 0x87 && tt::to_layout(tt::song_rig(q)).drives == p.tabletop.drives);
}

int main(int argc, char** argv) {
    if (argc != 2) {
        std::fprintf(stderr, "usage: desk_test <sounds dir>\n");
        return 2;
    }
    g_sounds = argv[1];
    test_channel();
    test_group();
    test_returns_and_mix();
    test_export();
    test_file();
    if (g_failed) return 1;
    std::printf("desk_test: all passed\n");
    return 0;
}
