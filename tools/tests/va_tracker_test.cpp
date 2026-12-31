// va_tracker_test — a virtual-analog instrument in the tracker: it saves and loads (.ptp and .pti), and
// the song's render makes sound. CHD plays a chord on POLY and HOOVER, one note on ACID and MONO.
#include "common.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

#include "songcore/engine_setup.h"

using namespace songcore;

// ─── Chords ──────────────────────────────────────────────────────────────────────────────────────

// Tempo 60: a row is 0.25 s. C-4 on row 0, held, a plain saw with the filter open.
static Project synth_song(InstrumentType type) {
    Project p = make_default_project();
    p.tempo = 60;
    Instrument& ins = p.instruments[0];
    ins.instrumentType = type;
    if (type == InstrumentType::POLY) {
        const synth::va::Engine& e = synth::va::poly_engine();
        va_set(ins, e, 0, 0x10);    // SWITCH: flat HPF, saw
        va_set(ins, e, 11, 0xFF);   // SUS
        va_set(ins, e, 12, 0x10);   // REL
    } else if (type == InstrumentType::HOOVER) {
        const synth::va::Engine& e = synth::va::hoover_engine();
        // saw, no sub, flat HPF, no envelope on filter or pitch, full level until the key is let go
        for (const auto& [param, value] : {std::pair<int, int>{0, 0x01}, {1, 0x00}, {2, 0x01}, {7, 0x00},
                                           {11, 0x00}, {12, 0x7F}, {14, 0x7F}, {15, 0x10}})
            va_set(ins, e, param, value);
    }
    p.tracks[0].chainRefs = {0};
    p.chains[0].phraseRefs[0] = 0;
    p.phrases[0].steps[0].note = Note{0, 4};
    return p;
}

static void fx(Project& p, int row, int slot, int type, int value) {
    fx_slot_ref(p.phrases[0].steps[static_cast<size_t>(row)], slot) = FxSlot{type, value};
}

struct Wave {
    std::vector<float> left;
    double             rate = 0;
};

static Wave left_of(const std::string& wav) {
    CHECK(wav.size() > 44);
    uint32_t rate = 0;
    std::memcpy(&rate, wav.data() + 24, sizeof rate);
    Wave w;
    w.rate = rate;
    for (size_t at = 44; at + 4 <= wav.size(); at += 4) {   // 16-bit stereo
        int16_t s = 0;
        std::memcpy(&s, wav.data() + at, sizeof s);
        w.left.push_back(static_cast<float>(s) / 32768.0f);
    }
    return w;
}

// The amplitude at MIDI note `midi` over [from, to) seconds, Hann windowed. Past the end is silence.
static double tone(const Wave& w, int midi, double from, double to) {
    const double  kPi = 3.14159265358979323846;
    const double  hz = 440.0 * std::pow(2.0, (midi - 69) / 12.0);
    const size_t  a = static_cast<size_t>(from * w.rate), n = static_cast<size_t>((to - from) * w.rate);
    double re = 0, im = 0;
    for (size_t i = 0; i < n && a + i < w.left.size(); ++i) {
        const double x = w.left[a + i] * (0.5 - 0.5 * std::cos(2 * kPi * static_cast<double>(i) / static_cast<double>(n)));
        const double phase = 2 * kPi * hz * static_cast<double>(i) / w.rate;
        re += x * std::cos(phase);
        im += x * std::sin(phase);
    }
    return 4.0 * std::sqrt(re * re + im * im) / static_cast<double>(n);
}

