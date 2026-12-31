// onestep_test <sounds dir> — TABLETOP, ticket #68: on a full table every voice of every device goes on
// one step, on the real buttons, and the devices together render as the sum of each alone. It uses
// nothing a table had before, so it also builds against the tree without the change, and fails there.
#include "common.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <filesystem>

#include "songcore/drum_steps.h"
#include "songcore/project_io.h"
#include "tabletop/rig.h"
#include "tabletop/state.h"
#include "ui/button_mapper.h"
#include "ui/engine_feed.h"
#include "ui/input_dispatcher.h"
#include "ui/layout.h"
#include "ui/std_filesystem.h"

using songcore::Project;
using namespace pt::ui;
namespace tt = pt::tabletop;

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

    App() {
        r.host.set_app_root(g_sounds);
        r.host.new_project();
        r.host.push_params();
        s.project = &r.host.edit_project();
        s.caps    = PlatformCaps::android(true);
        d         = std::make_unique<InputDispatcher>(s, r.host, fs);
    }
    void event(Button b, bool down) {
        bool* f = b == Button::A ? &held.a : b == Button::B ? &held.b : b == Button::R_SHIFT ? &held.r : nullptr;
        if (f) *f = down;
        now += 20;
        d->set_now(static_cast<long long>(now));
        r.host.poll();
        handle_button(ButtonEvent{b, down ? ButtonAction::PRESSED : ButtonAction::RELEASED, held}, *d, ms, now);
    }
    void tap(Button b) { event(b, true); event(b, false); }
    void a() { now += 1000; tap(Button::A); }
    void up_to_table() {
        while (s.tabletop.screen != tt::Screen::TABLE) tap(Button::B);
    }
    void open_table() {
        s.currentScreen = ScreenType::PROJECT;
        s.projectCursor = {static_cast<int>(ProjectRow::TABLETOP), 1};
        a();
        CHECK(s.tabletop.open);
        while (s.tabletop.rig.count > 0) {   // an empty table
            s.tabletop.cell = 0;
            event(Button::A, true);
            tap(Button::B);
            event(Button::A, false);
        }
    }
    void place(tt::DeviceKind kind) {
        up_to_table();
        s.tabletop.cell = tt::table_count(s.tabletop.rig) - 1;
        a();
        CHECK(s.tabletop.screen == tt::Screen::SHELF);
        const int tab = tt::is_drum(kind) ? 0 : 1;
        while (s.tabletop.tab != tab) tap(Button::DPAD_RIGHT);
        tt::DeviceKind list[tt::KIND_COUNT];
        const int      n = tt::shelf_list(tab, s.caps.midi, list);
        const int      want = static_cast<int>(std::find(list, list + n, kind) - list);
        CHECK(want < n);
        while (s.tabletop.item != want) tap(Button::DPAD_DOWN);
        const int count = s.tabletop.rig.count;
        a();
        if (s.tabletop.rig.count != count + 1) {
            std::fprintf(stderr, "device %d, %s: %s\n", count + 1, tt::kind_def(kind).name, s.statusMessage.c_str());
            CHECK(!"the device goes on the table");
        }
    }
};

// A press that writes: the song changes, and no words of refusal.
void write(App& a) {
    const std::string before = songcore::serialize_project(a.r.host.project());
    a.s.statusMessage.clear();
    a.a();
    const bool changed = songcore::serialize_project(a.r.host.project()) != before;
    // "ONE MORE TRACK" (the tree without the change) is not a refusal.
    if (!changed || (!a.s.statusMessage.empty() && a.s.statusMessage.rfind("ONE MORE TRACK", 0) != 0)) {
        const tt::Device& d = a.s.tabletop.rig.device[a.s.tabletop.device];
        std::fprintf(stderr, "device %d, %s, step %d: \"%s\"\n", a.s.tabletop.device + 1, tt::kind_def(d.kind).name,
                     a.s.tabletop.cursor().step + 1, a.s.statusMessage.c_str());
        CHECK(!"the step takes it");
    }
}

// Every voice of the device on the table's place `k`, on the first two steps, so that the second cuts
// the tails of the first.
void fill(App& a, int k) {
    a.up_to_table();
    a.s.tabletop.cell = k;
    a.a();
    CHECK(a.s.tabletop.screen == tt::Screen::DEVICE);
    const tt::DeviceKind kind = a.s.tabletop.rig.device[k].kind;
    for (int step = 0; step < 2; ++step) {
        tt::DeviceView& v = a.s.tabletop.cursor();
        v.step            = step;
        v.row             = tt::Row::STEPS;
        const int voices  = kind == tt::DeviceKind::DRUM ? tt::PADS : kind == tt::DeviceKind::CRATE ? tt::CRATE_PADS : 1;
        for (int pad = 0; pad < voices; ++pad) {
            if (tt::is_drum(kind)) v.pad = pad;
            write(a);
        }
        if (tt::plays_chords(kind)) {
            v.row = tt::Row::CHORD;
            a.event(Button::A, true);
            a.tap(Button::DPAD_RIGHT);
            a.event(Button::A, false);
        }
    }
}

