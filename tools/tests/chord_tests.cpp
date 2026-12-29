// chord_tests — CH5, the five-note chord: its voicings, every instrument that plays it, MIDI out, tables,
// scales, the hint, and no allocation on the audio thread. CHD's voicings are as before CH5.
// Run it in an empty or build directory: it writes chord_test.wav, chord_test.sf2 and chd_song.ptp there.
// chd_song.ptp has CHD on every instrument and no CH5; CI renders it with the tree before CH5 too.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <new>
#include <set>

#include "common.h"

#include "songcore/chords.h"
#include "ui/app_state.h"
#include "ui/canvas.h"
#include "ui/fx_helper.h"
#include "ui/value_hint.h"

using namespace songcore;
namespace ui = pt::ui;

// ─── Allocations on the rendering thread ─────────────────────────────────────────────────────────

namespace {
thread_local bool counting = false;
thread_local long allocations = 0;
}  // namespace

namespace {
void* take(std::size_t n) {
    if (counting) ++allocations;
    if (void* p = std::malloc(n ? n : 1)) return p;
    throw std::bad_alloc();
}
void give(void* p) { std::free(p); }
}  // namespace

void* operator new(std::size_t n) { return take(n); }
void* operator new[](std::size_t n) { return take(n); }
void operator delete(void* p) noexcept { give(p); }
void operator delete[](void* p) noexcept { give(p); }
void operator delete(void* p, std::size_t) noexcept { give(p); }
void operator delete[](void* p, std::size_t) noexcept { give(p); }

// ─── The media: a sine at C-4, as a WAV and as a SoundFont of one looped sample ──────────────────

static constexpr int SINE_RATE = 52325;   // 200 samples a cycle of C-4
static constexpr int SINE_FRAMES = SINE_RATE * 4;

static void put16(std::string& s, int v) {
    s += static_cast<char>(v & 0xFF);
    s += static_cast<char>((v >> 8) & 0xFF);
}
static void put32(std::string& s, uint32_t v) {
    put16(s, static_cast<int>(v & 0xFFFF));
    put16(s, static_cast<int>(v >> 16));
}
static std::string chunk(const char* id, const std::string& body) {
    std::string s(id, 4);
    put32(s, static_cast<uint32_t>(body.size()));
    return s + body;
}
static std::string list(const char* type, const std::string& body) { return chunk("LIST", std::string(type, 4) + body); }
static std::string name20(const char* n) {
    std::string s(n);
    s.resize(20, '\0');
    return s;
}

static std::string sine_pcm(int frames) {
    std::string s;
    for (int i = 0; i < frames; ++i)
        put16(s, static_cast<int>(std::lround(12000.0 * std::sin(6.283185307179586 * (i % 200) / 200.0))));
    return s;
}

static void write_file(const char* path, const std::string& bytes) {
    std::ofstream f(path, std::ios::binary);
    f << bytes;
    CHECK(f.good());
}

static void write_media() {
    std::string fmt;
    put16(fmt, 1);   // PCM, mono, 16 bit
    put16(fmt, 1);
    put32(fmt, SINE_RATE);
    put32(fmt, SINE_RATE * 2);
    put16(fmt, 2);
    put16(fmt, 16);
    write_file("chord_test.wav", chunk("RIFF", "WAVE" + chunk("fmt ", fmt) + chunk("data", sine_pcm(SINE_FRAMES))));

    std::string ver, phdr, pbag, pgen, inst, ibag, igen, shdr;
    put16(ver, 2);
    put16(ver, 1);
    for (int i = 0; i < 2; ++i) {   // the preset, then the end record
        phdr += name20(i ? "EOP" : "SINE");
        put16(phdr, 0);
        put16(phdr, 0);
        put16(phdr, i);
        for (int k = 0; k < 3; ++k) put32(phdr, 0);
        put16(pbag, i);
        put16(pbag, 0);
        inst += name20(i ? "EOI" : "SINE");
        put16(inst, i);
    }
    put16(pgen, 41);   // instrument 0
    put16(pgen, 0);
    put32(pgen, 0);
    put16(ibag, 0);
    put16(ibag, 0);
    put16(ibag, 2);
    put16(ibag, 0);
    put16(igen, 54);   // loop
    put16(igen, 1);
    put16(igen, 53);   // sample 0
    put16(igen, 0);
    put32(igen, 0);
    for (int i = 0; i < 2; ++i) {
        shdr += name20(i ? "EOS" : "SINE");
        put32(shdr, 0);
        put32(shdr, i ? 0 : 40000);
        put32(shdr, 0);
        put32(shdr, i ? 0 : 40000);
        put32(shdr, i ? 0 : SINE_RATE);
        shdr += static_cast<char>(i ? 0 : 60);
        shdr += '\0';
        put16(shdr, 0);
        put16(shdr, i ? 0 : 1);
    }
    const std::string mod(10, '\0');
    write_file("chord_test.sf2",
               chunk("RIFF", "sfbk" + list("INFO", chunk("ifil", ver)) +
                                 list("sdta", chunk("smpl", sine_pcm(40046))) +
                                 list("pdta", chunk("phdr", phdr) + chunk("pbag", pbag) + chunk("pmod", mod) +
                                                  chunk("pgen", pgen) + chunk("inst", inst) + chunk("ibag", ibag) +
                                                  chunk("imod", mod) + chunk("igen", igen) + chunk("shdr", shdr))));
}