// The song played block by block. From `editAt` seconds on, the engine has `edit`'s instruments.
static Wave play_live(const Project& p, double seconds, const Project* edit = nullptr, double editAt = 0,
                      int* voicesLeft = nullptr) {
    Rig rig;
    rig.load(p);
    rig.host.prepare_render(0, 0);
    CHECK(rig.host.schedule_song_range(0, 0, nullptr) > 0);
    Wave w;
    w.rate = rig.engine->getSampleRate();
    float out[256 * 2];
    bool  edited = false;
    while (static_cast<double>(w.left.size()) < seconds * w.rate) {
        if (edit && !edited && static_cast<double>(w.left.size()) >= editAt * w.rate) {
            push_live_params(*rig.engine, *edit, Routing{});
            edited = true;
        }
        rig.engine->renderOffline(256, out, static_cast<int>(w.rate));
        for (int i = 0; i < 256; ++i) w.left.push_back(out[i * 2]);
    }
    if (voicesLeft) *voicesLeft = rig.engine->getActiveVoiceCount();
    rig.host.finish_render();
    return w;
}

constexpr int CMAJ7 = 0x60, CMIN7 = 0x70;
static const int C_MAJ7[4] = {60, 64, 67, 71};   // no one of them a harmonic of another
static const int C_MIN7[4] = {60, 63, 67, 70};
static const int D_MAJ7[4] = {62, 66, 69, 73};

// Every note of `chord` is there at about the level one note of the chord has: half of a single note's.
static void check_chord(const Wave& w, const int (&chord)[4], double from, double to, double single) {
    for (int midi : chord) {
        const double a = tone(w, midi, from, to);
        if (!(a > 0.3 * single && a < 0.75 * single))
            std::fprintf(stderr, "note %d in %.2f-%.2f s: %f, a single note %f\n", midi, from, to, a, single);
        CHECK(a > 0.3 * single && a < 0.75 * single);
    }
}

static void check_none(const Wave& w, std::initializer_list<int> notes, double from, double to, double below) {
    for (int midi : notes) {
        const double a = tone(w, midi, from, to);
        if (!(a < below)) std::fprintf(stderr, "note %d in %.2f-%.2f s: %f, not under %f\n", midi, from, to, a, below);
        CHECK(a < below);
    }
}

