// desk_test <sounds folder> — DESK DRIVE as the mixer wires it: drive, then fader, then sends; a LIVE 4
// channel as one stage; the strips of the returns and MIX (EQ, FILT, PRE, fader, PAN, POST) and their
// knobs; off or in the middle changes no byte; and what the file keeps.
#include <algorithm>
#include <cmath>

#include "common.h"
#include "tabletop/live.h"
#include "tabletop/returns.h"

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

// ─── The strips of the returns and of MIX ───────────────────────────────────────────────────────

struct Returned {
    std::vector<float> outL, outR, revL, revR;   // the mix, and REV's input
};

static Returned listen(const Project& p) {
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
    for (int i = 0; i < 20; ++i) block();
    rig.host.play_song(0);
    Returned h;
    for (int b = 0; b < BLOCKS; ++b) {
        block();
        for (int i = 0; i < BLOCK; ++i) {
            h.outL.push_back(unlimit(out[i * 2]));
            h.outR.push_back(unlimit(out[i * 2 + 1]));
        }
        const float* l = rig.engine->busInput(BUS_REV, 0);
        const float* r = rig.engine->busInput(BUS_REV, 1);
        CHECK(l && r);
        h.revL.insert(h.revL.end(), l, l + BLOCK);
        h.revR.insert(h.revR.end(), r, r + BLOCK);
    }
    return h;
}

// Only the return of AUX 1 (a delay) is heard; only it feeds REV.
static Project returning() {
    Project p = song(InstrumentType::SAMPLER);
    p.instruments[0].reverbSend = p.instruments[0].delaySend = 0;
    p.instruments[0].fxSends[0] = 0xFF;
    p.fxSlots[BUS_EXTRA_FIRST].wet        = 0xFF;
    p.fxSlots[BUS_EXTRA_FIRST].delay.time = 0x20;
    CHECK(set_bus_send(p, BUS_EXTRA_FIRST, BUS_REV, 0xFF));
    p.dryMute = true;
    return p;
}

// Band `band` of preset `slot` cut by 12 dB, as the mixer writes it.
static void cut_band(Project& p, int slot, int band) {
    EqPreset& e = p.eqPresets[static_cast<size_t>(slot)];
    for (int i = 0; i < tt::EQ_BANDS; ++i)
        e.bands[static_cast<size_t>(i)] = EqBand{EQ_OFF, tt::EQ_FREQS[i][0], tt::EQ_FLAT, tt::EQ_Q};
    e.bands[static_cast<size_t>(band)] = EqBand{tt::EQ_SHAPE[band], tt::EQ_FREQS[band][0], 0, tt::EQ_Q};
}

