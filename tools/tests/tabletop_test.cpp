// tabletop_test <sounds dir> <song.ptp>... — TABLETOP, on the real buttons. It plays what it shows, and
// it changes no other field of the song.
#include "common.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <random>

#include "songcore/drum_steps.h"
#include "songcore/project_io.h"
#include "tabletop/pattern_view.h"
#include "tabletop/rig.h"
#include "ui/button_mapper.h"
#include "ui/input_dispatcher.h"
#include "ui/layout.h"
#include "ui/std_filesystem.h"

using songcore::FxSlot;
using songcore::InstrumentType;
using songcore::Note;
using songcore::PhraseStep;
using songcore::Project;
using namespace pt::ui;
namespace tt    = pt::tabletop;
namespace drums = synth::drums;

namespace {

std::string g_sounds, g_dir;

struct App {
    Rig                              r;
    AppState                         s;
    StdFileSystem                    fs{g_dir};
    std::unique_ptr<InputDispatcher> d;
    MapperState                      ms;
    ButtonMods                       held;
    uint64_t                         now = 100000;

    explicit App(const Project* song = nullptr) {
        r.host.set_app_root(g_sounds);
        r.host.new_project();
        if (song) r.load(*song);
        r.host.push_params();
        s.project = &r.host.edit_project();
        s.caps    = PlatformCaps::android(true);
        d         = std::make_unique<InputDispatcher>(s, r.host, fs);
    }

    Project&    p() { return r.host.edit_project(); }
    std::string blob() { return songcore::serialize_project(p()); }
    tt::DeviceView& view() { return s.tabletop.cursor(); }
    tt::Device&     drum() { return s.tabletop.rig.device[0]; }

    void event(Button b, bool down) {
        bool* f = b == Button::A ? &held.a : b == Button::B ? &held.b : b == Button::L_SHIFT ? &held.l
                : b == Button::R_SHIFT ? &held.r : b == Button::SELECT ? &held.select : nullptr;
        if (f) *f = down;
        now += 20;
        d->set_now(static_cast<long long>(now));
        r.host.poll();
        handle_button(ButtonEvent{b, down ? ButtonAction::PRESSED : ButtonAction::RELEASED, held}, *d, ms, now);
    }
    void tap(Button b) { event(b, true); event(b, false); }
    void chord(Button mod, Button b) { event(mod, true); tap(b); event(mod, false); }
    // R released first, so a mute stays.
    void latch(Button b) {
        event(Button::R_SHIFT, true);
        event(b, true);
        event(Button::R_SHIFT, false);
        event(b, false);
    }
    void a() { now += 1000; tap(Button::A); }

    void open() {
        s.currentScreen = ScreenType::PROJECT;
        s.projectCursor = {static_cast<int>(ProjectRow::TABLETOP), 1};
        a();
        CHECK(s.tabletop.open);
    }
    void close() {
        tap(Button::B);
        CHECK(!s.tabletop.open);
    }
    // A hit of the drum on pad `pad` on step `i`, by the buttons.
    void hit(int pad, int i) {
        view().row  = tt::Row::STEPS;
        view().pad  = pad;
        view().step = i;
        a();
    }