// The render, both channels, as 16-bit values.
std::vector<int> render(Project p) {
    Rig r;
    r.host.set_app_root(g_sounds);
    r.load(p);
    r.host.load_media("");
    const std::string wav = r.render(p);
    CHECK(wav.size() > 44 && wav[34] == 16);
    std::vector<int> out((wav.size() - 44) / 2);
    for (size_t i = 0; i < out.size(); ++i) {
        int16_t v;
        std::memcpy(&v, &wav[44 + i * 2], 2);
        out[i] = v;
    }
    return out;
}

// The master limiter's curve (effects/primitives/daisysp, SoftLimit) is always in the path, under its
// threshold too, and has no switch. It has no memory there, so it is taken off each render exactly, and
// the devices are summed as they went in.
double curve(double x) { return x * (27.0 + x * x) / (27.0 + 9.0 * x * x); }
double uncurve(double y) {
    double lo = -1.0, hi = 1.0;
    for (int i = 0; i < 40; ++i) {
        const double mid = 0.5 * (lo + hi);
        (curve(mid) < y ? lo : hi) = mid;
    }
    return 0.5 * (lo + hi);
}

void full_table(const char* name, const std::vector<tt::DeviceKind>& kinds, std::string* save = nullptr) {
    App a;
    a.open_table();
    for (const tt::DeviceKind kind : kinds) a.place(kind);
    for (int k = 0; k < static_cast<int>(kinds.size()); ++k) fill(a, k);

    Project p = a.r.host.project();
    // Send buses off, the master as a new song has it, and the faders low enough for 64 voices in one.
    for (songcore::Instrument& ins : p.instruments) {
        ins.reverbSend = ins.delaySend = 0;
        for (int& send : ins.fxSends) send = 0;
    }
    for (songcore::Track& t : p.tracks) t.volume = 0x18;
    for (const tt::Device& d : a.s.tabletop.rig.device)
        if (d.kind == tt::DeviceKind::SAMPLER && d.instrument >= 0)
            p.instruments[static_cast<size_t>(d.instrument)].sampleFilePath = g_sounds + "/Samples/Factory/" +
                                                                             std::string("Kicks/bd_haus.flac");
    CHECK(p.masterBusFx == 0 && p.ottDepth == 0 && p.dustDepth == 0 && p.masterEqSlot == -1);
    if (save) *save = songcore::serialize_project(p);

    const std::vector<int> all = render(p);
    int peak = 0;
    for (const int v : all) peak = std::max(peak, std::abs(v));
    CHECK(peak > 100 && peak < 32000);   // heard, and not clipped

    std::vector<double> sum(all.size(), 0.0);   // before the curve
    int sounding = 0;
    for (int k = 0; k < static_cast<int>(kinds.size()); ++k) {
        const tt::Device& d = a.s.tabletop.rig.device[k];
        Project alone = p;
        for (int t = 0; t < static_cast<int>(alone.tracks.size()); ++t)
            if (std::find(d.tracks, d.tracks + d.trackCount, t) == d.tracks + d.trackCount)
                alone.tracks[static_cast<size_t>(t)].chainRefs.clear();
        const std::vector<int> one = render(alone);
        int loud = 0;
        for (size_t i = 0; i < one.size(); ++i) {
            loud = std::max(loud, std::abs(one[i]));
            if (i < sum.size()) sum[i] += uncurve(one[i] / 32767.0);
            else CHECK(std::abs(one[i]) <= 1);
        }
        if (loud <= 20 && d.kind != tt::DeviceKind::MIDI) std::fprintf(stderr, "silent: %s\n", tt::kind_def(d.kind).name);
        CHECK(loud > 20 || d.kind == tt::DeviceKind::MIDI);   // MIDI OUT makes no sound here
        sounding += loud > 20;
    }
    // Each file is cut to 16 bits on its own (wav_writer.h truncates): up to one step a device, and one
    // for the whole.
    const int tolerance = static_cast<int>(kinds.size()) + 1;
    double largest = 0;
    for (size_t i = 0; i < all.size(); ++i)
        largest = std::max(largest, std::abs(all[i] - 32767.0 * curve(sum[i])));
    std::printf("%s: %d devices sound, peak %d, together against the sum: largest difference %.2f of 32767 "
                "(tolerance %d)\n", name, sounding, peak, largest, tolerance);
    CHECK(largest <= tolerance);
}