static void test_return_strip() {
    const Project  p    = returning();
    const Returned base = listen(p);
    expect("strip", "the return sounds", loudest(base.outL) > 0.01f, loudest(base.outL));
    expect("strip", "and sends", loudest(base.revL) > 0.01f, loudest(base.revL));

    struct Case { const char* name; int eq, filter, pan; };
    for (const Case c : {Case{"EQ", 0x7F, 0x80, 0x80}, Case{"FILT", -1, 0x20, 0x80}, Case{"PAN", -1, 0x80, 0xFF}}) {
        Project q = p;
        cut_band(q, 0x7F, 1);
        BusSlot& s = q.fxSlots[BUS_EXTRA_FIRST];
        s.eqSlot = c.eq, s.filter = c.filter, s.pan = c.pan;
        const Returned pre = listen(q);
        float d = off_by(pre.outL, base.outL, 1.0f);
        expect(c.name, "changes what the return gives back", d > 1e-3f, d);
        d = off_by(pre.revL, base.revL, 1.0f);
        if (c.pan == 0x80) expect(c.name, "is above the PRE send", d > 1e-3f, d);
        else expect(c.name, "is below the PRE send", d == 0.0f, d);
        s.sendPost = true;
        const Returned post = listen(q);
        d = off_by(post.outL, pre.outL, 1.0f);
        expect(c.name, "POST changes no return", d == 0.0f, d);
        d = off_by(post.revL, post.outL, 1.0f);
        expect(c.name, "a POST send of FF is what the return gives", d < 1e-6f, d);
        d = off_by(post.revR, post.outR, 1.0f);
        expect(c.name, "on the right too", d < 1e-6f, d);
    }

    Project right = p;
    right.fxSlots[BUS_EXTRA_FIRST].pan = 0xFF;
    const Returned r = listen(right);
    expect("PAN", "FF: nothing left", loudest(r.outL) < 1e-6f, loudest(r.outL));
    float d = off_by(r.outR, base.outR, 1.0f);
    expect("PAN", "FF: the right as it was", d == 0.0f, d);

    Project low = p;
    low.fxSlots[BUS_EXTRA_FIRST].wet = 0x40;
    const Returned pre = listen(low);
    d = off_by(pre.revL, base.revL, 1.0f);
    expect("fader", "a PRE send does not follow it", d == 0.0f, d);
    low.fxSlots[BUS_EXTRA_FIRST].sendPost = true;
    d = off_by(listen(low).revL, base.revL, hex_to_float(0x40));
    expect("fader", "a POST send does", d < 1e-6f, d);

    Project muted = p;
    muted.fxSlots[BUS_EXTRA_FIRST].mute = true;
    d = off_by(listen(muted).revL, base.revL, 1.0f);
    expect("mute", "a PRE send stays, as before", d == 0.0f, d);
    muted.fxSlots[BUS_EXTRA_FIRST].sendPost = true;
    const Returned m = listen(muted);
    expect("mute", "a POST send stops", loudest(m.revL) < 1e-6f, loudest(m.revL));

    // DEL's send to REV has its own place in the file; POST holds for it too.
    Project del = song(InstrumentType::SAMPLER);
    del.instruments[0].reverbSend = del.instruments[0].fxSends[0] = 0;
    del.delayWet = 0x40;
    del.delay.time = 0x20;
    del.delay.reverbSend = 0xFF;
    const Returned a = listen(del);
    del.fxSlots[BUS_DEL].sendPost = true;
    d = off_by(listen(del).revL, a.revL, hex_to_float(0x40));
    expect("DEL", "a POST send to REV follows the fader", loudest(a.revL) > 0.01f && d < 1e-6f, d);
}

static void test_mix_strip() {
    Project p = song(InstrumentType::SAMPLER);
    p.reverbWet = 0x80;
    const Returned base = listen(p);
    Project        q    = p;
    q.masterFilter = 0x20;
    float d = off_by(listen(q).outL, base.outL, 1.0f);
    expect("MIX", "FILT changes the mix", d > 1e-3f, d);
    q           = p;
    q.masterPan = 0;
    const Returned left = listen(q);
    expect("MIX", "PAN 00: nothing right", loudest(left.outR) < 1e-6f, loudest(left.outR));
    d = off_by(left.outL, base.outL, 1.0f);
    expect("MIX", "PAN 00: the left as it was", d == 0.0f, d);
    d = off_by(left.revL, base.revL, 1.0f);
    expect("MIX", "it has no send to change", d == 0.0f, d);
}

// On and off again: an export has the bytes of one that never had a strip's control on.
static void test_strip_export() {
    Project p = song(InstrumentType::MONO, true);
    p.reverbWet = p.delayWet = p.fxSlots[BUS_EXTRA_FIRST].wet = 0x80;
    Project all = p;
    cut_band(all, 0x7F, 1);
    cut_band(all, 0x7E, 2);
    for (const int bus : {BUS_REV, BUS_DEL, BUS_EXTRA_FIRST}) {
        BusSlot& s = all.fxSlots[static_cast<size_t>(bus)];
        s.eqSlot = 0x7F, s.filter = 0xC0, s.pan = 0x20, s.sendPost = true;
    }
    all.masterEqSlot = 0x7E, all.masterFilter = 0x30, all.masterPan = 0xD0;
    for (const int mode : {0, 1, 9, 10, 11}) {
        Rig               rig;
        const std::string plain = rig.render(p, mode);
        const std::string on    = rig.render(all, mode);
        expect("strip export", "the strips are in it", mode == 1 || on != plain, static_cast<float>(mode));
        expect("strip export", "twice the same", rig.render(all, mode) == on, static_cast<float>(mode));
        expect("strip export", "in the middle again: the plain bytes", rig.render(p, mode) == plain,
               static_cast<float>(mode));
    }
}

