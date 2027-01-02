// The TABLETOP app (PlatformCaps::tabletopOnly): it starts on TABLETOP, no press reaches a tracker
// screen, and its help sends nobody to one. Buttons go through the real mapper and dispatcher.
//
//   tabletop_app_test [presses per seed]
//
// Not covered: the Android side (application ID, name, icon, folder grant), pixels and sound.

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>
#include <random>
#include <set>
#include <string>
#include <vector>

#include "songcore/host.h"
#include "tabletop/state.h"
#include "ui/button_mapper.h"
#include "ui/guide.h"
#include "ui/help_text.h"
#include "ui/help_topic.h"
#include "ui/input_dispatcher.h"
#include "ui/modules/help_overlay.h"
#include "ui/overlays.h"
#include "ui/std_filesystem.h"

using namespace pt::ui;
namespace fsys = std::filesystem;
namespace tt   = pt::tabletop;

namespace {

AudioEngine* g_engine = nullptr;
std::string  g_dir;
int          g_failures = 0;
std::set<int> g_topics;   // every help topic a press has led to

#define EXPECT(cond)                                                       \
    do {                                                                   \
        if (!(cond)) {                                                     \
            std::printf("FAIL line %d: %s\n", __LINE__, #cond);            \
            ++g_failures;                                                  \
        }                                                                  \
    } while (0)

struct App {
    songcore::SongcoreHost host{g_engine, AudioEngine::SAMPLE_RATE};
    AppState               s;
    StdFileSystem          fs{g_dir};
    std::unique_ptr<InputDispatcher> d;
    MapperState ms;
    ButtonMods  held;
    uint64_t    now = 100000;

    explicit App(bool tabletopOnly) {
        fsys::remove_all(g_dir);
        fsys::create_directories(g_dir + "/Projects");
        host.new_project();
        host.push_params();
        s.project          = &host.edit_project();
        s.caps             = PlatformCaps::converged(/*debug_build=*/true);   // the Android app
        s.caps.tabletopOnly = tabletopOnly;
        d = std::make_unique<InputDispatcher>(s, host, fs);
        d->offerStarter = true;
    }

    void event(Button b, bool down) {
        bool* f = b == Button::A ? &held.a : b == Button::B ? &held.b : b == Button::L_SHIFT ? &held.l
                : b == Button::R_SHIFT ? &held.r : b == Button::SELECT ? &held.select : nullptr;
        if (f) *f = down;
        now += 20;
        d->set_now(static_cast<long long>(now));
        host.poll();
        handle_button(ButtonEvent{b, down ? ButtonAction::PRESSED : ButtonAction::RELEASED, held}, *d, ms, now);
    }
    void tap(Button b) { event(b, true); event(b, false); now += 1000; }
    void chord(Button mod, Button b) { event(mod, true); tap(b); event(mod, false); }

    // No tracker screen, no tracker editor; and where the table is closed, the way back is there.
    bool inside() const {
        switch (s.currentScreen) {
            case ScreenType::PROJECT:
            case ScreenType::SETTINGS:
            case ScreenType::MIDI:
            case ScreenType::MIDI_MAP:
            case ScreenType::MIDI_FEEL:
            case ScreenType::FILE_BROWSER: break;
            default: return false;
        }
        if (s.eq.isOpen || s.arp.isOpen || s.sendEditor.isOpen || s.fxHelper.isOpen ||
            s.instrumentPicker.isOpen || s.sfPresetPicker.isOpen || s.macroModelPicker.isOpen)
            return false;
        return s.tabletop.open || s.tabletop.away;
    }
};

// ─── The ways in and out ─────────────────────────────────────────────────────────────────────────

void test_moves() {
    App a(true);
    a.d->boot_tabletop();
    EXPECT(a.s.tabletop.open);
    EXPECT(a.s.currentScreen == ScreenType::PROJECT);

    a.s.tabletop.manual = -1;   // the first opening shows the manual
    a.tap(Button::B);           // B on the table: PROJECT
    EXPECT(!a.s.tabletop.open);
    for (const Button side : {Button::DPAD_LEFT, Button::DPAD_RIGHT}) {
        a.chord(Button::R_SHIFT, side);
        EXPECT(a.s.currentScreen == ScreenType::PROJECT && !a.s.tabletop.open);
    }
    a.chord(Button::R_SHIFT, Button::DPAD_UP);
    EXPECT(a.s.currentScreen == ScreenType::SETTINGS);
    a.chord(Button::R_SHIFT, Button::DPAD_LEFT);
    a.chord(Button::R_SHIFT, Button::DPAD_UP);
    EXPECT(a.s.currentScreen == ScreenType::SETTINGS);
    a.chord(Button::R_SHIFT, Button::DPAD_DOWN);
    EXPECT(a.s.currentScreen == ScreenType::PROJECT);
    a.chord(Button::R_SHIFT, Button::DPAD_DOWN);
    EXPECT(a.s.tabletop.open);

    // The same B in TranceTracker closes TABLETOP, and R+down from PROJECT goes on to the tracker.
    App t(false);
    t.s.currentScreen  = ScreenType::PROJECT;
    t.s.previousColumn = 0;   // entered from SONG
    t.s.projectCursor = {static_cast<int>(ProjectRow::TABLETOP), 1};
    t.tap(Button::A);
    EXPECT(t.s.tabletop.open);
    t.s.tabletop.manual = -1;
    t.tap(Button::B);
    EXPECT(!t.s.tabletop.open && !t.s.tabletop.away);
    t.chord(Button::R_SHIFT, Button::DPAD_DOWN);
    EXPECT(t.s.currentScreen != ScreenType::PROJECT);
}

// A on every cell of PROJECT and SETTINGS, then out with B.
void test_every_cell() {
    for (const ProjectRow row : PROJECT_DISPLAY_ORDER) {
        for (int column = 1; column <= project_row_max_column(row); ++column) {
            App a(true);
            a.d->boot_tabletop();
            a.s.tabletop.manual = -1;
            a.tap(Button::B);
            if (!project_row_visible(row, a.s.caps)) continue;
            a.s.projectCursor = {static_cast<int>(row), column};
            a.tap(Button::A);
            EXPECT(a.inside());
            g_topics.insert(static_cast<int>(help_topic(a.s)));
            for (int i = 0; i < 4 && !a.s.tabletop.open; ++i) {
                a.tap(Button::B);
                EXPECT(a.inside());
            }
        }
    }

    // SETTINGS: the rows of the screens this app does not have are gone, the others walk round.
    App a(true);
    std::set<int> seen;
    int row = settings_first_visible_row(a.s.caps);
    for (int i = 0; i < SETTINGS_ROW_COUNT; ++i) {
        seen.insert(row);
        row = settings_next_visible_row(row, 1, a.s.caps);
    }
    for (const SettingsRow gone : {SettingsRow::CURSOR, SettingsRow::NOTE_PREV, SettingsRow::NAV,
                                   SettingsRow::GET_ROW, SettingsRow::SYNTH_ART,
                                   SettingsRow::ARP}) {
        EXPECT(seen.count(static_cast<int>(gone)) == 0);
        EXPECT(settings_row_visible(gone, PlatformCaps::converged(true)));
    }
    EXPECT(seen.count(static_cast<int>(SettingsRow::THEME)) == 1);
    EXPECT(seen.count(static_cast<int>(SettingsRow::FOLDER)) == 1);   // LOAD's browser
}

// PROJECT > LOAD takes a song that TranceTracker wrote, and stays inside.
void test_load() {
    App a(true);
    a.d->boot_tabletop();
    a.s.tabletop.manual = -1;
    fsys::copy_file(fsys::path(__FILE__).parent_path() / "fixtures" / "v2_basic.ptp", g_dir + "/Projects/SONG.ptp");
    a.tap(Button::B);
    a.s.projectCursor = {static_cast<int>(ProjectRow::PROJECT), 2};   // SAVE LOAD NEW
    a.tap(Button::A);
    EXPECT(a.s.currentScreen == ScreenType::FILE_BROWSER);
    for (int i = 0; i < 6 && a.s.currentScreen == ScreenType::FILE_BROWSER; ++i) {
        a.tap(Button::A);
        if (a.s.confirm.is_open()) a.tap(Button::A);
        if (a.s.currentScreen == ScreenType::FILE_BROWSER) a.tap(Button::DPAD_DOWN);
    }
    EXPECT(a.s.currentScreen == ScreenType::PROJECT && a.inside());
    EXPECT(std::strstr(a.s.projectPath.c_str(), "SONG.ptp") != nullptr);
    a.chord(Button::R_SHIFT, Button::DPAD_DOWN);
    EXPECT(a.s.tabletop.open);
}

// RECOVER WORK? comes first: the table is laid for the song that is kept.
void test_recover() {
    App a(true);
    a.s.confirm.open(ConfirmDialogState::Kind::RECOVER);
    a.d->boot_tabletop();
    EXPECT(!a.s.tabletop.open);
    a.tap(Button::START);
    EXPECT(!a.s.tabletop.open && a.inside());
    a.tap(Button::B);
    EXPECT(a.s.tabletop.open);
}

// L held above the table: no screen here takes a copy, and the top panel says so.
void test_guide() {
    for (const bool alone : {true, false}) {
        App a(alone);
        a.s.currentScreen = ScreenType::PROJECT;
        a.s.lHeld         = true;
        Canvas canvas;
        const GuideLines g = guide_lines(canvas, a.s);
        EXPECT(g.line[1].text == (alone ? GUIDE_L_NOWHERE[0] : GUIDE_L_ELSEWHERE[0]));
    }
}

// ─── Random presses ──────────────────────────────────────────────────────────────────────────────

void test_random(unsigned seed, int presses) {
    App a(true);
    a.d->boot_tabletop();
    std::mt19937 rng(seed);
    const auto pick = [&](int n) { return static_cast<int>(rng() % static_cast<unsigned>(n)); };
    const Button mods[] = {Button::A, Button::B, Button::L_SHIFT, Button::R_SHIFT, Button::SELECT};
    const Button keys[] = {Button::DPAD_UP, Button::DPAD_DOWN, Button::DPAD_LEFT, Button::DPAD_RIGHT,
                           Button::A,       Button::B,         Button::START,     Button::SELECT,
                           Button::L_SHIFT, Button::R_SHIFT};
    for (int i = 0; i < presses; ++i) {
        const Button key = keys[pick(10)];
        const Button mod = mods[pick(5)];
        if (pick(3) == 0 && mod != key) a.chord(mod, key);
        else a.tap(key);
        a.s.shouldQuit = false;   // PROJECT > EXIT
        g_topics.insert(static_cast<int>(help_topic(a.s)));
        g_topics.insert(static_cast<int>(help_screen(a.s)));
        if (!a.inside()) {
            std::printf("FAIL: seed %u, press %d: screen %d\n", seed, i, static_cast<int>(a.s.currentScreen));
            ++g_failures;
            return;
        }
        // MIDI KEYBOARD's help: off the table, instrument 00.
        EXPECT(a.s.lastEditedInstrument == 0);
        if (g_failures) return;
    }
}

// ─── Help ────────────────────────────────────────────────────────────────────────────────────────

void test_help() {
    // TABLETOP's own table (tabletop/help_text.h): each entry sits at its topic in the joined one.
    for (const pt::tabletop::TopicHelp& t : pt::tabletop::HELP) {
        const HelpEntry& e = help_entry(t.topic);
        EXPECT(e.line1 == t.entry.line1 && e.keys[0] == t.entry.keys[0]);
    }
    for (const TabletopOnlyLine& r : TABLETOP_ONLY_LINES) {
        const HelpEntry& e = help_entry(r.topic);
        bool found = false;
        for (const char* line : e.body) found = found || (line && std::strcmp(line, r.line) == 0);
        found = found || std::strcmp(e.line2, r.line) == 0 || std::strcmp(e.line3, r.line) == 0;
        if (!found) {
            std::printf("FAIL: no line \"%s\" in topic %d\n", r.line, static_cast<int>(r.topic));
            ++g_failures;
        }
        EXPECT(detail::help_line_ok(r.says, true));
        const HelpEntry changed = help_entry_tabletop_only(r.topic);
        EXPECT(help_overlay_geometry::box_h(help_overlay_flow(changed, detail::HelpFlowNoEmit{})) <=
               help_overlay_geometry::MAX_BOX_H);
    }

    // No topic the presses reached names a screen of the tracker. The song's own SONG rows may be named.
    const char* screens[] = {"CHAIN", "PHRASE", "INSTRUMENT", "EFFECTS", "MIXER", "GROOVE"};
    for (const int topic : g_topics) {
        const HelpEntry e = help_entry_tabletop_only(static_cast<HelpTopic>(topic));
        std::vector<const char*> lines = {e.line2, e.line3};
        for (const char* l : e.body) lines.push_back(l);
        for (const char* l : e.keys) lines.push_back(l);
        for (const char* l : lines)
            for (const char* name : screens)
                if (l && std::strstr(l, name)) {
                    std::printf("FAIL: names %s, topic %d: \"%s\"\n", name, topic, l);
                    ++g_failures;
                }
    }
}

}  // namespace

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IOLBF, 0);
    const int presses = argc > 1 ? std::atoi(argv[1]) : 20000;
    g_dir = (fsys::temp_directory_path() / "pt_tabletop_app_test").string();
    auto engine = std::make_unique<AudioEngine>();
    g_engine = engine.get();

    test_moves();
    test_every_cell();
    test_load();
    test_recover();
    test_guide();
    for (unsigned seed = 1; seed <= 10; ++seed) test_random(seed, presses);
    test_help();

    fsys::remove_all(g_dir);
    std::printf("10 seeds of %d presses, %zu help topics, %d failed\n", presses, g_topics.size(), g_failures);
    return g_failures ? 1 : 0;
}