// ─── Songs ───────────────────────────────────────────────────────────────────────────────────────

static const InstrumentType TYPES[] = {InstrumentType::SAMPLER, InstrumentType::SOUNDFONT, InstrumentType::FM,
                                       InstrumentType::MACRO,   InstrumentType::POLY,      InstrumentType::HOOVER};
static const char* const TYPE_NAME[] = {"sampler", "soundfont", "fm", "macro", "poly", "sucker"};

static void set_instrument(Instrument& ins, InstrumentType type) {
    ins.instrumentType = type;
    if (type == InstrumentType::SAMPLER) {
        ins.sampleFilePath = "chord_test.wav";
        ins.loopMode = "fwd";
    }
    if (type == InstrumentType::SOUNDFONT) ins.soundfontPath = "chord_test.sf2";
    if (type == InstrumentType::POLY) {
        const synth::va::Engine& e = synth::va::poly_engine();
        va_set(ins, e, 0, 0x10);    // SWITCH: flat HPF, saw
        va_set(ins, e, 11, 0xFF);   // SUS
        va_set(ins, e, 12, 0x10);   // REL
    } else if (type == InstrumentType::HOOVER) {
        const synth::va::Engine& e = synth::va::hoover_engine();
        for (const auto& [param, value] : {std::pair<int, int>{0, 0x01}, {1, 0x00}, {2, 0x01}, {7, 0x00},
                                           {11, 0x00}, {12, 0x7F}, {14, 0x7F}, {15, 0x10}})
            va_set(ins, e, param, value);
    }
}

// Tempo 60: a row is 0.25 s. C-4 on row 0 of one phrase, held.
static Project song(InstrumentType type) {
    Project p = make_default_project();
    p.tempo = 60;
    set_instrument(p.instruments[0], type);
    p.tracks[0].chainRefs = {0};
    p.chains[0].phraseRefs[0] = 0;
    p.phrases[0].steps[0].note = Note{0, 4};
    return p;
}

static void fx(Project& p, int row, int slot, int type, int value) {
    fx_slot_ref(p.phrases[0].steps[static_cast<size_t>(row)], slot) = FxSlot{type, value};
}

static std::string render(const Project& p) {
    write_file("chord_song.ptp", serialize_project(p));
    Rig rig;
    rig.open("chord_song.ptp");
    rig.host.push_params();
    RenderOptions opts;
    opts.applyMasterBus = true;
    CHECK(rig.host.render_song_to_wav("chord_out.wav", opts).ok);
    return read_file("chord_out.wav");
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
    for (size_t at = 44; at + 4 <= wav.size(); at += 4) {
        int16_t s = 0;
        std::memcpy(&s, wav.data() + at, sizeof s);
        w.left.push_back(static_cast<float>(s) / 32768.0f);
    }
    return w;
}

static Wave wave_of(const Project& p) { return left_of(render(p)); }