static void test_poly_chords(InstrumentType type) {
    const bool poly = type == InstrumentType::POLY;
    const synth::va::Engine& e = poly ? synth::va::poly_engine() : synth::va::hoover_engine();
    CHECK(e.chords);

    Project plain = synth_song(type);
    Rig r0;
    const Wave one = left_of(r0.render(plain));
    const double single = tone(one, 60, 0.5, 1.5);
    CHECK(single > 0.02);
    check_none(one, {64, 67, 71}, 0.5, 1.5, 0.03 * single);

    // The four notes, each at the sample voices' chord level (1 / √4 of a single note).
    Project chord = plain;
    fx(chord, 0, 1, FX_CHD, CMAJ7);
    Rig r1;
    const Wave four = left_of(r1.render(chord));
    for (int midi : C_MAJ7) {
        Project alone = plain;
        alone.phrases[0].steps[0].note = Note{midi % 12, midi / 12 - 1};
        Rig r;
        const double a = tone(four, midi, 0.5, 1.5), own = tone(left_of(r.render(alone)), midi, 0.5, 1.5);
        std::printf("%s chord note %d: %.3f of that note alone\n", e.name, midi, a / own);
        CHECK(a > 0.45 * own && a < 0.55 * own);
    }
    check_none(four, {62, 65, 69}, 0.5, 1.5, 0.03 * single);

    // OFF releases every note; with a long release each still sounds just after it.
    Project off = chord;
    off.phrases[0].steps[8].note = Note::OFF();
    Rig r2;
    const Wave released = left_of(r2.render(off));
    check_chord(released, C_MAJ7, 0.5, 1.5, single);
    check_none(released, {60, 64, 67, 71}, 2.6, 3.4, 0.02 * single);
    va_set(off.instruments[0], e, poly ? 12 : 15, 0x60);   // REL / T4
    Rig r3;
    const Wave tail = left_of(r3.render(off));
    for (int midi : C_MAJ7) CHECK(tone(tail, midi, 2.05, 2.35) > 0.05 * single);

    // KIL ends every note, whatever the release.
    Project kill = off;
    kill.phrases[0].steps[8].note = Note::EMPTY();
    fx(kill, 8, 1, FX_KILL, 0x00);
    Rig r4;
    check_none(left_of(r4.render(kill)), {60, 64, 67, 71}, 2.1, 2.6, 0.02 * single);

    // LEG to D: the chord moves as a whole. LEG with a CHD: each note goes to the new chord's.
    Project leg = chord;
    leg.phrases[0].steps[4].note = Note{2, 4};
    fx(leg, 4, 1, FX_LEG, 0x00);
    Rig r5;
    const Wave moved = left_of(r5.render(leg));
    check_chord(moved, D_MAJ7, 1.2, 1.9, single);
    check_none(moved, {60, 64, 67, 71}, 1.2, 1.9, 0.05 * single);
    leg.phrases[0].steps[4].note = Note{0, 4};
    fx(leg, 4, 1, FX_CHD, CMIN7);
    fx(leg, 4, 2, FX_LEG, 0x00);
    Rig r6;
    const Wave reshaped = left_of(r6.render(leg));
    check_chord(reshaped, C_MIN7, 1.2, 1.9, single);
    check_none(reshaped, {64, 71}, 1.2, 1.9, 0.05 * single);

    // PSL slides the chord; AUS / AUF over CHD glides it note by note.
    Project psl = chord;
    psl.phrases[0].steps[4].note = Note{2, 4};
    fx(psl, 4, 1, FX_CHD, CMAJ7);
    fx(psl, 4, 2, FX_PSL, 0x06);
    Rig r7;
    check_chord(left_of(r7.render(psl)), D_MAJ7, 1.5, 2.2, single);
    Project ramp = chord;
    fx(ramp, 0, 2, FX_AUS, 0x80);
    fx(ramp, 8, 1, FX_AUF, CMIN7);
    Rig r8;
    const Wave glided = left_of(r8.render(ramp));
    check_chord(glided, C_MIN7, 2.3, 3.0, single);
    check_none(glided, {64, 71}, 2.3, 3.0, 0.05 * single);

    // PBN bends every note away.
    Project bend = chord;
    fx(bend, 4, 1, FX_PBN, 0x20);
    Rig r16;
    const Wave bent = left_of(r16.render(bend));
    check_chord(bent, C_MAJ7, 0.4, 0.95, single);
    check_none(bent, {60, 64, 67, 71}, 1.6, 2.4, 0.1 * single);

    // Vibrato smears every note off its pitch.
    Project vib = chord;
    fx(vib, 0, 2, FX_PVB, 0x4F);
    Rig r9;
    const Wave wobbled = left_of(r9.render(vib));
    for (int midi : C_MAJ7) CHECK(tone(wobbled, midi, 0.5, 1.5) < 0.6 * tone(four, midi, 0.5, 1.5));

    // The V column lowers every note.
    Project quiet = chord;
    quiet.phrases[0].steps[0].volume = 0x40;
    Rig r10;
    const Wave soft = left_of(r10.render(quiet));
    for (int midi : C_MAJ7) {
        CHECK(tone(soft, midi, 0.5, 1.5) < 0.8 * tone(four, midi, 0.5, 1.5));
        CHECK(tone(soft, midi, 0.5, 1.5) > 0.05 * single);
    }

    // The instrument's filter, switched by an effect, works on the sum: the top note loses most.
    Project lpf = chord;
    fx(lpf, 0, 2, FX_LPF, 0x40);
    Rig r11;
    CHECK(tone(left_of(r11.render(lpf)), 71, 0.5, 1.5) < 0.5 * tone(four, 71, 0.5, 1.5));

    // With VOL 00 the chord is heard through the delay send only.
    Project send = chord;
    send.instruments[0].volume    = 0x00;
    send.instruments[0].delaySend = 0xFF;
    send.delayWet = 0xFF;
    Rig r12;
    const Wave echo = left_of(r12.render(send));
    for (int midi : C_MAJ7) CHECK(tone(echo, midi, 1.0, 2.0) > 0.05 * single);

    // An edit of an engine parameter reaches every sounding note: CUTOFF 00 shuts them all.
    Project shut = chord;
    va_set(shut.instruments[0], e, poly ? 4 : 5, 0x00);
    const Wave edited = play_live(chord, 2.5, &shut, 1.2);
    const double held = tone(edited, 60, 0.3, 1.1);
    CHECK(held > 0.02);
    for (int midi : C_MAJ7) CHECK(tone(edited, midi, 0.3, 1.1) > 0.5 * held);
    check_none(edited, {60, 64, 67, 71}, 1.6, 2.4, 0.05 * held);

    // A strum, ARC speed F: one note after another, from the bottom or from the top.
    Project strum = chord;
    fx(strum, 0, 2, FX_ARC, 0x0F);
    Rig r13;
    const Wave up = left_of(r13.render(strum));
    CHECK(tone(up, 60, 0.05, 0.3) > 0.3 * single);
    check_none(up, {64, 67, 71}, 0.05, 0.3, 0.05 * single);
    check_chord(up, C_MAJ7, 1.2, 1.9, single);
    fx(strum, 0, 2, FX_ARC, 0x1F);
    Rig r14;
    const Wave down = left_of(r14.render(strum));
    CHECK(tone(down, 71, 0.05, 0.3) > 0.3 * single);
    check_none(down, {60, 64, 67}, 0.05, 0.3, 0.05 * single);
    check_chord(down, C_MAJ7, 1.2, 1.9, single);

    // LEG before the strum is through: the notes still to come start at the new pitch.
    Project early = strum;
    early.phrases[0].steps[1].note = Note{2, 4};
    fx(early, 1, 1, FX_LEG, 0x00);
    Rig r15;
    const Wave late = left_of(r15.render(early));
    check_chord(late, D_MAJ7, 1.2, 1.9, single);
    check_none(late, {60, 64, 67, 71}, 1.2, 1.9, 0.05 * single);

    // OFF before the strum is through: the voice still ends.
    Project cut = strum;
    cut.phrases[0].steps[1].note = Note::OFF();
    int voices = -1;
    check_none(play_live(cut, 4.0, nullptr, 0, &voices), {60, 64, 67, 71}, 2.0, 3.0, 0.02 * single);
    CHECK(voices == 0);
}

