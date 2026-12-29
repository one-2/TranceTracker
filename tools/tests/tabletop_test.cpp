// tabletop_test <sounds dir> <song.ptp>... — TABLETOP, on the real buttons. It plays what it shows, and
// it changes no other field of the song.
#include "common.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <random>
#include <set>

#include "songcore/drum_steps.h"
#include "songcore/project_io.h"
#include "tabletop/pattern_view.h"
#include "tabletop/rig.h"
#include "tabletop/synth.h"
#include "tabletop/state.h"
#include "ui/button_mapper.h"
#include "ui/engine_feed.h"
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
    // The song without the table.
    std::string music() {
        Project copy  = p();
        copy.tabletop = {};
        return songcore::serialize_project(copy);
    }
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

    // The table.
    void open_table() {
        s.currentScreen = ScreenType::PROJECT;
        s.projectCursor = {static_cast<int>(ProjectRow::TABLETOP), 1};
        a();
        CHECK(s.tabletop.open && s.tabletop.screen == tt::Screen::TABLE);
    }
    // The table's first device: the drum machine, where the song has room for one.
    void open() {
        open_table();
        s.tabletop.cell = s.tabletop.device = 0;
        a();
        CHECK(s.tabletop.panel());
    }
    // B to the table, B out.
    void close() {
        for (int i = 0; i < 3 && s.tabletop.open; ++i) tap(Button::B);
        CHECK(!s.tabletop.open);
    }
    // A on the table's ADD place, then on the shelf's device.
    bool place(tt::DeviceKind kind) {
        while (s.tabletop.screen != tt::Screen::TABLE) tap(Button::B);
        s.tabletop.cell = tt::table_count(s.tabletop.rig) - 1;
        a();
        CHECK(s.tabletop.screen == tt::Screen::SHELF);
        const int tab = kind == tt::DeviceKind::DRUM ? 0 : 1;
        while (s.tabletop.tab != tab) tap(Button::DPAD_RIGHT);
        tt::DeviceKind list[tt::KIND_COUNT];
        const int      n = tt::shelf_list(tab, this->s.caps.midi, list);
        int            want = -1;
        for (int i = 0; i < n; ++i)
            if (list[i] == kind) want = i;
        CHECK(want >= 0);
        while (s.tabletop.item != want) tap(Button::DPAD_DOWN);
        const int count = s.tabletop.rig.count;
        a();
        return s.tabletop.rig.count == count + 1;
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
bool only_shown_changed(const Project& before, const Project& after, const tt::Rig& rig,
                        const std::vector<tt::Device>& devices) {
    Project expected = before;
    bool ok = true;
    const auto fail = [&](const char* why, int a, int b) {
        std::printf("  not allowed: %s (%d, %d)\n", why, a, b);
        ok = false;
    };

    // Mutes are on the panel, and R+A moves all of them.
    for (size_t t = 0; t < after.tracks.size(); ++t) expected.tracks[t].mute = after.tracks[t].mute;
    expected.tabletop = after.tabletop;   // the table and its cables
    expected.dryMute = after.dryMute;
    expected.reverbMute = after.reverbMute;
    expected.delayMute = after.delayMute;

    // The desk: every track's fader and MIX, and REV, DEL and PAN of each strip's instrument.
    for (size_t t = 0; t < after.tracks.size(); ++t) expected.tracks[t].volume = after.tracks[t].volume;
    expected.masterVolume = after.masterVolume;
    std::vector<int> strips;
    for (int t = 0; t < tt::STRIPS; ++t)
        for (const Project* song : {&before, &after})
            for (const tt::Rig& table : {rig, tt::Rig{}}) strips.push_back(tt::strip_instrument(*song, table, t));
    for (const tt::Device& d : devices) strips.push_back(d.instrument);
    for (const int id : strips) {
        if (id < 0) continue;
        const size_t i = static_cast<size_t>(id);
        expected.instruments[i].reverbSend = after.instruments[i].reverbSend;
        expected.instruments[i].delaySend  = after.instruments[i].delaySend;
        expected.instruments[i].pan        = after.instruments[i].pan;
    }

    // Which panels show each phrase. A phrase no chain had may be taken by any, written and, by a
    // shorter length, let go again.
    std::vector<std::set<size_t>> shown(after.phrases.size());
    std::vector<bool>             unused(after.phrases.size(), true);
    for (const songcore::Chain& c : before.chains)
        for (const int ref : c.phraseRefs)
            if (ref >= 0) unused[static_cast<size_t>(ref)] = false;
    for (size_t id = 0; id < shown.size(); ++id)
        if (unused[id] && tt::phrase_is_fresh(before.phrases[id]))
            for (size_t k = 0; k < devices.size(); ++k) shown[id].insert(k);

    for (size_t k = 0; k < devices.size(); ++k) {
        const tt::Device& d = devices[k];
        for (int i = 0; i < d.trackCount; ++i) {
            const size_t t = static_cast<size_t>(d.tracks[i]);
            const std::vector<int>&was = before.tracks[t].chainRefs, &is = after.tracks[t].chainRefs;
            // A new chain goes into an empty cell of a pattern.
            for (size_t row = 0; row < std::max(was.size(), is.size()); ++row) {
                const int w = row < was.size() ? was[row] : -1, n = row < is.size() ? is[row] : -1;
                if (w != n && (w != -1 || row >= tt::PATTERNS))
                    fail("song cell", static_cast<int>(t), static_cast<int>(row));
            }
            expected.tracks[t].chainRefs = is;
            for (int pattern = 0; pattern < tt::PATTERNS; ++pattern) {
                const int c = songcore::chain_at(after, static_cast<int>(t), pattern);
                if (c < 0) continue;
                const songcore::Chain &cw = before.chains[static_cast<size_t>(c)],
                                      &cn = after.chains[static_cast<size_t>(c)];
                for (size_t row = 0; row < cn.phraseRefs.size(); ++row) {
                    // Length adds rows and takes rows off; it does not swap the phrase of one.
                    if (cw.phraseRefs[row] != cn.phraseRefs[row] && cw.phraseRefs[row] != -1 &&
                        cn.phraseRefs[row] != -1)
                        fail("chain row", c, static_cast<int>(row));
                    if (cn.phraseRefs[row] >= 0) shown[static_cast<size_t>(cn.phraseRefs[row])].insert(k);
                    if (cw.phraseRefs[row] >= 0) shown[static_cast<size_t>(cw.phraseRefs[row])].insert(k);
                }
                expected.chains[static_cast<size_t>(c)].phraseRefs = cn.phraseRefs;
            }
        }
    }

    for (size_t id = 0; id < after.phrases.size(); ++id) {
        if (shown[id].empty()) continue;
        // BOOM's panel shows HIT; a synth's shows LEG (the slide) and OFF. All show HOP 00.
        bool drum = false, synth = false;
        std::vector<int> instruments;
        for (const size_t k : shown[id]) {
            (devices[k].kind == tt::DeviceKind::DRUM ? drum : synth) = true;
            instruments.push_back(devices[k].instrument);
        }
        const auto mine = [&](int instrument) {
            return std::find(instruments.begin(), instruments.end(), instrument) != instruments.end();
        };
        for (size_t i = 0; i < after.phrases[id].steps.size(); ++i) {
            const PhraseStep &w = before.phrases[id].steps[i], &n = after.phrases[id].steps[i];
            const int at = static_cast<int>(i), pid = static_cast<int>(id);
            const auto shownFx = [&](const FxSlot& f, bool writes) {
                return f.type == songcore::FX_NONE || (drum && f.type == songcore::FX_HIT) ||
                       (synth && f.type == songcore::FX_LEG && (!writes || (f.value == 0 && !f.off))) ||
                       (f.type == songcore::FX_HOP && f.value == 0 && !f.off);
            };
            for (size_t k = 0; k < w.fx.size(); ++k)
                if (!fx_equal(w.fx[k], n.fx[k]) && (!shownFx(w.fx[k], false) || !shownFx(n.fx[k], true)))
                    fail("command", pid, at);
            // The note is one of the panel's own or nobody's.
            if (w.note != n.note || w.instrument != n.instrument || w.volume != n.volume) {
                const PhraseStep none;
                if (songcore::step_has_note(w) && !mine(w.instrument)) fail("another sound's note", pid, at);
                if (songcore::step_has_note(n) && !mine(n.instrument)) fail("note of no device", pid, at);
                if (!songcore::step_has_note(n)) {
                    const bool off = synth && songcore::note_is_off(n.note);
                    // Taking a note off leaves the columns as a new step has them; an OFF only sets the note.
                    const bool reset = n.instrument == none.instrument && n.volume == none.volume;
                    const bool kept  = n.instrument == w.instrument && n.volume == w.volume;
                    if ((n.note != none.note && !off) || (!reset && !(kept && !songcore::step_has_note(w))))
                        fail("values without a note", pid, at);
                }
            }
            expected.phrases[id].steps[i] = n;
        }
    }

    // A new device: a free slot becomes its type. A knob sets a value of its own kind.
    for (const tt::Device& d : devices) {
        if (d.instrument < 0) continue;
        const size_t i = static_cast<size_t>(d.instrument);
        const songcore::Instrument& was = before.instruments[i];
        const songcore::Instrument& is  = after.instruments[i];
        const InstrumentType type = tt::kind_def(d.kind).type;
        const bool made = tt::instrument_in_use(is) && !tt::instrument_in_use(was);
        if (made) {
            if (is.instrumentType != type) fail("a slot of the wrong type", d.instrument, 0);
            expected.instruments[i].instrumentType   = is.instrumentType;
            expected.instruments[i].name             = is.name;
            expected.instruments[i].transposeEnabled = is.transposeEnabled;
        } else if (was.instrumentType != is.instrumentType) {
            fail("a slot in use", d.instrument, 0);
        }
        if (const synth::va::Engine* e = tt::engine_of(d.kind)) {
            const std::string key = e->key();
            const auto patch = is.va.find(key);
            if (patch == is.va.end()) expected.instruments[i].va.erase(key);
            else {
                const auto had = was.va.find(key);
                if (patch->second.preset != (had == was.va.end() ? 0 : had->second.preset))
                    fail("preset", d.instrument, 0);
                expected.instruments[i].va[key] = patch->second;
            }
            continue;
        }
        for (int k = 0; k < tt::knob_count(d.kind); ++k)
            tt::set_knob(expected.instruments[i], d.kind, k, tt::knob_at(is, d.kind, k).value);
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
    std::printf("(four refusals expected)\n");
    const std::vector<tt::Device> on(a.s.tabletop.rig.device, a.s.tabletop.rig.device + a.s.tabletop.rig.count);
    CHECK(!only_shown_changed(before, bad, a.s.tabletop.rig, on));
    bad = before;
    bad.phrases[200].steps[3].volume = 1;
    CHECK(!only_shown_changed(before, bad, a.s.tabletop.rig, on));
    bad = before;
    bad.phrases[0].steps[3].fx[0] = FxSlot{songcore::FX_HOP, 4, false};
    CHECK(!only_shown_changed(before, bad, a.s.tabletop.rig, on));
    bad = before;
    bad.instruments[50].pan = 1;   // no strip has it
    CHECK(!only_shown_changed(before, bad, a.s.tabletop.rig, on));
    std::printf("ok: the checker sees a change the tabletop may not make\n");
}

// Every device that has been on the table, with the tracks and the instrument it had.
void remember(const tt::Rig& rig, std::vector<tt::Device>& seen) {
    for (int k = 0; k < rig.count; ++k) {
        const tt::Device& d = rig.device[k];
        const bool had = std::any_of(seen.begin(), seen.end(), [&](const tt::Device& o) {
            return o.kind == d.kind && o.instrument == d.instrument && o.trackCount == d.trackCount &&
                   std::equal(o.tracks, o.tracks + tt::MAX_DEVICE_TRACKS, d.tracks);
        });
        if (!had) seen.push_back(d);
    }
}

// Every button the popup takes, pressed at random.
void mash(App& a, unsigned seed, int presses, std::vector<tt::Device>& seen) {
    std::mt19937 rng(seed);
    const Button way[] = {Button::DPAD_UP, Button::DPAD_DOWN, Button::DPAD_LEFT, Button::DPAD_RIGHT};
    for (int i = 0; i < presses; ++i) {
        a.now += rng() % 400;
        remember(a.s.tabletop.rig, seen);
        // The table's places are few: now and then, jump to a screen.
        if (rng() % 60 == 0) {
            while (a.s.tabletop.screen != tt::Screen::TABLE) a.tap(Button::B);
            a.s.tabletop.cell = static_cast<int>(rng() % static_cast<unsigned>(tt::table_count(a.s.tabletop.rig)));
            a.a();
        }
        if (rng() % 25 == 0 && a.s.tabletop.screen != tt::Screen::TABLE) a.tap(Button::B);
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
        remember(a.s.tabletop.rig, seen);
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
        size_t most = 0;
        for (unsigned seed = 1; seed <= 6; ++seed) {
            App a(&song.second);
            const std::string start = a.blob();
            a.open_table();
            CHECK(a.blob() == start);   // opening writes nothing
            const Project before = a.p();
            std::vector<tt::Device> seen;
            mash(a, seed, 2500, seen);
            CHECK(only_shown_changed(before, a.p(), a.s.tabletop.rig, seen));
            changed += a.blob() != start;
            most = std::max(most, seen.size());
        }
        std::printf("ok: %s: only what the panel shows changed (%d of 6 runs wrote, up to %zu devices)\n",
                    song.first.c_str(), changed, most);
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
    CHECK(a.s.tabletop.rig.count == 3 && a.drum().kind == tt::DeviceKind::DRUM);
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

    // No free track: every track plays the synth, so there is no drum machine and none can be added.
    Project full = busy_song(8, 7);
    for (songcore::Phrase& ph : full.phrases)
        for (PhraseStep& step : ph.steps)
            if (songcore::step_has_note(step)) step.instrument = 1;
    App b(&full);
    b.open_table();
    before = b.blob();
    // The pool's BOOM stands there with no track; ACID has the one it plays.
    CHECK(b.s.tabletop.rig.count == 2 && b.drum().trackCount == 0);
    CHECK(b.s.tabletop.rig.device[1].kind == tt::DeviceKind::ACID && b.s.tabletop.rig.device[1].trackCount == 1);
    b.a();
    CHECK(b.s.tabletop.panel());
    for (int i = 0; i < 16; ++i) b.hit(PAD_CH, i);
    CHECK(b.blob() == before && b.s.statusMessage == "NO FREE TRACK");
    b.tap(Button::B);
    CHECK(!b.place(tt::DeviceKind::DRUM) && b.s.statusMessage == "NEEDS 3 FREE TRACKS");
    CHECK(!b.place(tt::DeviceKind::MONO) && b.s.statusMessage == "NO FREE TRACK");
    CHECK(b.blob() == before);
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

// ─── Patterns and length ─────────────────────────────────────────────────────────────────────────

void on_length(App& a) {
    a.view().row  = tt::Row::PATTERN;
    a.view().slot = tt::SLOT_LENGTH;
}
void shorter(App& a) { a.chord(Button::A, Button::DPAD_LEFT); }
void longer(App& a) { a.chord(Button::A, Button::DPAD_RIGHT); }
void longer16(App& a) { a.chord(Button::A, Button::DPAD_UP); }
void shorter16(App& a) { a.chord(Button::A, Button::DPAD_DOWN); }

int length_of(App& a, int track, int pattern) { return tt::cell_length(a.p(), track, pattern); }

void test_length() {
    App a;
    a.open();
    a.hit(PAD_BD, 0);
    a.hit(PAD_BD, 4);
    CHECK(length_of(a, 0, 0) == 16);
    on_length(a);
    shorter(a);
    CHECK(length_of(a, 0, 0) == 15);
    CHECK(tt::find_step(a.p(), 0, 0, 15)->fx[0].type == songcore::FX_HOP);
    CHECK(songcore::chain_at(a.p(), 1, 0) < 0);   // a track with no hit gets no chain
    longer16(a);
    CHECK(length_of(a, 0, 0) == 31);
    CHECK(tt::find_step(a.p(), 0, 0, 15)->fx[0].type == songcore::FX_NONE);
    shorter16(a);
    shorter16(a);
    CHECK(length_of(a, 0, 0) == 1);
    shorter(a);
    CHECK(length_of(a, 0, 0) == 1);
    for (int i = 0; i < 5; ++i) longer16(a);
    CHECK(length_of(a, 0, 0) == 64);
    longer(a);
    CHECK(length_of(a, 0, 0) == 64);

    // A hit on the last page stays through a shorter length.
    for (int i = 0; i < 4; ++i) a.chord(Button::B, Button::DPAD_RIGHT);
    CHECK(a.view().page == 3 && a.s.tabletop.open);
    a.hit(PAD_BD, 5);
    CHECK(mask_at(a, 53) == 1 << drums::BD);
    on_length(a);
    a.chord(Button::A, Button::B);
    CHECK(length_of(a, 0, 0) == 16 && a.view().page == 0);
    for (int i = 0; i < 3; ++i) longer16(a);
    CHECK(length_of(a, 0, 0) == 64 && mask_at(a, 53) == 1 << drums::BD);

    // Past the end, nothing is written.
    a.chord(Button::A, Button::B);
    for (int i = 0; i < 8; ++i) shorter(a);
    std::string before = a.blob();
    a.hit(PAD_BD, 10);
    CHECK(a.blob() == before && a.s.statusMessage == "STEP IS PAST THE END");

    // The pattern loops at its length: eight steps play, never the ninth.
    a.run(400);
    a.tap(Button::START);
    int top = 0;
    for (int i = 0; i < 600; ++i) {
        a.run(1);
        top = std::max(top, a.r.host.playheads(0).phraseStep);
    }
    CHECK(top == 7);
    a.tap(Button::START);

    // A new chain takes the machine's length.
    a.chord(Button::B, Button::DPAD_UP);
    CHECK(a.view().pattern == 1);
    on_length(a);
    longer16(a);
    CHECK(length_of(a, 0, 1) == 32);
    a.hit(PAD_SD, 4);
    CHECK(length_of(a, 1, 1) == 32 && mask_at(a, 4) == 1 << drums::SD);

    // A HOP of the user's own is left alone, and so is a full step.
    PhraseStep* s = tt::make_step(a.p(), 0, 2, 9);
    s->fx[0] = FxSlot{songcore::FX_HOP, 4, false};
    a.chord(Button::B, Button::DPAD_UP);
    on_length(a);
    before = a.blob();
    shorter(a);
    CHECK(a.blob() == before && a.s.statusMessage == "PHRASE HAS ITS OWN HOP");
    s = tt::make_step(a.p(), 0, 3, 15);
    for (FxSlot& f : s->fx) f = FxSlot{songcore::FX_VOLUME, 0x40, false};
    a.chord(Button::B, Button::DPAD_UP);
    on_length(a);
    before = a.blob();
    shorter(a);
    CHECK(a.blob() == before && a.s.statusMessage == "STEP FULL, NO FREE FX COLUMN");
    std::printf("ok: length 1 to 64, HOP 00 ends it, a shorter one keeps the notes\n");
}

// Runs until `track` plays SONG row `row`; returns the last step track 1 played before that.
int run_to_row(App& a, int track, int row) {
    int last = -1;
    for (int i = 0; i < 4000; ++i) {
        if (a.r.host.playheads(track).songRow == row) return last;
        const songcore::PlaybackPosition at = a.r.host.playheads(0);
        if (at.songRow == 0 && at.phraseStep >= 0) last = at.phraseStep;
        a.run(1);
    }
    CHECK(!"the queued pattern never started");
    return -1;
}

void test_queue() {
    App a;
    a.open();
    a.hit(PAD_BD, 0);
    a.chord(Button::B, Button::DPAD_UP);
    a.hit(PAD_CH, 2);
    a.chord(Button::B, Button::DPAD_DOWN);
    CHECK(a.view().pattern == 0 && a.s.tabletop.open && !a.r.host.is_playing());

    // Queued: it starts when the pattern ends.
    a.run(400);
    a.tap(Button::START);
    a.run(100);
    a.view().row  = tt::Row::PATTERN;
    a.view().slot = 1;
    a.a();
    CHECK(a.view().pattern == 1 && a.r.host.playheads(0).songRow == 0);
    CHECK(run_to_row(a, 2, 1) == 15);
    a.close();

    // Opened while the song plays, the panel shows the pattern that plays.
    a.open();
    CHECK(a.view().pattern == 1);
    a.tap(Button::START);

    // Stopped, START plays the pattern on the panel.
    a.tap(Button::START);
    a.run(100);
    CHECK(a.r.host.playheads(2).songRow == 1);
    std::printf("ok: a queued pattern waits for the end of this one\n");
}

// ─── ACID and MONO ───────────────────────────────────────────────────────────────────────────────

const PhraseStep* synth_step(App& a, int i) {
    return tt::find_step(a.p(), a.s.tabletop.rig.device[a.s.tabletop.device].tracks[0], a.view().pattern, i);
}

void on(App& a, tt::Row row, int step) {
    a.view().row  = row;
    a.view().step = step;
}

void test_synth() {
    App a;
    a.open();
    a.chord(Button::R_SHIFT, Button::DPAD_RIGHT);
    CHECK(a.s.tabletop.device == 1 && a.s.tabletop.rig.device[1].tracks[0] == 3);
    CHECK(a.s.tabletop.rig.device[2].tracks[0] == 4);

    // A note, an accent, a slide.
    on(a, tt::Row::STEPS, 0);
    a.a();
    const int id = a.s.tabletop.rig.device[1].instrument;
    CHECK(id >= 0 && a.p().instruments[static_cast<size_t>(id)].instrumentType == InstrumentType::ACID);
    CHECK(a.p().instruments[static_cast<size_t>(id)].transposeEnabled);
    CHECK(synth_step(a, 0)->note == songcore::note_from_midi(36) && synth_step(a, 0)->volume == 0x60);
    on(a, tt::Row::ACCENT, 0);
    a.a();
    on(a, tt::Row::SLIDE, 0);
    a.a();
    CHECK(synth_step(a, 0)->volume == 0x7F && synth_step(a, 0)->fx[0].type == songcore::FX_LEG);
    // A step without a note takes neither.
    std::string before = a.blob();
    on(a, tt::Row::ACCENT, 1);
    a.a();
    CHECK(a.blob() == before && a.s.statusMessage == "NO NOTE ON THIS STEP");

    // The pitch moves, and the next note takes it.
    on(a, tt::Row::STEPS, 0);
    a.chord(Button::A, Button::DPAD_UP);
    a.chord(Button::A, Button::DPAD_RIGHT);
    on(a, tt::Row::STEPS, 8);
    a.a();
    CHECK(songcore::note_to_midi(synth_step(a, 8)->note) == 49 && synth_step(a, 8)->volume == 0x60);

    // A knob changes the instrument.
    a.view().row  = tt::Row::KNOBS;
    a.view().knob = 1;
    a.chord(Button::A, Button::DPAD_UP);
    const synth::va::Engine& acid = synth::va::acid_engine();
    CHECK(songcore::va_value(a.p().instruments[static_cast<size_t>(id)], acid, 1) == acid.params[1].def + 16);
    a.chord(Button::A, Button::B);
    CHECK(songcore::va_value(a.p().instruments[static_cast<size_t>(id)], acid, 1) == acid.params[1].def);

    // Another sound's note stays.
    PhraseStep* s = tt::make_step(a.p(), 3, 0, 2);
    s->note = Note{0, 4};
    s->instrument = 9;
    before = a.blob();
    on(a, tt::Row::STEPS, 2);
    a.a();
    a.chord(Button::A, Button::B);
    CHECK(a.blob() == before && a.s.statusMessage == "STEP HAS ANOTHER SOUND");

    // MONO has its own instrument and track, and both play.
    a.chord(Button::R_SHIFT, Button::DPAD_RIGHT);
    on(a, tt::Row::STEPS, 4);
    a.a();
    const int mono = a.s.tabletop.rig.device[2].instrument;
    CHECK(mono >= 0 && mono != id && synth_step(a, 4)->volume == 0x7F);
    CHECK(synth_step(a, 4)->note == songcore::note_from_midi(48));
    a.run(600);
    a.tap(Button::START);
    CHECK(a.run(200) > 0.01f);
    a.latch(Button::A);   // MONO alone
    CHECK(!a.p().tracks[4].mute && a.p().tracks[3].mute);
    a.run(200);
    CHECK(a.run(800) > 0.01f);
    a.tap(Button::START);

    // The same devices are read from the song again.
    a.close();
    a.open();
    CHECK(a.s.tabletop.rig.device[1].instrument == id && a.s.tabletop.rig.device[1].tracks[0] == 3);
    CHECK(a.s.tabletop.rig.device[2].instrument == mono && a.s.tabletop.rig.device[2].tracks[0] == 4);
    std::printf("ok: ACID and MONO: notes, accent, slide and knobs go into the song\n");
}

void test_desk() {
    App a;
    a.open();
    a.hit(PAD_BD, 0);
    a.chord(Button::R_SHIFT, Button::DPAD_RIGHT);
    on(a, tt::Row::STEPS, 0);
    a.a();
    const int boom = a.s.tabletop.rig.device[0].instrument, acid = a.s.tabletop.rig.device[1].instrument;
    const auto ins = [&](int id) -> songcore::Instrument& { return a.p().instruments[static_cast<size_t>(id)]; };
    const auto way = [&](Button d) { a.chord(Button::A, d); };

    a.chord(Button::R_SHIFT, Button::DPAD_DOWN);
    CHECK(a.s.tabletop.desk() && a.s.tabletop.open && a.s.tabletop.strip == 0);
    // Up from the fader: MUTE, PAN, DEL, REV.
    for (int i = 0; i < 6; ++i) a.tap(Button::DPAD_UP);
    CHECK(a.s.tabletop.deskRow == tt::DeskRow::REV);
    way(Button::DPAD_UP);
    CHECK(ins(boom).reverbSend == 16 && ins(acid).reverbSend == 0);
    CHECK(tt::strip_instrument(a.p(), a.s.tabletop.rig, 2) == boom);   // the drum machine's three strips
    a.tap(Button::DPAD_DOWN);
    way(Button::DPAD_RIGHT);
    CHECK(ins(boom).delaySend == 1);
    a.tap(Button::DPAD_DOWN);
    for (int i = 0; i < 3; ++i) a.tap(Button::DPAD_RIGHT);
    way(Button::DPAD_LEFT);
    CHECK(ins(acid).pan == 0x7F && ins(boom).pan == 0x80);
    a.tap(Button::DPAD_DOWN);
    a.a();
    CHECK(a.p().tracks[3].mute && !a.p().tracks[0].mute);
    a.a();
    CHECK(!a.p().tracks[3].mute);
    a.tap(Button::DPAD_DOWN);
    way(Button::DPAD_DOWN);
    CHECK(a.p().tracks[3].volume == 0xEF && a.p().tracks[0].volume == 0xFF);
    for (int i = 0; i < 5; ++i) a.tap(Button::DPAD_RIGHT);
    CHECK(a.s.tabletop.strip == tt::STRIP_MIX);
    a.tap(Button::DPAD_UP);   // MIX has the fader only
    way(Button::DPAD_DOWN);
    CHECK(a.p().masterVolume == 0xEF);
    a.chord(Button::A, Button::B);
    CHECK(a.p().masterVolume == 0xFF);

    // A track with no sound has no knobs.
    a.tap(Button::DPAD_LEFT);
    for (int i = 0; i < 4; ++i) a.tap(Button::DPAD_UP);
    const std::string before = a.blob();
    way(Button::DPAD_UP);
    CHECK(a.blob() == before && a.s.statusMessage == "NO SOUND HERE");

    // The meters move while the desk is up, and MIX turned down is heard.
    EngineFeed feed;
    a.s.currentScreen = ScreenType::PROJECT;
    a.run(600);
    a.tap(Button::START);
    float meter = 0, mix = 0;
    for (int i = 0; i < 200; ++i) {
        a.run(1);
        a.s.isPlaying = true;
        feed.poll(*a.r.engine, a.r.host, a.s, static_cast<long long>(a.now += 70));
        meter = std::max(meter, a.s.trackPeaks[0]);
        mix   = std::max(mix, a.s.masterPeaks[0]);
    }
    CHECK(meter > 0.01f && mix > 0.01f);
    a.tap(Button::START);

    a.tap(Button::B);
    CHECK(a.s.tabletop.panel() && a.s.tabletop.open);
    a.close();
    std::printf("ok: the desk turns REV, DEL, PAN, MUTE, the faders and MIX\n");
}

// The table: add, take off and get back.
void test_table() {
    App a;
    const std::string empty = a.blob();
    a.open_table();
    CHECK(a.s.tabletop.rig.count == 3);
    CHECK(a.place(tt::DeviceKind::POLY));
    CHECK(a.s.tabletop.rig.count == 4 && a.s.tabletop.cell == 3 && a.s.tabletop.rig.device[3].tracks[0] == 5);
    CHECK(a.music() == empty && a.p().tabletop.present);   // on the table, not yet in the music
    // A note on it makes its instrument.
    a.a();
    CHECK(a.s.tabletop.panel());
    on(a, tt::Row::STEPS, 0);
    a.a();
    const int poly = a.s.tabletop.rig.device[3].instrument;
    CHECK(poly >= 0 && a.p().instruments[static_cast<size_t>(poly)].instrumentType == InstrumentType::POLY);
    CHECK(a.p().instruments[static_cast<size_t>(poly)].name == "POLY");
    // Taken off, its step stays; added again, it gets its track and its sound back.
    a.tap(Button::B);
    const std::string with = a.music();
    a.chord(Button::A, Button::B);
    CHECK(a.s.tabletop.rig.count == 3 && a.music() == with);
    CHECK(a.place(tt::DeviceKind::POLY));
    CHECK(a.s.tabletop.rig.device[3].instrument == poly && a.s.tabletop.rig.device[3].tracks[0] == 5);
    CHECK(a.music() == with);
    // Two tracks are left: no drum machine, two more synths, then none.
    CHECK(!a.place(tt::DeviceKind::DRUM) && a.s.statusMessage == "NEEDS 3 FREE TRACKS");
    CHECK(a.place(tt::DeviceKind::ACID) && a.place(tt::DeviceKind::FM));
    CHECK(!a.place(tt::DeviceKind::MACRO) && a.s.statusMessage == "NO FREE TRACK");
    CHECK(a.s.tabletop.rig.count == 6 && a.music() == with);
    // Two of one kind keep apart: the second ACID takes a slot of its own.
    int acids[2], n = 0;
    for (int k = 0; k < a.s.tabletop.rig.count; ++k)
        if (a.s.tabletop.rig.device[k].kind == tt::DeviceKind::ACID) {
            while (a.s.tabletop.screen != tt::Screen::TABLE) a.tap(Button::B);
            a.s.tabletop.cell = k;
            a.a();
            on(a, tt::Row::STEPS, 2);
            a.a();
            acids[n++] = a.s.tabletop.rig.device[k].instrument;
        }
    CHECK(n == 2 && acids[0] >= 0 && acids[1] >= 0 && acids[0] != acids[1]);
    std::printf("ok: devices go on the table and off it, and the song keeps their steps\n");
}

// Each kind of device: every knob and every lane, and nothing else of the song.
void test_every_kind() {
    for (int k = 0; k < tt::KIND_COUNT; ++k) {
        const tt::DeviceKind kind = static_cast<tt::DeviceKind>(k);
        App a;
        a.open_table();
        while (a.s.tabletop.rig.count > 0) {   // an empty table
            a.s.tabletop.cell = 0;
            a.chord(Button::A, Button::B);
        }
        const Project before = a.p();
        CHECK(a.place(kind));
        const int at = a.s.tabletop.rig.count - 1;
        a.a();
        CHECK(a.s.tabletop.panel() && a.s.tabletop.device == at);
        const tt::Device& d = a.s.tabletop.rig.device[at];
        if (kind == tt::DeviceKind::DRUM) {
            a.hit(PAD_BD, 0);
        } else {
            on(a, tt::Row::STEPS, 0);
            a.a();
            a.chord(Button::A, Button::DPAD_UP);
            on(a, tt::Row::SLIDE, 0);
            a.a();
        }
        CHECK(d.instrument >= 0);
        const songcore::Instrument& ins = a.p().instruments[static_cast<size_t>(d.instrument)];
        CHECK(ins.instrumentType == tt::kind_def(kind).type && ins.name == tt::kind_def(kind).name);
        int turned = 0;
        for (int i = 0; kind != tt::DeviceKind::DRUM && i < tt::knob_count(kind); ++i) {
            a.view().row  = tt::Row::KNOBS;
            a.view().knob = i;
            const int was = tt::knob_at(ins, kind, i).value;
            const tt::Field field = tt::knob_at(ins, kind, i).field;
            a.s.statusMessage.clear();
            a.chord(Button::A, Button::DPAD_RIGHT);
            if (tt::knob_at(ins, kind, i).value == was) a.chord(Button::A, Button::DPAD_LEFT);
            if (kind == tt::DeviceKind::MIDI) {
                // No CC picked: the knob says so and writes nothing.
                CHECK(tt::knob_at(ins, kind, i).value == was && a.s.statusMessage == "SET THE CC ON INSTRUMENT");
                continue;
            }
            CHECK(tt::knob_at(ins, kind, i).value != was);
            ++turned;
            if (field == tt::Field::FILTER) continue;   // CUT and RES need it on
            a.chord(Button::A, Button::B);
            CHECK(tt::knob_at(ins, kind, i).value == tt::knob_at(ins, kind, i).def);
        }
        std::vector<tt::Device> seen;
        remember(a.s.tabletop.rig, seen);
        CHECK(only_shown_changed(before, a.p(), a.s.tabletop.rig, seen));
        std::printf("ok: %s: a step and %d knobs, nothing else\n", tt::kind_def(kind).name, turned);
    }

    // CUT with the filter off writes nothing; a CC knob turns once INSTRUMENT has picked its CC.
    App a;
    a.open_table();
    CHECK(a.place(tt::DeviceKind::MACRO));
    a.a();
    a.view().row  = tt::Row::KNOBS;
    a.view().knob = 3;
    const std::string before = a.blob();
    a.chord(Button::A, Button::DPAD_UP);
    CHECK(a.blob() == before && a.s.statusMessage == "TURN FILT UP FIRST");
    a.view().knob = 2;
    a.chord(Button::A, Button::DPAD_RIGHT);
    const int id = a.s.tabletop.rig.device[a.s.tabletop.device].instrument;
    CHECK(a.p().instruments[static_cast<size_t>(id)].filterType == "lp");
    a.view().knob = 3;
    a.chord(Button::A, Button::DPAD_UP);
    CHECK(a.p().instruments[static_cast<size_t>(id)].filterCut == 16);

    App m;
    m.p().instruments[7].instrumentType   = InstrumentType::EXTERNAL;
    m.p().instruments[7].name             = "GEAR";
    m.p().instruments[7].midiCC[0].cc     = 74;
    m.open_table();
    CHECK(m.place(tt::DeviceKind::MIDI));
    CHECK(m.s.tabletop.rig.device[m.s.tabletop.device].instrument == 7);
    m.a();
    m.view().row  = tt::Row::KNOBS;
    m.view().knob = 0;
    m.chord(Button::A, Button::DPAD_RIGHT);
    CHECK(m.p().instruments[7].midiCC[0].value == 0);
    for (int i = 0; i < 9; ++i) m.chord(Button::A, Button::DPAD_UP);
    CHECK(m.p().instruments[7].midiCC[0].value == 127);
    m.chord(Button::A, Button::B);
    CHECK(m.p().instruments[7].midiCC[0].value == -1);
    std::printf("ok: a filter off and a CC not picked write nothing\n");
}

// The cables, and the table kept in the song.
void test_layout() {
    App a;
    a.open_table();
    CHECK(a.blob().find("\"tabletop\"") == std::string::npos);
    CHECK(a.place(tt::DeviceKind::FM));
    CHECK(a.p().tabletop.present && a.p().tabletop.devices.size() == 4 && a.p().tabletop.inputs.empty());
    CHECK(a.p().tabletop.devices[3].type == "FM" && a.p().tabletop.devices[3].instrument == -1);

    // FM's cable to input 1: the strips swap, and the notes stay where they are.
    a.chord(Button::R_SHIFT, Button::DPAD_RIGHT);
    CHECK(a.s.tabletop.screen == tt::Screen::CABLES);
    for (int i = 0; i < 5; ++i) a.tap(Button::DPAD_DOWN);
    a.a();
    for (int i = 0; i < 5; ++i) a.tap(Button::DPAD_UP);
    a.a();
    CHECK(a.s.tabletop.rig.input[0] == 5 && a.s.tabletop.rig.input[5] == 0);
    CHECK(a.p().tabletop.inputs == (std::vector<int>{5, 1, 2, 3, 4, 0, 6, 7}));
    // The desk's first strip is that track now.
    a.chord(Button::R_SHIFT, Button::DPAD_DOWN);
    a.s.tabletop.strip = 0;
    for (int i = 0; i < 4; ++i) a.tap(Button::DPAD_DOWN);
    a.chord(Button::A, Button::DPAD_DOWN);
    CHECK(a.p().tracks[5].volume == 0xEF && a.p().tracks[0].volume == 0xFF);
    a.a();
    a.tap(Button::DPAD_UP);
    a.a();
    CHECK(a.p().tracks[5].mute && !a.p().tracks[0].mute);
    a.close();

    // The file, read again, has the same table.
    const std::string blob = a.blob();
    const Project     back = songcore::parse_project(nlohmann::json::parse(blob));
    CHECK(back.tabletop == a.p().tabletop);
    App b(&back);
    b.open_table();
    CHECK(b.s.tabletop.rig.count == 4 && b.s.tabletop.rig.input[0] == 5 && b.s.tabletop.rig.input[5] == 0);
    CHECK(b.s.tabletop.rig.device[3].kind == tt::DeviceKind::FM && b.s.tabletop.rig.device[3].tracks[0] == 5);

    // An empty table stays empty.
    while (b.s.tabletop.rig.count > 0) {
        b.s.tabletop.cell = 0;
        b.chord(Button::A, Button::B);
    }
    b.close();
    b.open_table();
    CHECK(b.s.tabletop.rig.count == 0 && b.p().tabletop.present);

    // A song changed on the tracker's screens: the instrument is another type, a cable list is broken.
    App c;
    c.open();
    c.a();   // a kick on the step under the cursor
    c.close();
    Project p = c.p();
    p.tabletop = tt::to_layout(c.s.tabletop.rig);
    const int boom = p.tabletop.devices[0].instrument;
    CHECK(boom >= 0);
    p.instruments[static_cast<size_t>(boom)].instrumentType = InstrumentType::SAMPLER;
    p.tabletop.inputs = {0, 0, 0, 0, 0, 0, 0, 0};
    p.tabletop.devices.push_back({"THEREMIN", 3, {7}});
    p.tabletop.devices.push_back({"ACID", 500, {0, 99, -1}});
    const tt::Rig rig = tt::layout_rig(p);
    CHECK(rig.count == 4 && rig.device[0].instrument < 0 && rig.input[3] == 3);
    CHECK(rig.device[3].kind == tt::DeviceKind::ACID && rig.device[3].trackCount == 0);
    std::printf("ok: the cables set the desk, and the song keeps the table\n");
}

// The layout changes no rendered byte.
void test_sound_unchanged(const std::string& path) {
    Rig r;
    const Project song  = r.open(path);
    const std::string plain = r.render(song);
    Project with = song;
    with.tabletop = tt::to_layout(tt::read_rig(song));
    with.tabletop.inputs = {7, 6, 5, 4, 3, 2, 1, 0};
    CHECK(songcore::serialize_project(with).find("\"tabletop\"") != std::string::npos);
    CHECK(audible(plain) && r.render(with) == plain);
    std::printf("ok: %s renders the same with a layout (%zu bytes)\n", path.c_str(), plain.size());
}

// The devices a song's table has, and the tracks each gets.
void report_tracks(const std::string& path) {
    App a;
    const Project song = a.r.open(path);
    const tt::Rig rig  = tt::read_rig(song);
    std::printf("table of %s:", path.c_str());
    for (int k = 0; k < rig.count; ++k)
        std::printf(" %s (%d)", tt::kind_def(rig.device[k].kind).name, rig.device[k].trackCount);
    std::printf("\n");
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
    a.open_table();
    shot(a, "17-table-new");
    a.a();
    CHECK(a.s.tabletop.panel());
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
    a.s.helpFull = false;

    // Pattern 2 queued while pattern 1 plays, and a pattern of 24 steps, on its second page.
    a.view().row  = tt::Row::PATTERN;
    a.view().slot = 1;
    a.a();
    a.s.blinkPhaseMs = 0;
    shot(a, "06-pattern-queued");
    a.tap(Button::START);
    on_length(a);
    longer16(a);
    for (int i = 0; i < 8; ++i) shorter(a);
    a.hit(PAD_BD, 0);
    on_length(a);
    a.chord(Button::B, Button::DPAD_RIGHT);
    shot(a, "07-length-24-page-2");
    a.view().row = tt::Row::STEPS;
    a.view().step = 3;
    shot(a, "08-steps-past-end");
}

// The desk under a playing song.
void desk_shots() {
    App a;
    a.open();
    beat(a);
    a.chord(Button::R_SHIFT, Button::DPAD_RIGHT);
    for (int i = 0; i < 16; i += 2) {
        a.view().note = 33 + (i % 6);
        on(a, tt::Row::STEPS, i);
        a.a();
    }
    a.chord(Button::R_SHIFT, Button::DPAD_DOWN);
    a.s.tabletop.strip   = 3;
    a.s.tabletop.deskRow = tt::DeskRow::REV;
    for (int i = 0; i < 6; ++i) a.chord(Button::A, Button::DPAD_UP);
    a.s.tabletop.strip   = 0;
    a.s.tabletop.deskRow = tt::DeskRow::FADER;
    for (int i = 0; i < 2; ++i) a.chord(Button::A, Button::DPAD_DOWN);
    a.s.tabletop.strip   = 2;
    a.s.tabletop.deskRow = tt::DeskRow::MUTE;
    a.a();
    a.run(400);
    a.tap(Button::START);
    EngineFeed feed;
    for (int i = 0; i < 40; ++i) {
        a.run(1);
        a.s.isPlaying = true;
        feed.poll(*a.r.engine, a.r.host, a.s, static_cast<long long>(a.now += 70));
    }
    a.s.tabletop.strip   = 0;
    a.s.tabletop.deskRow = tt::DeskRow::REV;
    shot(a, "14-desk-shared");
    a.s.tabletop.strip   = 3;
    a.s.tabletop.deskRow = tt::DeskRow::FADER;
    shot(a, "15-desk-fader");
    a.s.helpFull = true;
    shot(a, "16-desk-help");
}

// A bass line on ACID, a few notes on MONO.
void synth_shots() {
    App a;
    a.open();
    a.chord(Button::R_SHIFT, Button::DPAD_RIGHT);
    shot(a, "09-acid-empty");
    const int line[] = {33, 0, 45, 36, 33, 0, 40, 33, 0, 45, 43, 0, 33, 36, 0, 38};
    for (int i = 0; i < 16; ++i) {
        if (line[i] == 0) continue;
        a.view().note = line[i];
        on(a, tt::Row::STEPS, i);
        a.a();
    }
    for (const int i : {6, 12}) {
        on(a, tt::Row::ACCENT, i);
        a.a();
    }
    for (const int i : {3, 10}) {
        on(a, tt::Row::SLIDE, i);
        a.a();
    }
    on(a, tt::Row::STEPS, 5);
    a.chord(Button::A, Button::B);   // an OFF
    a.view().row  = tt::Row::KNOBS;
    a.view().knob = 1;
    a.run(400);
    a.tap(Button::START);
    a.run(150);
    shot(a, "10-acid-knobs-playing");
    a.tap(Button::START);
    on(a, tt::Row::SLIDE, 3);
    shot(a, "11-acid-slide");
    a.chord(Button::R_SHIFT, Button::DPAD_RIGHT);
    for (const int i : {0, 6, 12}) {
        on(a, tt::Row::STEPS, i);
        a.a();
    }
    a.view().row  = tt::Row::KNOBS;
    a.view().knob = 12;
    shot(a, "12-mono-knobs");
    a.s.helpFull = true;
    shot(a, "13-mono-knob-help");
}

// A full table, the shelf, and the new kinds' panels.
void table_shots() {
    App a;
    a.open();
    beat(a);
    a.chord(Button::R_SHIFT, Button::DPAD_RIGHT);
    for (int i = 0; i < 16; i += 3) {
        on(a, tt::Row::STEPS, i);
        a.a();
    }
    CHECK(a.place(tt::DeviceKind::POLY));
    CHECK(a.place(tt::DeviceKind::SAMPLER));
    a.tap(Button::DPAD_LEFT);
    a.tap(Button::DPAD_LEFT);
    a.run(400);
    a.tap(Button::START);
    a.run(150);
    shot(a, "18-table");
    a.tap(Button::START);
    a.s.helpFull = true;
    shot(a, "19-table-help");
    a.s.helpFull = false;
    a.s.tabletop.cell = tt::table_count(a.s.tabletop.rig) - 1;
    a.a();
    a.tap(Button::DPAD_DOWN);
    shot(a, "20-shelf-synths");
    a.tap(Button::B);
    a.s.tabletop.cell = 4;
    a.a();
    on(a, tt::Row::STEPS, 0);
    a.a();
    a.view().row  = tt::Row::KNOBS;
    a.view().knob = 0;
    shot(a, "21-sampler");
    a.tap(Button::B);
    CHECK(a.place(tt::DeviceKind::MACRO));
    a.a();
    a.view().row  = tt::Row::KNOBS;
    a.view().knob = 2;
    for (int i = 0; i < 1; ++i) a.chord(Button::A, Button::DPAD_RIGHT);
    shot(a, "22-macro");
    a.tap(Button::B);
    a.chord(Button::R_SHIFT, Button::DPAD_RIGHT);
    shot(a, "23-cables");
    for (int i = 0; i < 3; ++i) a.tap(Button::DPAD_DOWN);
    a.a();
    for (int i = 0; i < 4; ++i) a.tap(Button::DPAD_DOWN);
    shot(a, "24-cable-in-hand");
    a.a();
    shot(a, "25-cables-crossed");
    a.chord(Button::R_SHIFT, Button::DPAD_DOWN);
    shot(a, "26-desk-cabled");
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
    test_length();
    test_queue();
    test_synth();
    test_desk();
    test_table();
    test_every_kind();
    test_layout();
    for (int i = 2; i < argc; ++i) test_sound_unchanged(argv[i]);
    for (int i = 2; i < argc; ++i) report_tracks(argv[i]);
    test_only_shown(std::vector<std::string>(argv + 2, argv + argc));
    if (!g_shots.empty()) {
        shots();
        synth_shots();
        desk_shots();
        table_shots();
    }
    std::filesystem::remove_all(g_dir);
    return 0;
}