// The amplitude at MIDI note `midi` over [from, to) seconds, Hann windowed.
static double tone(const Wave& w, int midi, double from, double to) {
    const double kPi = 3.14159265358979323846;
    const double hz = 440.0 * std::pow(2.0, (midi - 69) / 12.0);
    const size_t a = static_cast<size_t>(from * w.rate), n = static_cast<size_t>((to - from) * w.rate);
    double re = 0, im = 0;
    for (size_t i = 0; i < n && a + i < w.left.size(); ++i) {
        const double x = w.left[a + i] * (0.5 - 0.5 * std::cos(2 * kPi * static_cast<double>(i) / static_cast<double>(n)));
        const double phase = 2 * kPi * hz * static_cast<double>(i) / w.rate;
        re += x * std::cos(phase);
        im += x * std::sin(phase);
    }
    return 4.0 * std::sqrt(re * re + im * im) / static_cast<double>(n);
}

static double rms(const Wave& w, double from, double to) {
    const size_t a = static_cast<size_t>(from * w.rate), b = std::min(w.left.size(), static_cast<size_t>(to * w.rate));
    double sum = 0;
    for (size_t i = a; i < b; ++i) sum += static_cast<double>(w.left[i]) * w.left[i];
    return std::sqrt(sum / static_cast<double>(b - a));
}

// ─── Voicings ────────────────────────────────────────────────────────────────────────────────────

static std::vector<int> voicing(int value) {
    int out[CHORD_MAX_NOTES] = {};
    const int n = chord_voicing(value, out);
    return std::vector<int>(out, out + n);
}

static void test_voicings() {
    // The sixteen chords, as asked for.
    static const std::vector<int> WANT[16] = {
        {0, 7, 12, 15, 19}, {0, 7, 12, 16, 19}, {0, 7, 12, 19, 24}, {-12, 0, 12, 24},
        {0, 7, 12, 14, 19}, {0, 7, 12, 17, 19}, {0, 5, 7, 10, 12},  {0, 3, 7, 10, 14},
        {0, 4, 7, 11, 14},  {0, 4, 7, 10, 14},  {0, 3, 7, 10, 17},  {0, 3, 7, 12, 14},
        {0, 4, 7, 12, 14},  {0, 4, 7, 9, 14},   {0, 3, 7, 9, 14},   {0, 3, 7, 10, 12}};
    for (int x = 0; x < 16; ++x) CHECK(voicing(CHORD_FIVE | x << 4) == WANT[x]);

    // Every layout keeps the chord's notes: as many, none twice, each still its own pitch class.
    for (int v = 0; v < 256; ++v) {
        const std::vector<int> got = voicing(CHORD_FIVE | v), base = WANT[v >> 4];
        CHECK(got.size() == base.size());
        CHECK(std::is_sorted(got.begin(), got.end()));
        CHECK(std::set<int>(got.begin(), got.end()).size() == got.size());
        const auto classes = [](const std::vector<int>& n) {
            std::multiset<int> c;
            for (int s : n) c.insert((s % 12 + 12) % 12);
            return c;
        };
        CHECK(classes(got) == classes(base));
        CHECK(got.front() >= -24 && got.back() <= 72);   // the top: OCTAVES, inversion 3, spread
    }

    // The layouts on MINOR 9 (0 3 7 10 14).
    CHECK((voicing(0x171) == std::vector<int>{3, 7, 10, 12, 14}));     // inversion 1
    CHECK((voicing(0x174) == std::vector<int>{-2, 0, 3, 7, 14}));      // drop-2: the second-highest
    CHECK((voicing(0x178) == std::vector<int>{-5, 0, 3, 10, 14}));     // drop-3
    CHECK((voicing(0x17C) == std::vector<int>{-12, 3, 7, 10, 26}));    // spread
    // A note that would land on another one moves on: MINOR 7's root, up an octave, is taken.
    CHECK((voicing(0x1F1) == std::vector<int>{3, 7, 10, 12, 24}));

    // CHD's 256 layouts, as before CH5 (FNV-1a over count and notes, taken from the tree before).
    uint64_t h = 1469598103934665603ull;
    for (int v = 0; v < 256; ++v) {
        const std::vector<int> n = voicing(v);
        for (int i = -1; i < static_cast<int>(n.size()); ++i) {
            h ^= static_cast<uint64_t>(static_cast<uint8_t>(i < 0 ? static_cast<int>(n.size()) : n[static_cast<size_t>(i)]));
            h *= 1099511628211ull;
        }
    }
    CHECK(h == 0xe2ef8cb36c5a9a43ull);

    // A track scale pulls each note on its own; two that meet are one.
    Project p = make_default_project();
    int n[CHORD_MAX_NOTES];
    Scale major;
    major.enabled = {1, 0, 1, 0, 1, 1, 0, 1, 0, 1, 0, 1};
    const int count = chord_notes(CHORD_FIVE | 0x10, 62, &major, 0, n);   // MAJOR WIDE on D in C major
    CHECK(count == 5 && n[3] == 17);                                      // F#, pulled to G
    Scale root;
    root.enabled.assign(12, 0);
    root.enabled[0] = 1;
    CHECK(chord_notes(CHORD_FIVE | 0x70, 60, &root, 0, n) < 5);
}