static void test_strip_knobs() {
    Project p = returning();
    expect("knobs", "no send into itself", tt::turn_strip(p, BUS_REV, 4, 1, false, false).refused == "NOT INTO ITSELF", 0);
    CHECK(tt::turn_strip(p, BUS_REV, 5, 16, false, false).changed && p.fxSlots[BUS_REV].send[BUS_DEL] == 16);
    expect("knobs", "no loop", tt::turn_strip(p, BUS_DEL, 4, 1, false, false).refused == "THAT MAKES A LOOP", 0);
    // A return's EQ is a preset of its own, and A keeps its gain while the band moves.
    CHECK(tt::turn_strip(p, BUS_REV, 1, 1, false, false).changed);
    const int slot = p.fxSlots[BUS_REV].eqSlot;
    CHECK(slot >= 0 && tt::eq_slot_gain(p, slot, 2) == tt::EQ_FLAT + tt::EQ_PER_DB);
    CHECK(tt::turn_strip(p, BUS_REV, 1, 0, false, true).changed);
    expect("knobs", "A moves the band and keeps the gain",
           tt::eq_slot_freq(p, slot, 2) == tt::EQ_FREQS[2][1] &&
               tt::eq_slot_gain(p, slot, 2) == tt::EQ_FLAT + tt::EQ_PER_DB, static_cast<float>(slot));
    // MIX takes another preset; one that two hold is shared, and its knobs stay off.
    CHECK(tt::turn_strip(p, -1, 1, 1, false, false).changed && p.masterEqSlot >= 0 && p.masterEqSlot != slot);
    p.masterEqSlot = slot;
    expect("knobs", "a shared preset", !tt::turn_strip(p, -1, 1, 1, false, false).refused.empty(), 0);
}

static void test_file() {
    Project           p     = make_default_project();
    const std::string plain = serialize_project(p);
    for (const char* key : {"\"drive\"", "\"driveGroup\"", "masterDrive", "deskDrive", "\"drives\"",
                            "deskEq", "deskFilter", "deskPan", "deskPost", "masterFilter", "masterPan"})
        CHECK(plain.find(key) == std::string::npos);   // off writes nothing: an old song keeps its bytes
    p.tracks[2].drive      = 0x21;
    p.tracks[2].driveGroup = 3;
    p.masterDrive          = 0x43;
    p.fxSlots[0].drive     = 0x65;
    p.fxSlots[1].eqSlot    = 0x12;
    p.fxSlots[1].filter    = 0x34;
    p.fxSlots[1].pan       = 0x56;
    p.fxSlots[1].sendPost  = true;
    p.masterFilter         = 0x78;
    p.masterPan            = 0x9A;
    p.tabletop.present     = true;
    p.tabletop.mixer       = "LIVE 4";
    p.tabletop.drives      = {0, 0x87, 0, 0};
    Rig rig;
    CHECK(rig.host.push_project(serialize_project(p)));
    const Project& q = rig.host.project();
    CHECK(q.tracks[2].drive == 0x21 && q.tracks[2].driveGroup == 3 && q.masterDrive == 0x43);
    CHECK(q.fxSlots[1] == p.fxSlots[1] && q.masterFilter == 0x78 && q.masterPan == 0x9A);
    CHECK(q.fxSlots[0].drive == 0x65 && q.tabletop.drives == p.tabletop.drives);
    CHECK(tt::song_rig(q).drive[1] == 0x87 && tt::to_layout(tt::song_rig(q)).drives == p.tabletop.drives);
}