// ACID and MONO play the row's note only, whatever the chord: the same bytes as without CHD.
// A CHD in the instrument's table: a chord on POLY and SUCKER (this crashed), one note on ACID and MONO.
static void test_table_chord(InstrumentType type) {
    const bool chords = type == InstrumentType::POLY || type == InstrumentType::HOOVER;
    Project p = synth_song(type);
    Rig plain;
    const std::string without = plain.render(p);
    p.instruments[0].tableId = 0;
    p.instruments[0].tableTicRate = 0x00;   // the table stays on its first row
    fx_slot_ref(p.tables[0].rows[0], 1) = FxSlot{FX_CHD, 0x60};   // C major seventh
    Rig rig;
    const std::string with = rig.render(p);
    if (!chords) {
        CHECK(with == without);
        return;
    }
    const Wave w = left_of(with);
    for (int midi : {60, 64, 67, 71}) CHECK(tone(w, midi, 0.5, 1.5) > 0.1 * tone(left_of(without), 60, 0.5, 1.5));
}

static void test_mono_engines() {
    for (const InstrumentType type : {InstrumentType::ACID, InstrumentType::MONO}) {
        Project p = synth_song(type);
        Rig plain;
        const std::string without = plain.render(p);
        CHECK(audible(without));
        for (const int value : {CMAJ7, 0x11, 0x6C}) {   // the last two move the chord's lowest note
            fx(p, 0, 1, FX_CHD, value);
            Rig rig;
            CHECK(rig.render(p) == without);
        }
    }
    CHECK(!synth::va::acid_engine().chords);
    CHECK(!synth::va::mono_engine().chords);
}

// ─── A note after one that still sounds ──────────────────────────────────────────────────────────

static void set_param(Instrument& ins, const synth::va::Engine& e, const char* name, int value) {
    for (int i = 0; i < e.paramCount; ++i)
        if (std::strcmp(e.params[i].name, name) == 0) {
            va_set(ins, e, i, value);
            return;
        }
    CHECK(!"no such parameter");
}