// ─── The sound ───────────────────────────────────────────────────────────────────────────────────

constexpr int CH5_M9 = 0x70, CH5_MAJOR_WIDE = 0x10;
static const int C_M9[5] = {60, 63, 67, 70, 74};

static void test_every_type() {
    for (int t = 0; t < static_cast<int>(std::size(TYPES)); ++t) {
        const Project plain = song(TYPES[t]);
        Project chord = plain;
        fx(chord, 0, 1, FX_CH5, CH5_M9);
        const Wave one = wave_of(plain), five = wave_of(chord);
        CHECK(rms(one, 0.2, 1.0) > 0.01);
        double low = 9, high = 0;
        for (int midi : C_M9) {
            Project alone = plain;
            alone.phrases[0].steps[0].note = Note{midi % 12, midi / 12 - 1};
            const double ratio = tone(five, midi, 0.2, 1.0) / tone(wave_of(alone), midi, 0.2, 1.0);
            low = std::min(low, ratio);
            high = std::max(high, ratio);
        }
        const double level = rms(five, 0.2, 1.0) / rms(one, 0.2, 1.0);
        std::printf("%-9s CH5: each note %.3f..%.3f of that note alone (1/sqrt5 = 0.447), RMS %.2f of one note\n",
                    TYPE_NAME[t], low, high, level);
        CHECK(low > 0.40 && high < 0.50);
        CHECK(level > 0.7 && level < 1.4);

        // LEG with a CH5: every note goes to the new chord's.
        Project leg = chord;
        leg.phrases[0].steps[4].note = Note{2, 4};
        fx(leg, 4, 1, FX_CH5, CH5_MAJOR_WIDE);
        fx(leg, 4, 2, FX_LEG, 0x00);
        const Wave moved = wave_of(leg);
        for (int midi : {62, 69, 74, 78, 81}) CHECK(tone(moved, midi, 1.2, 1.7) > 0.3 * tone(five, 60, 0.2, 1.0));

        // AUS / AUF over CH5: note by note, all five arrive.
        Project ramp = chord;
        fx(ramp, 0, 2, FX_AUS, 0x80);
        fx(ramp, 8, 1, FX_AUF, CH5_MAJOR_WIDE);
        const Wave glided = wave_of(ramp);
        for (int midi : {60, 67, 72, 76, 79})
            CHECK(tone(glided, midi, 2.3, 2.8) > 0.2 * tone(five, 60, 0.2, 1.0));
        CHECK(tone(glided, 63, 2.3, 2.8) < 0.3 * tone(five, 63, 0.2, 1.0));

        // ARC up, 6 tics a note (0.125 s): the top note starts at 0.5 s.
        Project strum = chord;
        fx(strum, 0, 2, FX_ARC, 0x06);
        const Wave up = wave_of(strum);
        CHECK(tone(up, 74, 0.05, 0.4) < 0.1 * tone(five, 74, 0.2, 1.0));
        CHECK(tone(up, 74, 0.7, 1.2) > 0.5 * tone(five, 74, 0.2, 1.0));

        // A table's CH5 is the same chord (the column steps one row a note).
        Project table = plain;
        table.instruments[0].tableId = 0;
        table.instruments[0].tableTicRate = 0x00;
        table.tables[0].rows[0].fx[0] = FxSlot{FX_CH5, CH5_M9};
        const Wave tabled = wave_of(table);
        for (int midi : C_M9) CHECK(tone(tabled, midi, 0.2, 1.0) > 0.7 * tone(five, midi, 0.2, 1.0));
    }
}