// ─── The insert boxes ───────────────────────────────────────────────────────────────────────────

// Every box on a track, a return and MIX: it is heard, a render repeats, and with the box out again the
// bytes are the plain ones.
static void test_inserts() {
    Project p = song(InstrumentType::MONO);
    p.reverbWet = 0x80;
    Rig               rig;
    const std::string plain = rig.render(p, 0);
    CHECK(audible(plain));
    expect("insert", "a plain song names no box",
           serialize_project(p).find("nsert") == std::string::npos, 0.0f);
    for (int type = INSERT_COMP; type <= INSERT_TYPE_LAST; ++type) {
        const char* name = INSERT_TYPES[type - 1].name;
        for (int place = 0; place < 3; ++place) {
            // MIX has LIMIT from the start: taking it away is its own case, below.
            if (place == 2 && type == INSERT_LIMIT) continue;
            Project on = p;
            Insert& jack = place == 0 ? on.tracks[0].insert : place == 1 ? on.fxSlots[BUS_REV].insert : on.masterInsert;
            jack = insert_box(type);
            const std::string with = rig.render(on, 0);
            expect(name, "is heard", with != plain, static_cast<float>(place));
            expect(name, "renders twice the same", rig.render(on, 0) == with, static_cast<float>(place));
            expect(name, "out again: the plain bytes", rig.render(p, 0) == plain, static_cast<float>(place));
        }
    }
    Project bare = p;
    bare.masterInsert = Insert{};
    const std::string open = rig.render(bare, 0);
    expect("LIMIT", "off MIX is heard", open != plain, 0.0f);
    expect("LIMIT", "back on MIX: the plain bytes", rig.render(p, 0) == plain, 0.0f);
    // LIM turned up brings the limiter back into an empty jack.
    bare.limiterPreGain = 0x80;
    Project driven_in = p;
    driven_in.limiterPreGain = 0x80;
    expect("LIMIT", "LIM above 00 runs it", rig.render(bare, 0) == rig.render(driven_in, 0), 0.0f);

    // LIVE 4: one box over the sum of two tracks.
    Project apart = song(InstrumentType::SAMPLER, true), together = apart;
    for (int t = 0; t < 2; ++t) {
        apart.tracks[static_cast<size_t>(t)].insert = together.tracks[static_cast<size_t>(t)].insert =
            insert_box(INSERT_DIST);
        together.tracks[static_cast<size_t>(t)].driveGroup = 2;
    }
    const float d = off_by(play(together).out, play(apart).out, 1.0f);
    expect("insert group", "two tracks meet in the box", d > 1e-3f, d);

    // The file keeps every jack.
    Project full = p;
    full.tracks[0].insert             = insert_box(INSERT_COMP);
    full.fxSlots[BUS_REV].insert      = insert_box(INSERT_CRUSH);
    full.masterInsert                 = Insert{};
    full.tabletop.present             = true;
    full.tabletop.inserts             = {Insert{}, insert_box(INSERT_OTT), Insert{}, insert_box(INSERT_DUST)};
    const std::string saved = serialize_project(full);
    Rig               loaded;
    CHECK(loaded.host.push_project(saved));
    const Project&    back = loaded.host.project();
    expect("insert file", "loads as saved", serialize_project(back) == saved && back.tracks[0].insert == full.tracks[0].insert &&
                                                 back.masterInsert == Insert{} && back.tabletop == full.tabletop,
           0.0f);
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
    test_return_strip();
    test_mix_strip();
    test_strip_export();
    test_strip_knobs();
    test_inserts();
    test_file();
    if (g_failed) return 1;
    std::printf("desk_test: all passed\n");
    return 0;
}