    float run(int blocks) {
        float out[512];
        float peak = 0;
        for (int i = 0; i < blocks; ++i) {
            if (i % 3 == 0) r.host.poll();
            r.engine->processLiveBlock(out, 256, 2, static_cast<float>(AudioEngine::SAMPLE_RATE));
            for (float v : out) peak = std::max(peak, std::fabs(v));
        }
        return peak;
    }
};

// ─── Only what it shows ──────────────────────────────────────────────────────────────────────────

bool fx_equal(const FxSlot& a, const FxSlot& b) { return a.type == b.type && a.value == b.value && a.off == b.off; }

// Copies into `expected` (the song as it was) every change TABLETOP may make, and says whether what is
// left equals the song as it is.
bool only_shown_changed(const Project& before, const Project& after, const tt::Rig& rig) {
    Project expected = before;
    const tt::Device& d = rig.device[0];
    bool ok = true;
    const auto fail = [&](const char* why, int a, int b) {
        std::printf("  not allowed: %s (%d, %d)\n", why, a, b);
        ok = false;
    };

    // Mutes are on the panel, and R+A moves all of them.
    for (size_t t = 0; t < after.tracks.size(); ++t) expected.tracks[t].mute = after.tracks[t].mute;
    expected.dryMute = after.dryMute;
    expected.reverbMute = after.reverbMute;
    expected.delayMute = after.delayMute;

    std::vector<bool> shownPhrase(after.phrases.size(), false);
    for (int i = 0; i < d.trackCount; ++i) {
        const size_t t = static_cast<size_t>(d.tracks[i]);
        const std::vector<int>&was = before.tracks[t].chainRefs, &is = after.tracks[t].chainRefs;
        // A new chain goes into an empty cell of a pattern.
        for (size_t row = 0; row < std::max(was.size(), is.size()); ++row) {
            const int w = row < was.size() ? was[row] : -1, n = row < is.size() ? is[row] : -1;
            if (w != n && (w != -1 || row >= tt::PATTERNS)) fail("song cell", static_cast<int>(t), static_cast<int>(row));
        }
        expected.tracks[t].chainRefs = is;
        for (int pattern = 0; pattern < tt::PATTERNS; ++pattern) {
            const int c = songcore::chain_at(after, static_cast<int>(t), pattern);
            if (c < 0) continue;
            const songcore::Chain &cw = before.chains[static_cast<size_t>(c)], &cn = after.chains[static_cast<size_t>(c)];
            for (size_t row = 0; row < cn.phraseRefs.size(); ++row) {
                if (cw.phraseRefs[row] != cn.phraseRefs[row] && cw.phraseRefs[row] != -1)
                    fail("chain row", c, static_cast<int>(row));
                if (cn.phraseRefs[row] >= 0) shownPhrase[static_cast<size_t>(cn.phraseRefs[row])] = true;
            }
            expected.chains[static_cast<size_t>(c)].phraseRefs = cn.phraseRefs;
        }
    }

    for (size_t id = 0; id < after.phrases.size(); ++id) {
        if (!shownPhrase[id]) continue;
        for (size_t i = 0; i < after.phrases[id].steps.size(); ++i) {
            const PhraseStep &w = before.phrases[id].steps[i], &n = after.phrases[id].steps[i];
            const int at = static_cast<int>(i), pid = static_cast<int>(id);
            // Only HIT commands come and go.
            for (size_t k = 0; k < w.fx.size(); ++k)
                if (!fx_equal(w.fx[k], n.fx[k]) && ((w.fx[k].type != songcore::FX_NONE && w.fx[k].type != songcore::FX_HIT) ||
                                                   (n.fx[k].type != songcore::FX_NONE && n.fx[k].type != songcore::FX_HIT)))
                    fail("command", pid, at);
            // The note is the drum machine's or nobody's.
            if (w.note != n.note || w.instrument != n.instrument || w.volume != n.volume) {
                if (songcore::step_has_note(w) && w.instrument != d.instrument) fail("another sound's note", pid, at);
                if (songcore::step_has_note(n) && n.instrument != d.instrument) fail("note of no device", pid, at);
            }
            expected.phrases[id].steps[i] = n;
        }
    }

    // A new device: a free slot becomes BOOM.
    if (d.instrument >= 0) {
        const size_t i = static_cast<size_t>(d.instrument);
        const songcore::Instrument& was = before.instruments[i];
        if (was.instrumentType != InstrumentType::BOOM &&
            after.instruments[i].instrumentType == InstrumentType::BOOM) {
            if (!songcore::instrument_is_free(was) || !songcore::instrument_has_default_name(was))
                fail("a slot in use", d.instrument, 0);
            expected.instruments[i].instrumentType   = InstrumentType::BOOM;
            expected.instruments[i].name             = after.instruments[i].name;
            expected.instruments[i].transposeEnabled = after.instruments[i].transposeEnabled;
        }
    }

    if (songcore::serialize_project(expected) != songcore::serialize_project(after)) {
        std::printf("  not allowed: another field changed\n");
        ok = false;
    }
    return ok;
}

// The checker itself notices a change outside the panel.
void test_checker() {
    App a;
    a.open();
    a.hit(0, 0);
    const Project before = a.p();
    Project bad = before;
    bad.tempo = 99;
    std::printf("(two refusals expected)\n");
    CHECK(!only_shown_changed(before, bad, a.s.tabletop.rig));
    bad = before;
    bad.phrases[200].steps[3].volume = 1;
    CHECK(!only_shown_changed(before, bad, a.s.tabletop.rig));
    std::printf("ok: the checker sees a change the tabletop may not make\n");
}

// Every button the popup takes, pressed at random.
void mash(App& a, unsigned seed, int presses) {
    std::mt19937 rng(seed);
    const Button way[] = {Button::DPAD_UP, Button::DPAD_DOWN, Button::DPAD_LEFT, Button::DPAD_RIGHT};
    for (int i = 0; i < presses; ++i) {
        a.now += rng() % 400;
        switch (rng() % 12) {
            case 0: case 1: case 2: a.tap(way[rng() % 4]); break;
            case 3: case 4: case 5: a.tap(Button::A); break;
            case 6: a.chord(Button::A, rng() % 2 ? Button::B : Button::START); break;
            case 7: a.chord(Button::A, way[rng() % 4]); break;
            case 8: a.chord(Button::B, way[rng() % 4]); break;
            case 9: a.chord(Button::L_SHIFT, rng() % 2 ? Button::START : Button::R_SHIFT); break;
            case 10:
                if (rng() % 2) a.latch(rng() % 2 ? Button::A : Button::B);
                else a.chord(Button::R_SHIFT, way[rng() % 4]);
                break;
            default: if (rng() % 4 == 0) a.tap(Button::START); a.run(2); break;
        }
        CHECK(a.s.tabletop.open);
    }
}

// Every pattern cell of the first `tracks` tracks filled: notes of other sounds, drum hits and commands.
Project busy_song(int tracks, unsigned seed) {
    App a;
    a.r.host.set_instrument_type(0, InstrumentType::BOOM, false);
    a.r.host.set_instrument_type(1, InstrumentType::ACID, false);
    Project p = a.p();
    std::mt19937 rng(seed);
    const int commands[] = {songcore::FX_HIT, songcore::FX_VOLUME, songcore::FX_CHA, songcore::FX_KILL,
                            songcore::FX_HOP, songcore::FX_GRV, songcore::FX_REPEAT};
    int next = 0;
    for (int t = 0; t < tracks; ++t) {
        p.tracks[static_cast<size_t>(t)].chainRefs.assign(10, -1);
        for (int row = 0; row < 10; ++row) {   // two rows below the patterns, to stay as they are
            if (rng() % 3 == 0) continue;
            p.tracks[static_cast<size_t>(t)].chainRefs[static_cast<size_t>(row)] = next;
            p.chains[static_cast<size_t>(next)].phraseRefs[0] = next;
            p.chains[static_cast<size_t>(next)].transposeValues[0] = static_cast<int>(rng() % 3);
            for (PhraseStep& s : p.phrases[static_cast<size_t>(next)].steps) {
                if (rng() % 3 == 0) {
                    s.note       = Note{static_cast<int>(rng() % 12), 4};
                    s.instrument = t < 3 && rng() % 4 ? 0 : 1;
                    s.volume     = static_cast<int>(rng() % 128);
                }
                for (FxSlot& f : s.fx)
                    if (rng() % 4 == 0)
                        f = FxSlot{commands[rng() % 7], static_cast<int>(rng() % 256), rng() % 8 == 0};
            }
            ++next;
        }
    }
    return p;
}

void test_only_shown(const std::vector<std::string>& songs) {
    std::vector<std::pair<std::string, Project>> all;
    {
        App a;
        all.emplace_back("a new song", a.p());
    }
    all.emplace_back("every track busy", busy_song(8, 1));
    all.emplace_back("four tracks busy", busy_song(4, 2));
    all.emplace_back("one track busy", busy_song(1, 3));
    for (const std::string& path : songs) {
        App a;
        all.emplace_back(path, a.r.open(path));
    }
    for (const auto& song : all) {
        int changed = 0;
        for (unsigned seed = 1; seed <= 4; ++seed) {
            App a(&song.second);
            const std::string start = a.blob();
            a.open();
            CHECK(a.blob() == start);   // opening writes nothing
            const Project before = a.p();
            mash(a, seed, 1500);
            CHECK(only_shown_changed(before, a.p(), a.s.tabletop.rig));
            changed += a.blob() != start;
        }
        std::printf("ok: %s: only what the panel shows changed (%d of 4 runs wrote)\n", song.first.c_str(), changed);
    }
}

// ─── What a press does ───────────────────────────────────────────────────────────────────────────

constexpr int PAD_BD = 0, PAD_SD = 1, PAD_CH = 4;

int mask_at(App& a, int i) {
    int mask = 0;
    for (int t = 0; t < a.drum().trackCount; ++t)
        if (const PhraseStep* s = tt::find_step(a.p(), a.drum().tracks[t], a.view().pattern, i))
            mask |= songcore::drum_step_mask(*s, a.drum().instrument);
    return mask;
}

void test_new_song() {
    App a;
    const std::string empty = a.blob();
    a.open();
    a.close();
    CHECK(a.blob() == empty);

    a.open();
    CHECK(a.drum().instrument < 0 && a.drum().trackCount == 3);   // tracks, no instrument yet
    a.close();
}

void test_groups() {
    App a;
    a.open();
    a.hit(PAD_BD, 0);
    a.hit(PAD_SD, 0);
    a.hit(PAD_CH, 0);
    CHECK(a.drum().instrument >= 0 && a.drum().trackCount == 3);
    CHECK(a.drum().tracks[0] == 0 && a.drum().tracks[1] == 1 && a.drum().tracks[2] == 2);
    CHECK(mask_at(a, 0) == ((1 << drums::BD) | (1 << drums::SD) | (1 << drums::CH)));
    for (int t = 0; t < 3; ++t) {
        const PhraseStep* s = tt::find_step(a.p(), t, 0, 0);
        CHECK(s && s->note.pitch == (t == 0 ? drums::BD : t == 1 ? drums::SD : drums::CH));
        CHECK(s->volume == songcore::BOOM_PLAIN_VOLUME);
    }
    const songcore::Instrument& ins = a.p().instruments[static_cast<size_t>(a.drum().instrument)];
    CHECK(ins.instrumentType == InstrumentType::BOOM && ins.name == "BOOM" && !ins.transposeEnabled);
    // The same song opened again reads the same devices.
    a.close();
    const tt::Device first = a.drum();
    a.open();
    CHECK(a.drum().instrument == first.instrument && a.drum().trackCount == 3 && a.drum().tracks[2] == 2);
    std::printf("ok: the kick, the snare and the hats take one track each\n");
}

void test_refusals() {
    App a;
    a.open();
    a.hit(PAD_BD, 0);
    const int id = a.drum().instrument;
    PhraseStep* s = tt::make_step(a.p(), 0, 0, 1);
    s->fx[1] = FxSlot{songcore::FX_CHA, 0x40, false};
    a.hit(PAD_BD, 1);
    CHECK(s->note.pitch == drums::BD && s->instrument == id && s->fx[1].type == songcore::FX_CHA);
    a.hit(PAD_BD, 1);
    CHECK(!songcore::step_has_note(*s) && s->fx[1].type == songcore::FX_CHA && s->fx[1].value == 0x40);

    // Another sound's note stays.
    s = tt::make_step(a.p(), 0, 0, 2);
    s->note = Note{0, 4};
    s->instrument = 5;
    std::string before = a.blob();
    a.hit(PAD_BD, 2);
    CHECK(a.blob() == before && a.s.statusMessage == "STEP HAS ANOTHER SOUND");

    // No free command column: the third group has seven drums, so eight commands' worth never fits.
    s = tt::make_step(a.p(), 2, 0, 3);
    for (FxSlot& f : s->fx) f = FxSlot{songcore::FX_VOLUME, 0x40, false};
    a.hit(PAD_CH, 3);
    before = a.blob();
    a.hit(PAD_CH + 1, 3);   // the open hat would need a HIT
    CHECK(a.blob() == before && a.s.statusMessage == "STEP FULL, NO FREE FX COLUMN");

    // No free track: every track plays the synth, none the drum machine.
    Project full = busy_song(8, 7);
    for (songcore::Phrase& ph : full.phrases)
        for (PhraseStep& step : ph.steps)
            if (songcore::step_has_note(step)) step.instrument = 1;
    App b(&full);
    b.open();
    before = b.blob();
    for (int i = 0; i < 16; ++i) b.hit(PAD_CH, i);
    CHECK(b.drum().trackCount == 0 && b.blob() == before && b.s.statusMessage == "NO FREE TRACK");
    std::printf("ok: a refused step writes nothing\n");
}

// START plays the pattern in LIVE mode, R+B mutes one of the three, STOP gives SONG its mode back.
void test_playing() {
    App a;
    a.open();
    for (int i = 0; i < 16; i += 4) a.hit(PAD_BD, i);
    a.run(400);   // the auditions end
    a.tap(Button::START);
    CHECK(a.r.host.is_playing() && a.r.host.live_mode());
    CHECK(a.run(200) > 0.01f);
    CHECK(a.r.host.playheads(0).songRow == 0);
    // A track with no chain at START plays once it has one.
    a.view().pad = PAD_CH;
    a.latch(Button::A);   // the hats alone
    a.run(100);
    for (int i = 0; i < 16; i += 2) a.hit(PAD_CH, i);
    a.run(400);
    CHECK(a.run(400) > 0.001f);
    CHECK(a.r.host.playheads(2).songRow == 0);
    a.latch(Button::B);   // the hats muted too
    a.run(400);
    CHECK(a.run(200) < 0.0001f);
    a.chord(Button::L_SHIFT, Button::R_SHIFT);
    CHECK(a.run(400) > 0.01f);
    a.tap(Button::START);
    CHECK(!a.r.host.is_playing() && !a.r.host.live_mode());
    a.close();

    // Closed while playing, the pattern goes on.
    a.open();
    a.tap(Button::START);
    a.close();
    CHECK(a.r.host.is_playing() && a.r.host.live_mode());

    // The same notes, rendered from the song.
    a.r.host.stop();
    const Project song = a.p();
    Rig r;
    r.host.set_app_root(g_sounds);
    r.load(song);
    r.host.load_media("");
    CHECK(audible(r.render(song)));
    std::printf("ok: START, mute and STOP\n");
}

// ─── Screens ─────────────────────────────────────────────────────────────────────────────────────

std::string g_shots;

// The frame as the app draws it, as a PPM file.
void shot(App& a, const std::string& name) {
    if (g_shots.empty()) return;
    for (const Theme& theme : theme_builtins()) {
        if (theme.name != "BLUE" && theme.name != "PHOSPHOR" && theme.name != "AMBER") continue;
        a.s.theme = theme;
        a.s.isPlaying = a.r.host.is_playing();
        for (int t = 0; t < 8; ++t) {
            const songcore::PlaybackPosition at = a.r.host.playheads(t);
            a.s.playheads[t] = {at.songRow, at.chainId, at.chainRow, at.phraseId, at.phraseStep};
            const songcore::LiveSlot q = a.r.host.live_queue(t);
            a.s.liveQueue[t] = {q.targetRow, q.stop, q.immediate, q.armed()};
        }
        TrackerLayout layout;
        Canvas        canvas;
        layout.draw(canvas, a.s);
        std::ofstream f(g_shots + "/" + name + "-" + theme.name + ".ppm", std::ios::binary);
        f << "P6\n640 480\n255\n";
        for (int i = 0; i < 640 * 480; ++i) {
            const uint32_t p = canvas.pixels()[i];
            const char rgb[3] = {static_cast<char>(p >> 16), static_cast<char>(p >> 8), static_cast<char>(p)};
            f.write(rgb, 3);
        }
    }
}

// A beat on the drum machine, then each screen.
void beat(App& a) {
    for (int i = 0; i < 16; i += 4) a.hit(PAD_BD, i);
    for (int i = 4; i < 16; i += 8) a.hit(PAD_SD, i);
    for (int i = 2; i < 16; i += 2) a.hit(PAD_CH, i);
    a.hit(PAD_CH + 1, 14);
}

void shots() {
    App a;
    a.s.currentScreen = ScreenType::PROJECT;
    a.s.projectCursor = {static_cast<int>(ProjectRow::TABLETOP), 1};
    shot(a, "01-project-row");
    a.open();
    shot(a, "02-drum-empty");
    beat(a);
    a.view().pad = PAD_BD;
    a.view().step = 4;
    a.run(400);
    a.tap(Button::START);
    a.run(150);
    shot(a, "03-drum-playing");
    a.view().row = tt::Row::PADS;
    a.view().pad = PAD_CH;
    a.latch(Button::B);
    shot(a, "04-drum-pad-muted");
    a.s.helpFull = true;
    shot(a, "05-drum-help");
}

}  // namespace

int main(int argc, char** argv) {
    if (argc > 2 && std::strcmp(argv[1], "--shots") == 0) {
        g_shots = argv[2];
        argv += 2;
        argc -= 2;
    }
    if (argc < 2) {
        std::fprintf(stderr, "usage: tabletop_test <sounds dir> [song.ptp]...\n");
        return 2;
    }
    g_sounds = argv[1];
    g_dir    = (std::filesystem::temp_directory_path() / "pt_tabletop_test").string();
    std::filesystem::remove_all(g_dir);
    std::filesystem::create_directories(g_dir);
    test_checker();
    test_new_song();
    test_groups();
    test_refusals();
    test_playing();
    test_only_shown(std::vector<std::string>(argv + 2, argv + argc));
    if (!g_shots.empty()) shots();
    std::filesystem::remove_all(g_dir);
    return 0;
}