// A table's chord on the engines that play one note changes nothing. A table's CHD and strum on the two
// that take a chord give each note its own instance.
static void test_table_on_synths() {
    for (const InstrumentType type : {InstrumentType::ACID, InstrumentType::MONO}) {
        Project p = song(type);
        const std::string without = render(p);
        p.instruments[0].tableId = 0;
        p.instruments[0].tableTicRate = 0x00;
        for (const int code : {FX_CHD, FX_CH5}) {
            p.tables[0].rows[0].fx[0] = FxSlot{code, 0x34};   // moves the lowest note
            CHECK(render(p) == without);
        }
    }
    for (const InstrumentType type : {InstrumentType::POLY, InstrumentType::HOOVER}) {
        Project p = song(type);
        const Wave one = wave_of(p);
        p.instruments[0].tableId = 0;
        p.instruments[0].tableTicRate = 0x00;
        p.tables[0].rows[0].fx[0] = FxSlot{FX_CHD, 0x60};   // MAJOR 7
        const Wave four = wave_of(p);
        for (const int midi : {60, 64, 67, 71}) CHECK(tone(four, midi, 0.2, 1.0) > 0.3 * tone(one, 60, 0.2, 1.0));
        p.tables[0].rows[0].fx[0] = FxSlot{FX_CH5, CH5_M9};
        p.tables[0].rows[0].fx[1] = FxSlot{FX_ARC, 0x06};
        const Wave strum = wave_of(p);
        CHECK(tone(strum, 74, 0.05, 0.4) < 0.1 * tone(strum, 74, 0.7, 1.2));
    }
}

// ─── No allocation while rendering ───────────────────────────────────────────────────────────────

// Track t plays instrument t: a chord, a strummed one, a LEG onto another, an AUS / AUF and a table's
// chord. `synthTables` false leaves POLY and SUCKER without the table: before CH5 it crashed there.
static Project all_types_song(int code, int first, int second, bool synthTables = true) {
    Project p = make_default_project();
    p.tempo = 120;
    for (int t = 0; t < static_cast<int>(std::size(TYPES)); ++t) {
        set_instrument(p.instruments[static_cast<size_t>(t)], TYPES[t]);
        p.tracks[static_cast<size_t>(t)].chainRefs = {t};
        p.chains[static_cast<size_t>(t)].phraseRefs[0] = t;
        auto& steps = p.phrases[static_cast<size_t>(t)].steps;
        for (const int row : {0, 4, 8}) {
            steps[static_cast<size_t>(row)].note = Note{0, 4};
            steps[static_cast<size_t>(row)].instrument = t;
        }
        steps[0].fx[0] = FxSlot{code, first};
        steps[4].fx[0] = FxSlot{code, second};
        steps[4].fx[1] = FxSlot{FX_ARC, 0x02};
        steps[6].note = Note{2, 4};
        steps[6].instrument = t;
        steps[6].fx[0] = FxSlot{code, first};
        steps[6].fx[1] = FxSlot{FX_LEG, 0x06};
        steps[8].fx[0] = FxSlot{code, 0x21};
        steps[8].fx[1] = FxSlot{FX_AUS, 0x80};
        steps[15].fx[0] = FxSlot{FX_AUF, second};
        steps[12].note = Note{4, 4};   // the instrument's table gives this one its chord
        steps[12].instrument = t;
        const bool synth = TYPES[t] == InstrumentType::POLY || TYPES[t] == InstrumentType::HOOVER;
        p.instruments[static_cast<size_t>(t)].tableId = t;
        p.instruments[static_cast<size_t>(t)].tableTicRate = 0x00;
        if (!synth || synthTables) p.tables[static_cast<size_t>(t)].rows[3].fx[0] = FxSlot{code, 0x34};
    }
    return p;
}

static void test_no_allocation() {
    write_file("chord_song.ptp", serialize_project(all_types_song(FX_CH5, 0x70, 0x1C)));
    Rig rig;
    rig.open("chord_song.ptp");
    rig.host.push_params();
    rig.host.prepare_render(0, 0);
    const int64_t frames = rig.host.schedule_song_range(0, 0, nullptr);
    CHECK(frames > 0);
    float out[256 * 2];
    rig.engine->renderOffline(256, out, 48000);
    float peak = 0;
    allocations = 0;
    counting = true;
    for (int64_t at = 256; at < frames + 48000; at += 256) {
        rig.engine->renderOffline(256, out, 48000);
        for (float x : out) peak = std::max(peak, std::fabs(x));
    }
    counting = false;
    rig.host.finish_render();
    CHECK(peak > 0.05f);
    std::printf("CH5 on six tracks: %ld allocations while rendering\n", allocations);
    CHECK(allocations == 0);
}