static const synth::va::Engine& engine_of(InstrumentType type) {
    switch (type) {
        case InstrumentType::POLY: return synth::va::poly_engine();
        case InstrumentType::MONO: return synth::va::mono_engine();
        case InstrumentType::HOOVER: return synth::va::hoover_engine();
        default: return synth::va::acid_engine();
    }
}

// Samples at which the sound stops dead: well off zero, then eight frames of exact zero.
static int cuts(const Wave& w) {
    int n = 0;
    for (size_t i = 0; i + 9 < w.left.size(); ++i) {
        if (std::fabs(w.left[i]) < 0.003f) continue;
        size_t k = 1;
        while (k <= 8 && w.left[i + k] == 0.0f) ++k;
        if (k > 8) ++n;
    }
    return n;
}

// Eight tracks hold a note each, so no voice is free, and the first strikes again and again.
static void test_full_pool(InstrumentType type) {
    Project p = synth_song(type);
    p.instruments[1] = p.instruments[0];
    p.instruments[1].id = 1;
    for (int row = 1; row < 16; ++row) {
        p.phrases[0].steps[static_cast<size_t>(row)].note = Note{(row % 3) * 4, 4};
    }
    p.phrases[1].steps[0].note       = Note{0, 3};
    p.phrases[1].steps[0].instrument = 1;
    p.chains[1].phraseRefs[0] = 1;
    for (int t = 1; t < 8; ++t) p.tracks[static_cast<size_t>(t)].chainRefs = {1};
    Rig rig;
    const Wave w = left_of(rig.render(p, /*stemsMode=*/1));
    CHECK(tone(w, 60, 0.0, 0.25) > 0.005);
    const int n = cuts(w);
    if (n) std::fprintf(stderr, "%s: %d hard cuts with every voice in use\n", engine_of(type).name, n);
    CHECK(n == 0);
}

static double rms(const std::vector<float>& x, double rate, double from, double to) {
    const size_t a = static_cast<size_t>(from * rate), b = static_cast<size_t>(to * rate);
    CHECK(b <= x.size() && a < b);
    double sum = 0;
    for (size_t i = a; i < b; ++i) sum += static_cast<double>(x[i]) * x[i];
    return std::sqrt(sum / static_cast<double>(b - a));
}

// A slow attack: the second note's envelope starts from where the first one's is, not from silence.
static Project slow_attack(InstrumentType type) {
    Project p = synth_song(type);
    Instrument& ins = p.instruments[0];
    const synth::va::Engine& e = engine_of(type);
    if (type == InstrumentType::MONO) {
        set_param(ins, e, "ATTACK", 0x90);
        set_param(ins, e, "SUSTN", 0xFF);
        set_param(ins, e, "CUTOFF", 0xC0);
    } else if (type == InstrumentType::POLY) {
        set_param(ins, e, "ATK", 0x90);
    } else {
        set_param(ins, e, "T1", 0x60);
    }
    return p;
}

static void test_no_gap(InstrumentType type) {
    Project p = slow_attack(type);
    p.phrases[0].steps[8].note = Note{0, 4};   // 2 s
    Rig rig;
    const Wave   w      = left_of(rig.render(p, 1));
    const double before = rms(w.left, w.rate, 1.96, 2.0), after = rms(w.left, w.rate, 2.01, 2.05);
    std::printf("%s slow attack: %.4f before the second note, %.4f after\n", engine_of(type).name, before, after);
    CHECK(before > 0.01);
    CHECK(after > 0.6 * before);
}