// The song plays on until `track` starts step `step`.
void run_to(App& a, int track, int step) {
    float out[512];
    for (int i = 0; i < 4000 && a.r.host.playheads(track).phraseStep != step; ++i) {
        if (i % 3 == 0) {
            a.now += 16;
            a.d->set_now(static_cast<long long>(a.now));
            a.r.host.poll();
        }
        a.r.engine->processLiveBlock(out, 256, 2, static_cast<float>(AudioEngine::SAMPLE_RATE));
    }
    CHECK(a.r.host.playheads(track).phraseStep == step);
}

// Live record: every pad of a drum machine, played at one time, lands on the one step.
void live_record() {
    App a;
    a.open_table();
    for (const tt::DeviceKind kind : {tt::DeviceKind::DRUM, tt::DeviceKind::CRATE, tt::DeviceKind::ACID, tt::DeviceKind::POLY})
        a.place(kind);
    for (int k = 0; k < 2; ++k) {
        a.up_to_table();
        a.s.tabletop.cell = k;
        a.a();
        const tt::Device& d = a.s.tabletop.rig.device[k];
        a.s.tabletop.cursor().row = tt::Row::PADS;
        a.event(Button::R_SHIFT, true);   // REC
        a.tap(Button::START);
        a.event(Button::R_SHIFT, false);
        a.tap(Button::START);
        CHECK(a.r.host.playing_song() && a.s.tabletop.rec.armed);
        run_to(a, d.tracks[0], 3);
        const int voices = k == 0 ? tt::PADS : tt::CRATE_PADS;
        for (int pad = 0; pad < voices; ++pad) {
            a.s.tabletop.cursor().pad = pad;
            a.s.statusMessage.clear();
            a.tap(Button::A);
            if (!a.s.statusMessage.empty() && a.s.statusMessage.rfind("ONE MORE TRACK", 0) != 0)
                std::fprintf(stderr, "live, %s pad %d: %s\n", tt::kind_def(d.kind).name, pad + 1, a.s.statusMessage.c_str());
            CHECK(a.s.statusMessage.empty() || a.s.statusMessage.rfind("ONE MORE TRACK", 0) == 0);
        }
        a.tap(Button::START);
        const Project p = a.r.host.project();
        int found = 0;
        for (int t = 0; t < d.trackCount; ++t)
            if (const songcore::PhraseStep* s = tt::find_step(p, d.tracks[t], 0, 3)) {
                if (k == 0)
                    for (int pad = 0; pad < voices; ++pad)
                        found += songcore::drum_step_mask(*s, d.instrument) >> tt::PAD_VOICE[pad] & 1;
                else {
                    // From the file's words, which the tree without the change writes too.
                    const auto js   = nlohmann::json::parse(songcore::serialize_project(p));
                    const auto step = js["phrases"][static_cast<size_t>(tt::step_phrase(p, d.tracks[t], 0, 3))]["steps"][3];
                    for (int pad = 0; pad < voices; ++pad) {
                        bool on = songcore::step_has_note(*s) && s->instrument == d.pads[pad];
                        for (const auto& hit : step.value("more", nlohmann::json::array()))
                            on = on || hit.value("instrument", -1) == d.pads[pad];
                        found += on;
                    }
                }
            }
        CHECK(found == voices);
    }
    std::puts("live record: every pad of each drum machine is on the one step");
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: onestep_test <sounds dir> [full-table.ptp]\n");
        return 2;
    }
    g_sounds = argv[1];
    g_dir    = (std::filesystem::temp_directory_path() / "pt_onestep_test").string();
    std::filesystem::remove_all(g_dir);
    std::filesystem::create_directories(g_dir + "/Samples");   // CRATE's kit
    std::filesystem::copy(g_sounds + "/Samples/Factory", g_dir + "/Samples/Factory",
                          std::filesystem::copy_options::recursive);
    std::filesystem::copy(g_sounds + "/Soundfonts", g_dir + "/Soundfonts",   // SOUNDFONT's
                          std::filesystem::copy_options::recursive);
    using K = tt::DeviceKind;
    // Small enough for any table to hold: here it is the steps that are asked for too much.
    full_table("two drum machines and two synths", {K::DRUM, K::CRATE, K::ACID, K::POLY});
    std::string saved;
    full_table("synths and drums", {K::DRUM, K::CRATE, K::ACID, K::MONO, K::POLY, K::SUCKER, K::FM, K::MACRO}, &saved);
    if (argc > 2) std::ofstream(argv[2], std::ios::binary) << saved;
    full_table("samples and MIDI", {K::SAMPLER, K::SOUNDFONT, K::MIDI, K::DRUM, K::CRATE, K::POLY, K::ACID, K::FM});
    full_table("eight CRATEs", std::vector<K>(8, K::CRATE));
    full_table("eight drum machines", std::vector<K>(8, K::DRUM));
    live_record();
    std::filesystem::remove_all(g_dir);
    std::puts("ok: onestep");
    return 0;
}
