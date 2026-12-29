// look_tests — the PHOSPHOR theme, the OLED button skin and the synth drawing on INSTRUMENT.
//
//   look_tests               the checks
//   look_tests --shots DIR   the checks, and the screens as PPM files in DIR
//   look_tests --cost        the checks, and what the drawing costs to draw on this machine
#include "common.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <set>

#include "skin/device_skin.h"
#include "skin/image.h"
#include "ui/engine_feed.h"
#include "ui/layout.h"
#include "ui/modules/synth_art.h"
#include "ui/settings_row_layout.h"
#include "ui/settings_store.h"
#include "ui/std_filesystem.h"
#include "ui/theme_rules.h"

using namespace songcore;
namespace ui = pt::ui;

namespace {

const InstrumentType SYNTHS[] = {InstrumentType::ACID, InstrumentType::POLY, InstrumentType::MONO,
                                 InstrumentType::HOOVER};
const char* const SYNTH_FILES[] = {"acid", "poly", "mono", "fourth"};

struct Screen {
    ui::TrackerLayout layout;
    ui::Canvas        canvas;

    std::vector<uint32_t> draw(const ui::AppState& s) {
        layout.draw(canvas, s);
        return std::vector<uint32_t>(canvas.pixels(), canvas.pixels() + ui::DESIGN_W * ui::DESIGN_H);
    }
};

void write_ppm(const std::string& path, const std::vector<uint32_t>& px) {
    std::ofstream f(path, std::ios::binary);
    f << "P6\n" << ui::DESIGN_W << " " << ui::DESIGN_H << "\n255\n";
    for (const uint32_t p : px) {
        const char rgb[3] = {static_cast<char>(p >> 16), static_cast<char>(p >> 8), static_cast<char>(p)};
        f.write(rgb, 3);
    }
}

// The INSTRUMENT screen of instrument 0 as a synth.
ui::AppState instrument_screen(Rig& rig, InstrumentType type, const ui::Theme& theme) {
    Project& p = rig.host.edit_project();
    p.instruments[0].instrumentType = type;
    va_apply_preset(p.instruments[0], synth::va::engine(va_engine_index(type)), 1);
    ui::AppState s;
    s.project           = &p;
    s.currentScreen     = ui::ScreenType::INSTRUMENT;
    s.currentInstrument = 0;
    s.instrumentCursor  = {0, 1};
    s.theme             = theme;
    return s;
}

// The drawing only ever paints ground: no field, label or cursor under it, at any scroll position.
void test_covers_nothing() {
    Rig rig;
    rig.load(make_default_project());
    for (const ui::Theme& theme : ui::theme_builtins()) {
        for (const InstrumentType type : SYNTHS) {
            ui::AppState s = instrument_screen(rig, type, theme);
            Screen screen;
            for (int row = 0; row < ui::instrument_row_count(type); ++row) {
                s.instrumentCursor = {row, 1};
                s.settings.synthArt = false;
                const auto bare = screen.draw(s);
                s.settings.synthArt = true;
                for (int frame = 0; frame <= ui::SYNTH_ART_FRAMES; ++frame) {
                    s.synthArtFrame = frame;
                    const auto with = screen.draw(s);
                    // With the drawing off the word RACK stands in its place.
                    const ui::RackRect word = ui::InstrumentEditorModule::rack_box(type, row, false);
                    const int left = ui::SIDE_SPACER + ui::InstrumentEditorModule::ART_X;
                    int changed = 0;
                    for (int y = 0; y < ui::DESIGN_H; ++y) {
                        for (int x = 0; x < ui::DESIGN_W; ++x) {
                            const size_t i = static_cast<size_t>(y * ui::DESIGN_W + x);
                            if (bare[i] == with[i]) continue;
                            ++changed;
                            const bool onWord = x >= left - ui::CHAR_SPACING && x < left + word.w &&
                                                y >= ui::EDITOR_Y + word.y && y < ui::EDITOR_Y + word.y + word.h;
                            CHECK(onWord || bare[i] == theme.background);
                            CHECK(x >= left && x < left + ui::SYNTH_ART_W && x < ui::EDITOR_CLIP_RIGHT);
                            CHECK(y >= ui::EDITOR_Y);
                        }
                    }
                    CHECK(changed > 0);   // and it is there, wherever the cursor is
                }
            }
        }
    }
    std::puts("ok: the synth drawing covers no field (every theme, engine, row and pose)");
}

void test_poses() {
    Rig rig;
    rig.load(make_default_project());
    for (const InstrumentType type : SYNTHS) {
        ui::AppState s = instrument_screen(rig, type, ui::theme_classic());
        Screen screen;
        std::set<std::vector<uint32_t>> seen;
        for (int frame = 0; frame <= ui::SYNTH_ART_FRAMES; ++frame) {
            s.synthArtFrame = frame;
            const auto a = screen.draw(s);
            CHECK(a == screen.draw(s));   // one pose, one picture: an unchanged pose is not presented
            seen.insert(a);
        }
        CHECK(seen.size() >= 5);   // it moves

        // A theme change shows in the next frame drawn: only the new theme's colours in the box.
        s.theme = ui::theme_phosphor();
        s.synthArtFrame = 1;
        ui::Canvas box;
        box.fill_rect(0, 0, ui::DESIGN_W, ui::DESIGN_H, s.theme.background);
        ui::draw_synth_art(box, 0, 0, va_engine_index(type), 1, s.theme);
        std::set<uint32_t> colors(box.pixels(), box.pixels() + ui::DESIGN_W * ui::DESIGN_H);
        for (const uint32_t c : colors) {
            const uint32_t r = (c >> 16) & 0xFF, g = (c >> 8) & 0xFF, b = c & 0xFF;
            CHECK(g >= r && g >= b);   // PHOSPHOR is one green
        }
    }

    // Other instruments have no drawing.
    for (const InstrumentType type : {InstrumentType::SAMPLER, InstrumentType::FM, InstrumentType::MACRO}) {
        Project& p = rig.host.edit_project();
        p.instruments[0].instrumentType = type;
        ui::AppState s;
        s.project       = &p;
        s.currentScreen = ui::ScreenType::INSTRUMENT;
        Screen screen;
        s.settings.synthArt = false;
        const auto bare = screen.draw(s);
        s.settings.synthArt = true;
        s.synthArtFrame = 3;
        CHECK(screen.draw(s) == bare);
    }

    std::set<int> frames;
    for (long long ms = 0; ms < 2000; ++ms) {
        const int f = ui::synth_art_frame(ms);
        CHECK(f >= 1 && f <= ui::SYNTH_ART_FRAMES);
        CHECK(f == ui::synth_art_frame(ms - ms % ui::SYNTH_ART_FRAME_MS));
        frames.insert(f);
    }
    CHECK(static_cast<int>(frames.size()) == ui::SYNTH_ART_FRAMES);
    std::puts("ok: poses move at 8 a second, follow the theme, and only synths have them");
}

// The pose moves while the instrument sounds, and rests otherwise.
void test_follows_the_sound() {
    for (const InstrumentType type : SYNTHS) {
        Rig rig;
        Project p = make_default_project();
        p.instruments[0].instrumentType = type;
        va_apply_preset(p.instruments[0], synth::va::engine(va_engine_index(type)), 1);
        rig.load(p);
        ui::AppState s = instrument_screen(rig, type, ui::theme_classic());
        ui::EngineFeed feed;
        float out[256 * 2];
        const auto blocks = [&](int n) {
            for (int i = 0; i < n; ++i) {
                rig.host.poll();
                rig.engine->processLiveBlock(out, 256, 2, 48000.0f);
            }
        };
        long long now = 1000;
        const auto poll = [&]() {
            feed.poll(*rig.engine, rig.host, s, now);
            return s.synthArtFrame;
        };

        blocks(4);
        CHECK(poll() == 0);
        CHECK(!rig.engine->isInstrumentSounding(0));

        rig.host.preview_instrument(0);
        blocks(8);
        CHECK(rig.engine->isInstrumentSounding(0));
        CHECK(!rig.engine->isInstrumentSounding(1));
        CHECK(poll() == ui::synth_art_frame(now));
        now += ui::SYNTH_ART_FRAME_MS;
        CHECK(poll() == ui::synth_art_frame(now));

        s.settings.synthArt = false;
        CHECK(poll() == 0);
        s.settings.synthArt = true;
        s.currentScreen = ui::ScreenType::PHRASE;
        CHECK(poll() == 0);
        s.currentScreen = ui::ScreenType::INSTRUMENT;
        s.currentInstrument = 1;
        CHECK(poll() == 0);
        s.currentInstrument = 0;

        rig.host.stop_preview(/*cut=*/true);
        blocks(400);   // ~2 s: past the fade
        CHECK(!rig.engine->isInstrumentSounding(0));
        CHECK(poll() == 0);
    }
    std::puts("ok: the drawing moves while its instrument sounds, and only then");
}

// SETTINGS > SYNTH ART: there on every platform, below THEME, on by default, and kept.
void test_switch() {
    ui::SettingsValues v;
    CHECK(v.synthArt);
    for (const ui::PlatformCaps& caps : {ui::PlatformCaps::android(false), ui::PlatformCaps::sdl(false),
                                         ui::PlatformCaps::converged(false)}) {
        CHECK(ui::settings_row_visible(ui::SettingsRow::SYNTH_ART, caps));
        CHECK(ui::settings_next_visible_row(static_cast<int>(ui::SettingsRow::THEME), 1, caps) ==
              static_cast<int>(ui::SettingsRow::SYNTH_ART));
    }

    ui::SettingsModule module;
    ui::Theme theme = ui::theme_classic();
    ui::InputAction off;
    off.type  = ui::ActionType::SET_VALUE;
    off.value = 0;
    module.handle_input(v, theme, ui::PlatformCaps::sdl(false),
                        static_cast<int>(ui::SettingsRow::SYNTH_ART), 1, off);
    CHECK(!v.synthArt);

    ui::StdFileSystem fs("look_test_settings");
    CHECK(ui::save_settings(fs, v, ui::theme_phosphor()));
    ui::SettingsValues back;
    ui::Theme backTheme;
    CHECK(ui::load_settings(fs, back, backTheme));
    CHECK(!back.synthArt);
    CHECK(backTheme.name == "PHOSPHOR");
    std::remove(fs.settings_path().c_str());
    std::puts("ok: SYNTH ART is a setting on every platform and is saved");
}

void test_phosphor() {
    bool listed = false;
    for (const ui::Theme& t : ui::theme_builtins()) listed |= t.name == "PHOSPHOR";
    CHECK(listed);
    const ui::Theme t = ui::theme_by_name("PHOSPHOR", ui::VisualizerType::OCTA);
    CHECK(t.name == "PHOSPHOR" && t.background == 0xFF000000 && t.vizBackground == 0xFF000000);
    for (const ui::ThemeColor& c : ui::THEME_COLORS) {
        const uint32_t v = t.*c.field;
        const uint32_t r = (v >> 16) & 0xFF, g = (v >> 8) & 0xFF, b = v & 0xFF;
        CHECK(g >= r && g >= b);
    }
    CHECK(ui::theme_violations(t, /*generator=*/false).empty());   // no `!` in the theme editor
    std::puts("ok: PHOSPHOR is green on black, with no clashing colours");
}

ptshell::Image skin_png(const std::string& name) {
    const std::string bytes = read_file(std::string(PT_REPO_DIR) + "/app/src/main/assets/themes/oled/" + name);
    CHECK(!bytes.empty());
    ptshell::Image img = ptshell::decode_png(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size());
    CHECK(img.ok());
    return img;
}

void test_oled_skin() {
    const ptshell::DeviceSkinDef& d = ptshell::kDeviceSkins[ptshell::device_skin_index("oled")];
    CHECK(std::string(d.displayName) == "OLED" && d.casingFillArgb == 0xFF000000);
    CHECK(d.art == ptshell::SkinArt::Chrome);

    for (const char* panel : {"bg_top_panel.png", "bg_branding_panel.png", "bg_button_backing.png",
                              "bg_screen_bezel.png"}) {
        for (const uint32_t p : skin_png(panel).pixels) CHECK(p == 0xFF000000);
    }
    for (const char* key : {"btn_square", "btn_square_dark", "btn_wide"}) {
        std::string up = key, down = key;
        const size_t dark = up.find("_dark");
        if (dark != std::string::npos) {
            up = "btn_square_normal_dark.png";
            down = "btn_square_pressed_dark.png";
        } else {
            up += "_normal.png";
            down += "_pressed.png";
        }
        const ptshell::Image a = skin_png(up), b = skin_png(down);
        const auto mid = [](const ptshell::Image& i) {
            return i.pixels[static_cast<size_t>(i.height / 2 * i.width + i.width / 2)];
        };
        CHECK((a.pixels[0] >> 24) == 0 && (b.pixels[0] >> 24) == 0);   // clear round the key
        CHECK(mid(a) == 0xFF000000);                                  // a black key
        CHECK((mid(b) & 0xFF) >= 0x20 && (mid(b) & 0xFF) <= 0x40);    // pressed: a dim fill
        uint32_t outline = 0;
        for (const uint32_t p : a.pixels) outline = std::max(outline, p >> 24 == 0xFF ? p & 0xFF : 0u);
        CHECK(outline >= 0x30 && outline <= 0x60);                    // a thin dim outline
    }
    std::puts("ok: the OLED skin is black, its keys outlined, and a press shows");
}

void screenshots(const std::string& dir) {
    Rig rig;
    rig.load(make_default_project());
    for (int e = 0; e < 4; ++e) {
        for (const ui::Theme& theme : {ui::theme_default(), ui::theme_phosphor()}) {
            ui::AppState s = instrument_screen(rig, SYNTHS[e], theme);
            Screen screen;
            const std::string stem = dir + "/instrument-" + SYNTH_FILES[e] +
                                     (theme.name == "PHOSPHOR" ? "-phosphor" : "-blue");
            write_ppm(stem + ".ppm", screen.draw(s));
            s.synthArtFrame = 3;
            write_ppm(stem + "-playing.ppm", screen.draw(s));
        }
        ui::AppState s = instrument_screen(rig, SYNTHS[e], ui::theme_phosphor());
        s.instrumentCursor = {ui::instrument_row_count(SYNTHS[e]) - 1, 1};
        Screen screen;
        write_ppm(dir + "/instrument-" + SYNTH_FILES[e] + "-scrolled.ppm", screen.draw(s));
    }

    ui::AppState s;
    s.project       = &rig.host.edit_project();
    s.currentScreen = ui::ScreenType::SETTINGS;
    s.caps          = ui::PlatformCaps::sdl(false);
    s.theme         = ui::theme_phosphor();
    s.settingsCursor = {static_cast<int>(ui::SettingsRow::SYNTH_ART), 1};
    Screen screen;
    write_ppm(dir + "/settings-phosphor.ppm", screen.draw(s));
    s.helpFull = true;
    write_ppm(dir + "/settings-help.ppm", screen.draw(s));
    s.helpFull      = false;
    s.currentScreen = ui::ScreenType::PHRASE;
    Project& p = *s.project;
    p.phrases[0].steps[0].note = Note{0, 4};
    p.phrases[0].steps[4].note = Note{7, 4};
    write_ppm(dir + "/phrase-phosphor.ppm", screen.draw(s));
    s.currentScreen = ui::ScreenType::MIXER;
    write_ppm(dir + "/mixer-phosphor.ppm", screen.draw(s));
}

double now_us() {
    using namespace std::chrono;
    return duration_cast<duration<double, std::micro>>(steady_clock::now().time_since_epoch()).count();
}

// Median and range over 9 runs of `n` calls, microseconds per call.
template <typename F>
void cost(const char* what, int n, F f) {
    std::vector<double> runs;
    for (int r = 0; r < 9; ++r) {
        const double t0 = now_us();
        for (int i = 0; i < n; ++i) f(i);
        runs.push_back((now_us() - t0) / n);
    }
    std::sort(runs.begin(), runs.end());
    std::printf("cost: %-28s median %7.1f us, range %.1f..%.1f (9 runs of %d)\n", what, runs[4], runs[0],
                runs[8], n);
}

void measure() {
    Rig rig;
    rig.load(make_default_project());
    for (int e = 0; e < 4; ++e) {
        ui::Canvas c;
        const ui::Theme t = ui::theme_classic();
        cost((std::string("drawing only, ") + SYNTH_FILES[e]).c_str(), 5000,
             [&](int i) { ui::draw_synth_art(c, 226, 250, e, 1 + i % ui::SYNTH_ART_FRAMES, t); });
    }
    ui::AppState s = instrument_screen(rig, InstrumentType::POLY, ui::theme_classic());
    Screen screen;
    for (const bool on : {false, true}) {
        s.settings.synthArt = on;
        cost(on ? "INSTRUMENT frame, art on" : "INSTRUMENT frame, art off", 1000, [&](int i) {
            s.synthArtFrame = 1 + i % ui::SYNTH_ART_FRAMES;
            screen.layout.draw(screen.canvas, s);
        });
    }
}

}  // namespace

int main(int argc, char** argv) {
    test_phosphor();
    test_oled_skin();
    test_switch();
    test_covers_nothing();
    test_poses();
    test_follows_the_sound();
    if (argc > 2 && std::strcmp(argv[1], "--shots") == 0) screenshots(argv[2]);
    if (argc > 1 && std::strcmp(argv[1], "--cost") == 0) measure();
    return 0;
}