// The same from the keys, on the preview lane, with no song.
static void test_no_gap_keys() {
    const Project p = slow_attack(InstrumentType::MONO);
    Rig rig;
    rig.load(p);
    rig.host.prepare_render(0, 0);
    const int rate = rig.engine->getSampleRate();
    std::vector<float> left;
    float out[256 * 2];
    for (int block = 0; block < 500; ++block) {
        if (block == 0 || block == 375) rig.host.preview_note(0, Note{0, 4}, 0);
        rig.engine->renderOffline(256, out, rate);
        for (int i = 0; i < 256; ++i) left.push_back(out[i * 2]);
    }
    const double at = 375 * 256.0 / rate;
    const double before = rms(left, rate, at - 0.04, at), after = rms(left, rate, at + 0.01, at + 0.05);
    std::printf("MONO from the keys: %.4f before the second note, %.4f after\n", before, after);
    CHECK(before > 0.01);
    CHECK(after > 0.6 * before);
    rig.host.finish_render();
}

// An EQN is one note's: the next note on the same voice is as bright as ever.
static void test_eqn_ends_with_its_note() {
    Project plain = synth_song(InstrumentType::POLY);
    plain.eqPresets[1].bands[0].type = 5;   // HICUT
    plain.eqPresets[1].bands[0].freq = 0x30;
    plain.phrases[0].steps[4].note = Note{0, 4};
    Project cut = plain;
    fx(cut, 0, 1, FX_EQN, 0x01);
    Rig r0, r1;
    const Wave bright = left_of(r0.render(plain)), dulled = left_of(r1.render(cut));
    const int harmonic8 = 96;
    CHECK(tone(dulled, harmonic8, 0.5, 0.9) < 0.3 * tone(bright, harmonic8, 0.5, 0.9));
    CHECK(tone(dulled, harmonic8, 1.3, 1.9) > 0.7 * tone(bright, harmonic8, 1.3, 1.9));
}

// A table's CHD on a note that takes over a sounding voice: the chord is all there.
static void test_table_chord_runs_on() {
    Project p = synth_song(InstrumentType::POLY);
    p.instruments[0].tableTicRate = 0x00;   // the table stays on a row
    fx_slot_ref(p.tables[1].rows[0], 1) = FxSlot{FX_CHD, 0x60};   // C major seventh
    p.tables[1].rows[1] = p.tables[1].rows[0];
    Rig plain;
    const double single = tone(left_of(plain.render(p)), 60, 0.5, 0.9);
    p.phrases[0].steps[4].note = Note{0, 4};
    fx(p, 4, 1, FX_TBL, 0x01);
    Rig rig;
    const Wave w = left_of(rig.render(p));
    for (int midi : {64, 67, 71}) CHECK(tone(w, midi, 0.5, 0.9) < 0.05 * single);
    for (int midi : {60, 64, 67, 71}) CHECK(tone(w, midi, 1.3, 1.9) > 0.2 * single);
}

// A retrigger and a release reach every instance of a chord voice.
static void test_chord_voice(const synth::va::Engine& e) {
    const auto held = [&e](bool retrigger, bool release) {
        std::unique_ptr<synth::va::Voice> va[4];
        std::vector<float> out[4];
        const int semis[4] = {0, 4, 7, 11}, wait[4] = {0, 0, 0, 0};
        const auto voice = std::make_unique<::Voice>();
        voice->setChord(semis, 4, wait);
        voice->isActive   = true;
        voice->isSynth    = true;
        voice->vaNote     = 48.0f;
        voice->vaVelocity = 100;
        for (int k = 0; k < 4; ++k) {
            va[k] = e.make();
            va[k]->prepare(48000.0f);
            (k == 0 ? voice->va : voice->vaChord[k - 1]) = va[k].get();
            va[k]->noteOn(voice->vaNoteOf(k), 100, false);
            out[k].resize(24000);
            va[k]->render(out[k].data(), 24000, voice->vaNoteOf(k));
        }
        if (retrigger) voice->retrigger(0);
        if (release) voice->noteOffAt(0);
        std::vector<std::vector<float>> after;
        for (int k = 0; k < 4; ++k) {
            std::vector<float> x(48000 * 4);
            va[k]->render(x.data(), static_cast<int>(x.size()), voice->vaNoteOf(k));
            if (release) CHECK(va[k]->finished());
            after.push_back(std::move(x));
        }
        return after;
    };
    const auto same = held(false, false), again = held(true, false);
    for (int k = 0; k < 4; ++k) CHECK(same[static_cast<size_t>(k)] != again[static_cast<size_t>(k)]);
    held(false, true);
}

