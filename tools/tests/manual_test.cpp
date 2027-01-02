// manual_test <sounds dir> [shots dir] — TABLETOP's starter table and manual, on the real buttons. A
// manual page claims only what a help line says, and keys_test presses every help line.
#include "common.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>

#include "songcore/project_io.h"
#include "songcore/project_ops.h"
#include "tabletop/manual.h"
#include "ui/button_mapper.h"
#include "ui/help_text.h"
#include "ui/input_dispatcher.h"
#include "ui/layout.h"
#include "ui/std_filesystem.h"

using namespace pt::ui;
namespace tt = pt::tabletop;

namespace {

std::string g_sounds, g_dir, g_shots;

struct App {
    Rig                              r;
    AppState                         s;
    StdFileSystem                    fs{g_dir};
    std::unique_ptr<InputDispatcher> d;
    MapperState                      ms;
    ButtonMods                       held;
    uint64_t                         now = 100000;

    explicit App(bool fresh = true) {
        if (fresh) std::filesystem::remove_all(g_dir);
        std::filesystem::create_directories(g_dir);
        r.host.set_app_root(g_sounds);
        r.host.new_project();
        r.host.push_params();
        s.project = &r.host.edit_project();
        s.caps    = PlatformCaps::android(true);
        d         = std::make_unique<InputDispatcher>(s, r.host, fs);
        d->offerStarter = true;
    }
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
    void a() { now += 1000; tap(Button::A); }
    void open() {
        s.currentScreen = ScreenType::PROJECT;
        s.projectCursor = {static_cast<int>(ProjectRow::TABLETOP), 1};
        a();
        CHECK(s.tabletop.open);
    }
    std::string blob() { return songcore::serialize_project(r.host.project()); }
    float run(int blocks, int* clipped = nullptr) {
        float out[512], peak = 0;
        for (int i = 0; i < blocks; ++i) {
            if (i % 3 == 0) r.host.poll();
            r.engine->processLiveBlock(out, 256, 2, static_cast<float>(AudioEngine::SAMPLE_RATE));
            for (float v : out) {
                peak = std::max(peak, std::fabs(v));
                if (clipped && std::fabs(v) >= 0.999f) ++*clipped;
            }
        }
        return peak;
    }
    void shot(const std::string& name) {
        if (g_shots.empty()) return;
        TrackerLayout layout;
        Canvas        canvas;
        layout.draw(canvas, s);
        std::ofstream f(g_shots + "/" + name + ".ppm", std::ios::binary);
        f << "P6\n640 480\n255\n";
        for (int i = 0; i < 640 * 480; ++i) {
            const uint32_t p = canvas.pixels()[i];
            const char rgb[3] = {static_cast<char>(p >> 16), static_cast<char>(p >> 8), static_cast<char>(p)};
            f.write(rgb, 3);
        }
    }
};

void test_controls_are_help_lines() {
    for (int page = 0; page < tt::PAGES; ++page) {
        const tt::ManualPage& p = tt::manual_page(page);
        CHECK(p.title && std::strlen(p.words) <= 40 && p.controls[0].chord);
        for (const tt::ManualControl& k : p.controls) {
            if (!k.chord) continue;
            const std::string piece = std::string(k.chord) + " " + k.words;
            bool found = false;
            for (const char* line : help_entry(k.topic).keys)
                found = found || (line && std::strstr(line, piece.c_str()));
            if (!found) std::printf("page %s: \"%s\" is on no help line\n", p.title, piece.c_str());
            CHECK(found && std::strlen(k.words) <= 34);
        }
    }
}

void test_starter() {
    App a;
    a.open();
    const tt::Rig& rig = a.s.tabletop.rig;
    CHECK(rig.count == 3 && rig.device[0].kind == tt::DeviceKind::DRUM && rig.device[1].kind == tt::DeviceKind::ACID &&
          rig.device[2].kind == tt::DeviceKind::MONO && rig.mixer == tt::MixerKind::DESK);
    const songcore::Project& p = a.r.host.project();
    CHECK(p.masterInsert.type == songcore::INSERT_LIMIT && p.tempo == 138 && a.s.project_dirty());
    CHECK(a.s.tabletop.manual == 0);
    // The starter song, for tools/ci/same_check.sh.
    if (!g_shots.empty()) std::ofstream(g_shots + "/starter.ptp", std::ios::binary) << a.blob();
    a.shot("starter-manual-opens");
    a.tap(Button::START);   // plays from the manual
    CHECK(a.r.host.is_playing());
    int clipped = 0;
    const float peak = a.run(2000, &clipped);
    std::printf("starter: peak %.3f, %d samples at full scale\n", peak, clipped);
    CHECK(peak > 0.1f && clipped < 100);
    a.tap(Button::START);
    CHECK(!a.r.host.is_playing());
    a.tap(Button::B);
    CHECK(a.s.tabletop.open && a.s.tabletop.manual < 0 && a.s.tabletop.screen == tt::Screen::TABLE);
    a.shot("starter-table");
    a.tap(Button::START);
    CHECK(a.r.host.is_playing() && a.run(1000) > 0.1f);
    a.tap(Button::START);

    // Once only: after NEW the table is blank again, also after a restart.
    a.tap(Button::B);
    CHECK(!a.s.tabletop.open);
    a.d->offerStarter = true;
    App b(/*fresh=*/false);
    const std::string blank = b.blob();
    b.open();
    CHECK(b.blob() == blank && b.s.tabletop.manual < 0);
}

void test_keeps_the_users_song() {
    {   // a song with something in it
        App a;
        a.r.host.edit_project().tempo = 150;
        const std::string before = a.blob();
        a.open();
        CHECK(a.blob() == before && a.s.tabletop.manual < 0);
    }
    {   // a blank song that has a file
        App a;
        a.s.projectPath = g_dir + "/Projects/MINE.ptp";
        const std::string before = a.blob();
        a.open();
        CHECK(a.blob() == before && a.s.tabletop.manual < 0);
    }
    {   // not the app
        App a;
        a.d->offerStarter = false;
        const std::string before = a.blob();
        a.open();
        CHECK(a.blob() == before && a.s.tabletop.manual < 0);
    }
}

// SELECT, SELECT: the page of the screen. ←/→ turns, B and SELECT close, the rest does nothing.
void test_buttons() {
    App a;
    a.open();
    a.tap(Button::B);
    const std::string song = a.blob();
    const auto open_at = [&](tt::Screen screen, tt::Page page) {
        a.s.tabletop.screen = screen;
        a.tap(Button::SELECT);
        CHECK(a.s.helpFull && a.s.tabletop.manual < 0);
        a.tap(Button::SELECT);
        CHECK(!a.s.helpFull && a.s.tabletop.manual == static_cast<int>(page));
        a.tap(Button::B);
        CHECK(a.s.tabletop.manual < 0 && a.s.tabletop.open && a.s.tabletop.screen == screen);
    };
    open_at(tt::Screen::TABLE, tt::Page::TABLE);
    open_at(tt::Screen::SHELF, tt::Page::SHELF);
    open_at(tt::Screen::DESK, tt::Page::DESK);
    open_at(tt::Screen::CABLES, tt::Page::CABLES);
    open_at(tt::Screen::RACK, tt::Page::BOXES);
    a.s.tabletop.device = 0;
    open_at(tt::Screen::DEVICE, tt::Page::BOOM);
    a.s.tabletop.device = 1;
    open_at(tt::Screen::DEVICE, tt::Page::SYNTH);
    // Any other button shuts the help, as before.
    a.s.tabletop.screen = tt::Screen::TABLE;
    a.tap(Button::SELECT);
    a.tap(Button::A);
    CHECK(!a.s.helpFull && a.s.tabletop.manual < 0);

    a.tap(Button::SELECT);
    a.tap(Button::SELECT);
    a.tap(Button::DPAD_LEFT);
    CHECK(a.s.tabletop.manual == tt::PAGES - 1);
    a.tap(Button::DPAD_RIGHT);
    CHECK(a.s.tabletop.manual == 0);
    const int cell = a.s.tabletop.cell;
    a.a();
    a.tap(Button::DPAD_DOWN);
    a.chord(Button::A, Button::B);
    a.chord(Button::R_SHIFT, Button::DPAD_DOWN);
    a.chord(Button::R_SHIFT, Button::B);
    CHECK(a.s.tabletop.manual == 0 && a.s.tabletop.cell == cell && a.s.tabletop.screen == tt::Screen::TABLE);
    CHECK(a.blob() == song);
    for (int i = 0; i < tt::PAGES; ++i) {
        CHECK(a.s.tabletop.manual == i);
        a.shot("manual-" + std::string(i < 9 ? "0" : "") + std::to_string(i + 1));
        a.tap(Button::DPAD_RIGHT);
    }
    a.tap(Button::SELECT);
    CHECK(a.s.tabletop.manual < 0 && !a.s.helpFull);
    a.tap(Button::SELECT);
    a.shot("help-footer");
}

}  // namespace

int main(int argc, char** argv) {
    CHECK(argc > 1);
    g_sounds = argv[1];
    if (argc > 2) g_shots = argv[2];
    g_dir = (std::filesystem::temp_directory_path() / "pt_manual_test").string();
    test_controls_are_help_lines();
    test_starter();
    test_keeps_the_users_song();
    test_buttons();
    std::filesystem::remove_all(g_dir);
    std::printf("manual_test: all passed\n");
}