// ─── MIDI out ────────────────────────────────────────────────────────────────────────────────────

struct Cable : IMidiOut {
    std::vector<std::vector<uint8_t>> sent;
    int         device_count() override { return 1; }
    std::string device_name(int) override { return "test"; }
    bool        open(int) override { return true; }
    void        close() override {}
    bool        is_open() const override { return true; }
    void        send(const uint8_t* d, int n) override { sent.emplace_back(d, d + n); }
    std::multiset<int> keys(int status) const {
        std::multiset<int> k;
        for (const auto& m : sent)
            if (m.size() == 3 && (m[0] & 0xF0) == status && (status != 0x90 || m[2] > 0)) k.insert(m[1]);
        return k;
    }
};

static void test_midi() {
    Project p = make_default_project();
    p.tempo = 120;
    p.instruments[0].instrumentType = InstrumentType::EXTERNAL;
    p.tracks[0].chainRefs = {0};
    p.chains[0].phraseRefs[0] = 0;
    p.phrases[0].steps[0].note = Note{0, 4};
    p.phrases[0].steps[1].note = Note::OFF();   // inside what the first walk schedules
    fx(p, 0, 1, FX_CH5, CH5_M9);
    Cable cable;
    Rig   rig;
    rig.load(p);
    rig.host.set_midi_pump_external(true);
    rig.host.set_midi_out(&cable);
    rig.host.play_song(0);
    rig.host.poll();
    rig.host.midi_out().pump(48000 * 3);
    const std::multiset<int> want(std::begin(C_M9), std::end(C_M9));
    CHECK(cable.keys(0x90) == want);
    CHECK(cable.keys(0x80) == want);
    rig.host.set_midi_out(nullptr);
}

// ─── The hint and the help ───────────────────────────────────────────────────────────────────────

static void test_hint_and_help() {
    const ui::Canvas canvas;
    Project p = make_default_project();
    ui::AppState s;
    s.project = &p;
    for (const ui::ScreenType screen : {ui::ScreenType::PHRASE, ui::ScreenType::TABLE}) {
        s.currentScreen = screen;
        for (int root = 48; root < 60; ++root) {
            p.phrases[0].steps[0].note = note_from_midi(root);
            p.tables[0].rows[0].transpose = root - 60 + 256;
            for (int v = 0; v < 256; ++v) {
                const ui::ValueHint h = ui::value_hint(canvas, ui::ValueUnit::CHORD5, v, s);
                CHECK(!h.head.empty() && !h.detail.empty());
                if (h.head.size() > 34 || h.detail.size() > 34)   // the strip's width (layout.cpp)
                    std::fprintf(stderr, "%02X: %s / %s\n", v, h.head.c_str(), h.detail.c_str());
                CHECK(h.head.size() <= 34 && h.detail.size() <= 34);
            }
        }
    }
    s.currentScreen = ui::ScreenType::PHRASE;
    p.phrases[0].steps[0].note = Note{0, 4};
    const ui::ValueHint h = ui::value_hint(canvas, ui::ValueUnit::CHORD5, CH5_M9, s);
    CHECK(h.head.find("MINOR 9") != std::string::npos);
    CHECK(h.detail == "C-4 D#4 G-4 A#4 D-5");
    CHECK(ui::fx_value_unit(FX_CH5) == ui::ValueUnit::CHORD5);

    // The FX picker's text: at most 31 characters a line, and nothing the font draws blank.
    for (const auto& entry : ui::effect_descriptions())
        for (const std::string& line : entry)
            if (entry.front().rfind("CH5", 0) == 0 || entry.front().rfind("ARC", 0) == 0) {
                CHECK(line.size() <= 31);
                CHECK(line.find_first_of("';") == std::string::npos);
            }
}

int main() {
    write_media();
    write_file("chd_song.ptp", serialize_project(all_types_song(FX_CHD, 0x70, 0x1C, false)));
    test_voicings();
    test_every_type();
    test_table_on_synths();
    test_no_allocation();
    test_midi();
    test_hint_and_help();
    std::remove("chord_song.ptp");
    std::remove("chord_out.wav");
    std::puts("chords ok");
    return 0;
}