int main() {
    const synth::va::Engine& acid = synth::va::acid_engine();
    CHECK(acid.paramCount > 0 && acid.presetCount > 1);

    Project p = make_default_project();
    Instrument& ins = p.instruments[0];
    ins.instrumentType = InstrumentType::ACID;
    va_apply_preset(ins, acid, 2);
    va_set(ins, acid, 1, 0x7B);
    p.tracks[0].chainRefs = {0};
    p.chains[0].phraseRefs[0] = 0;
    p.phrases[0].steps[0].note = Note{0, 3};
    p.phrases[0].steps[4].note = Note{7, 3};
    p.phrases[0].steps[4].volume = 0x40;   // under the accent velocity

    // .ptp
    Rig rig;
    rig.load(p);
    const Instrument& back = rig.host.project().instruments[0];
    CHECK(back.instrumentType == InstrumentType::ACID);
    CHECK(back.va == ins.va);
    CHECK(va_preset(back, acid) == 2);
    CHECK(va_value(back, acid, 1) == 0x7B);

    // .pti
    InstrumentPreset preset;
    preset.instrument = ins;
    const InstrumentPreset loaded = parse_instrument_preset(nlohmann::json::parse(serialize_instrument_preset(preset)));
    CHECK(loaded.instrument.instrumentType == InstrumentType::ACID);
    CHECK(loaded.instrument.va == ins.va);

    // The render: sound, and another preset is another sound.
    const std::string first = rig.render(p);
    CHECK(audible(first));
    va_apply_preset(ins, acid, 5);
    Rig other;
    const std::string second = other.render(p);
    CHECK(audible(second));
    CHECK(first != second);

    // A note entered on ACID is not accented, so DECAY changes it. On any other instrument V stays.
    PhraseStep step;
    Instrument sampler;
    new_note_volume(sampler, step);
    CHECK(step.volume == 0x7F);
    new_note_volume(ins, step);
    CHECK(step.volume == 0x60);
    for (PhraseStep& s : p.phrases[0].steps) s.volume = step.volume;
    va_set(ins, acid, 4, 0x00);
    Rig shortDecay;
    const std::string dry = shortDecay.render(p);
    va_set(ins, acid, 4, 0xFF);
    Rig longDecay;
    CHECK(longDecay.render(p) != dry);

    // The engine hands the charge on: the second note differs with the accent of the first, long after
    // the first note's fade.
    Project two = make_default_project();
    two.instruments[0].instrumentType = InstrumentType::ACID;
    two.tracks[0].chainRefs = {0};
    two.chains[0].phraseRefs[0] = 0;
    two.phrases[0].steps[0].note = Note{0, 3};
    two.phrases[0].steps[1].note = Note{0, 3};
    const auto second_note = [&two](int firstVolume) {
        two.phrases[0].steps[0].volume = firstVolume;
        Rig r;
        const std::string wav = r.render(two);
        // From 20 ms into row 1, 50 ms of it. The WAV's byte rate is at offset 28.
        uint32_t byteRate = 0;
        std::memcpy(&byteRate, wav.data() + 28, sizeof byteRate);
        const size_t rowBytes = 15.0 / two.tempo * byteRate;
        const size_t from = 44 + ((rowBytes + byteRate / 50) & ~size_t{7});
        CHECK(wav.size() > from + byteRate / 20);
        return wav.substr(from, byteRate / 20);
    };
    CHECK(second_note(0x7F) != second_note(0x60));

    // A retrigger restarts MONO's envelope in GATE trigger mode, where a second key press does not.
    const synth::va::Engine& mono = synth::va::mono_engine();
    const auto held = [&mono](bool retrigger) {
        const auto va = mono.make();
        va->prepare(48000.0f);
        va->set(15, 0x01);   // SW: GATE trigger
        va->noteOn(48.0f, 100, false);
        std::vector<float> out(24000);
        va->render(out.data(), 24000, 48.0f);
        const auto voice = std::make_unique<::Voice>();
        voice->isActive   = true;
        voice->isSynth    = true;
        voice->va         = va.get();
        voice->vaNote     = 48.0f;
        voice->vaVelocity = 100;
        if (retrigger) voice->retrigger(0);
        va->render(out.data(), 24000, 48.0f);
        return out;
    };
    CHECK(held(false) == held(false));
    CHECK(held(true) != held(false));

    // An edit skips the values that would change nothing.
    Instrument synthIns;
    synthIns.instrumentType = InstrumentType::HOOVER;
    const synth::va::Engine& hoover = synth::va::hoover_engine();
    va_set(synthIns, hoover, 0, 0x45);
    va_set(synthIns, hoover, 0, 0x46);
    CHECK(va_value(synthIns, hoover, 0) == 0x50);

    // A preset and a project saved when SUCKER was called HOOVER. The text is what that build wrote.
    const InstrumentPreset old = parse_instrument_preset(nlohmann::json::parse(
        R"({"instrument":{"id":0,"name":"HOOVER BEND","instrumentType":"HOOVER",)"
        R"("va":{"HOOVER":{"preset":2,"params":{"CUTOFF":33}}}}})"));
    CHECK(old.instrument.instrumentType == InstrumentType::HOOVER);
    CHECK(va_preset(old.instrument, hoover) == 2);
    CHECK(va_value(old.instrument, hoover, 5) == 33 && std::strcmp(hoover.params[5].name, "CUTOFF") == 0);
    CHECK(old.instrument.name == "SUCKER BEND");   // the name it took from the preset

    Rig oldRig;
    CHECK(oldRig.host.push_project(
        R"({"version":3,"name":"OLD","instruments":[{"id":0,"name":"MY HOOVER","instrumentType":"HOOVER",)"
        R"("va":{"HOOVER":{"preset":1}}},{"id":1,"name":"HOOVERISH","instrumentType":"POLY",)"
        R"("va":{"POLY":{"preset":5}}}]})"));
    const Project& loadedOld = oldRig.host.project();
    CHECK(loadedOld.instruments[0].instrumentType == InstrumentType::HOOVER);
    CHECK(va_preset(loadedOld.instruments[0], hoover) == 1);
    CHECK(loadedOld.instruments[0].name == "MY HOOVER");   // a typed name stays
    CHECK(loadedOld.instruments[1].name == "SUCKERISH");

    // Screens say SUCKER. The file keeps the old word, so that an older build still opens it.
    CHECK(std::string(instrument_type_label(InstrumentType::HOOVER)) == "SUCKER");
    CHECK(std::string(hoover.presets[0].name) == "SUCKER");
    preset.instrument = old.instrument;
    CHECK(serialize_instrument_preset(preset).find("\"instrumentType\": \"HOOVER\"") != std::string::npos ||
          serialize_instrument_preset(preset).find("\"instrumentType\":\"HOOVER\"") != std::string::npos);

    test_poly_chords(InstrumentType::POLY);
    test_poly_chords(InstrumentType::HOOVER);
    test_mono_engines();
    test_chord_voice(synth::va::poly_engine());
    test_chord_voice(synth::va::hoover_engine());

    for (const InstrumentType type : {InstrumentType::POLY, InstrumentType::HOOVER, InstrumentType::ACID,
                                      InstrumentType::MONO})
        test_table_chord(type);

    for (const InstrumentType type : {InstrumentType::ACID, InstrumentType::POLY, InstrumentType::MONO,
                                      InstrumentType::HOOVER})
        test_full_pool(type);
    for (const InstrumentType type : {InstrumentType::MONO, InstrumentType::POLY, InstrumentType::HOOVER})
        test_no_gap(type);   // ACID's volume envelope has no attack to set
    test_no_gap_keys();
    test_table_chord_runs_on();
    test_eqn_ends_with_its_note();

    std::puts("va tracker ok");
    return 0;
}
