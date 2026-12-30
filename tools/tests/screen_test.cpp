// screen_test — the screen keeps one size, a held button pushes nothing, and only the simulated buttons
// take a touch. The shell's real layout, video, input and touch code, on SDL's dummy video driver.
//
//   screen_test               the checks
//   screen_test --shots DIR   the checks, and the screens as PPM files in DIR
#include "common.h"

#include <algorithm>
#include <cstring>

#include "sdl/sdl-input.h"
#include "sdl/sdl-touch.h"
#include "sdl/sdl-video.h"
#include "skin/device_skin.h"
#include "skin/portrait2.h"
#include "ui/guide.h"
#include "ui/layout.h"
#include "ui/overlays.h"

namespace ui = pt::ui;
namespace tl = pt::ui::touch_layout;

namespace {

static_assert(ui::DESIGN_W == 640 && ui::DESIGN_H == 480, "the screen is 640x480");

const ui::ScreenType SCREENS[] = {
    ui::ScreenType::SONG,     ui::ScreenType::CHAIN,       ui::ScreenType::PHRASE,   ui::ScreenType::INSTRUMENT,
    ui::ScreenType::TABLE,    ui::ScreenType::PROJECT,     ui::ScreenType::GROOVE,   ui::ScreenType::SCALE,
    ui::ScreenType::MODS,     ui::ScreenType::INST_POOL,   ui::ScreenType::MIXER,    ui::ScreenType::EFFECTS,
    ui::ScreenType::SETTINGS, ui::ScreenType::MIDI,        ui::ScreenType::MIDI_MAP, ui::ScreenType::FILE_BROWSER,
    ui::ScreenType::SAMPLE_EDITOR, ui::ScreenType::BOOM,      ui::ScreenType::RACK,     ui::ScreenType::MIDI_FEEL};

bool full_screen(ui::ScreenType s) {
    return s == ui::ScreenType::FILE_BROWSER || s == ui::ScreenType::SAMPLE_EDITOR;
}

// Everything that can be up over a screen.
// A table with one synth and a sequencer cabled to it, on the sequencer's screen.
void sequencer_table(ui::AppState& s, pt::tabletop::SeqKind kind) {
    pt::tabletop::State& t = s.tabletop;
    t.open                 = true;
    t.screen               = pt::tabletop::Screen::SEQ;
    t.seq                  = static_cast<int>(kind);
    t.rig.count            = 1;
    t.rig.device[0].kind   = pt::tabletop::DeviceKind::ACID;
    t.rig.device[0].tracks[0]  = 3;
    t.rig.device[0].trackCount = 1;
    t.rig.seq[t.seq].placed  = true;
    t.rig.seq[t.seq].part[0] = 0;
}

const struct { const char* name; void (*open)(ui::AppState&); } POPUPS[] = {
    {"loading", [](ui::AppState& s) { s.loading.running = true; }},
    {"confirm", [](ui::AppState& s) {
         s.confirm.open(ui::ConfirmDialogState::Kind::TOP_PANEL, ui::ConfirmDialogState::TOP_PANEL_YES);
     }},
    {"sample-close", [](ui::AppState& s) {
         s.currentScreen = ui::ScreenType::SAMPLE_EDITOR;
         s.sampleEditor.showConfirmClose = true;
     }},
    {"render", [](ui::AppState& s) { s.renderDialog.isOpen = true; }},
    {"help", [](ui::AppState& s) { s.helpFull = true; }},
    {"qwerty", [](ui::AppState& s) { s.qwerty.isOpen = true; }},
    {"theme", [](ui::AppState& s) { s.currentScreen = ui::ScreenType::SETTINGS; s.themeEditor.isOpen = true; }},
    {"eq", [](ui::AppState& s) { s.eq.isOpen = true; }},
    {"arp", [](ui::AppState& s) { s.arp.isOpen = true; }},
    {"send", [](ui::AppState& s) { s.sendEditor.isOpen = true; }},
    {"stretch", [](ui::AppState& s) {
         s.currentScreen = ui::ScreenType::SAMPLE_EDITOR;
         s.sampleEditor.stretchOpen = true;
     }},
    {"fx-helper", [](ui::AppState& s) { s.fxHelper.isOpen = true; }},
    {"map-picker", [](ui::AppState& s) { s.mapPicker.isOpen = true; }},
    {"folder-picker", [](ui::AppState& s) { s.folderPicker.isOpen = true; }},
    {"instrument-picker", [](ui::AppState& s) { s.instrumentPicker.isOpen = true; }},
    {"sf-preset-picker", [](ui::AppState& s) { s.sfPresetPicker.isOpen = true; }},
    {"macro-model-picker", [](ui::AppState& s) { s.macroModelPicker.isOpen = true; }},
    {"tabletop", [](ui::AppState& s) {
         s.currentScreen = ui::ScreenType::PROJECT;
         s.tabletop.open = true;
     }},
    {"tabletop-desk", [](ui::AppState& s) {
         s.currentScreen = ui::ScreenType::PROJECT;
         s.tabletop.open   = true;
         s.tabletop.screen = pt::tabletop::Screen::DESK;
     }},
    {"tabletop-live4", [](ui::AppState& s) {
         s.currentScreen = ui::ScreenType::PROJECT;
         s.tabletop.open      = true;
         s.tabletop.screen    = pt::tabletop::Screen::DESK;
         s.tabletop.rig.mixer = pt::tabletop::MixerKind::LIVE;
     }},
    {"tabletop-live4-cables", [](ui::AppState& s) {
         s.currentScreen = ui::ScreenType::PROJECT;
         s.tabletop.open      = true;
         s.tabletop.screen    = pt::tabletop::Screen::CABLES;
         s.tabletop.rig.mixer = pt::tabletop::MixerKind::LIVE;
     }},
    {"tabletop-mixers", [](ui::AppState& s) {
         s.currentScreen   = ui::ScreenType::PROJECT;
         s.tabletop.open   = true;
         s.tabletop.screen = pt::tabletop::Screen::SHELF;
         s.tabletop.tab    = pt::tabletop::SHELF_MIXERS;
     }},
    {"tabletop-shelf", [](ui::AppState& s) {
         s.currentScreen   = ui::ScreenType::PROJECT;
         s.tabletop.open   = true;
         s.tabletop.screen = pt::tabletop::Screen::SHELF;
         s.tabletop.tab    = 1;
     }},
    {"tabletop-device", [](ui::AppState& s) {
         s.currentScreen             = ui::ScreenType::PROJECT;
         s.tabletop.open             = true;
         s.tabletop.screen           = pt::tabletop::Screen::DEVICE;
         s.tabletop.rig.count        = 1;
         s.tabletop.rig.device[0].kind = pt::tabletop::DeviceKind::SUCKER;
     }},
    {"tabletop-crate", [](ui::AppState& s) {
         s.currentScreen               = ui::ScreenType::PROJECT;
         s.tabletop.open               = true;
         s.tabletop.screen             = pt::tabletop::Screen::DEVICE;
         s.tabletop.rig.count          = 1;
         s.tabletop.rig.device[0].kind = pt::tabletop::DeviceKind::CRATE;
     }},
    {"tabletop-rec", [](ui::AppState& s) {
         s.currentScreen               = ui::ScreenType::PROJECT;
         s.tabletop.open               = true;
         s.tabletop.screen             = pt::tabletop::Screen::DEVICE;
         s.tabletop.rig.count          = 1;
         s.tabletop.rig.device[0].kind = pt::tabletop::DeviceKind::ACID;
         s.tabletop.view[0].row        = pt::tabletop::Row::PATTERN;
         s.tabletop.view[0].slot       = pt::tabletop::SLOT_REC;
         s.tabletop.rec.armed          = true;
     }},
    {"tabletop-rack", [](ui::AppState& s) {
         s.currentScreen   = ui::ScreenType::PROJECT;
         s.tabletop.open   = true;
         s.tabletop.screen = pt::tabletop::Screen::RACK;
         s.tabletop.rack   = 2;
     }},
    {"tabletop-box", [](ui::AppState& s) {
         s.currentScreen   = ui::ScreenType::PROJECT;
         s.tabletop.open   = true;
         s.tabletop.screen = pt::tabletop::Screen::BOX;
         s.tabletop.rack   = songcore::BUS_DEL;
     }},
    {"tabletop-orbit", [](ui::AppState& s) {
         s.currentScreen = ui::ScreenType::PROJECT;
         sequencer_table(s, pt::tabletop::SeqKind::ORBIT);
         s.tabletop.rig.device[0].kind = pt::tabletop::DeviceKind::DRUM;
         s.tabletop.seqView[s.tabletop.seq].row = pt::tabletop::SeqRow::KNOBS;
     }},
    {"tabletop-knobrow", [](ui::AppState& s) {
         s.currentScreen = ui::ScreenType::PROJECT;
         sequencer_table(s, pt::tabletop::SeqKind::KNOB_ROW);
     }},
    {"tabletop-cables", [](ui::AppState& s) {
         s.currentScreen   = ui::ScreenType::PROJECT;
         s.tabletop.open   = true;
         s.tabletop.screen = pt::tabletop::Screen::CABLES;
     }},
    {"tabletop-midi", [](ui::AppState& s) {
         s.currentScreen = ui::ScreenType::PROJECT;
         sequencer_table(s, pt::tabletop::SeqKind::QUADKEY);
         s.tabletop.screen    = pt::tabletop::Screen::CABLES;
         s.tabletop.cablePage = 1;
     }},
    {"tabletop-quadkey", [](ui::AppState& s) {
         s.currentScreen = ui::ScreenType::PROJECT;
         sequencer_table(s, pt::tabletop::SeqKind::QUADKEY);
     }},
    {"tabletop-minikey", [](ui::AppState& s) {
         s.currentScreen = ui::ScreenType::PROJECT;
         sequencer_table(s, pt::tabletop::SeqKind::MINIKEY);
         s.tabletop.arp         = true;
         s.tabletop.chord.notes = {48, 52, 55, -1, -1, -1, -1, -1};
     }},
};

const struct { const char* name; bool ui::AppState::* held; } HELD[] = {
    {"a", &ui::AppState::aHeld},           {"b", &ui::AppState::bHeld},
    {"l", &ui::AppState::lHeld},           {"r", &ui::AppState::rHeld},
    {"select", &ui::AppState::selectHeld}, {"start", &ui::AppState::startHeld},
};

struct Frame {
    ui::TrackerLayout layout;
    ui::Canvas        canvas;

    std::vector<uint32_t> draw(const ui::AppState& s) {
        layout.draw(canvas, s);
        CHECK(canvas.pitch_bytes() == 640 * 4);
        return std::vector<uint32_t>(canvas.pixels(), canvas.pixels() + 640 * 480);
    }
};

std::string g_shots;

void shot(const std::string& name, const std::vector<uint32_t>& px) {
    if (g_shots.empty()) return;
    std::ofstream f(g_shots + "/" + name + ".ppm", std::ios::binary);
    f << "P6\n640 480\n255\n";
    for (const uint32_t p : px) {
        const char rgb[3] = {static_cast<char>(p >> 16), static_cast<char>(p >> 8), static_cast<char>(p)};
        f.write(rgb, 3);
    }
}

// Do two frames differ outside the top panel? `map`: the right bar may differ too (R lights a letter).
bool differs_outside_panel(const std::vector<uint32_t>& a, const std::vector<uint32_t>& b, bool map) {
    for (int y = 0; y < 480; ++y)
        for (int x = 0; x < 640; ++x) {
            if (x >= ui::SIDE_SPACER && x < ui::SIDE_SPACER + ui::HelpPanelModule::WIDTH &&
                y >= ui::SCREEN_SPACER && y < ui::SCREEN_SPACER + ui::HelpPanelModule::HEIGHT)
                continue;
            if (map && x >= ui::RIGHT_BAR_X && y >= ui::EDITOR_Y) continue;
            if (a[static_cast<size_t>(y * 640 + x)] != b[static_cast<size_t>(y * 640 + x)]) return true;
        }
    return false;
}

// Every screen, theme, TOP PANEL value and held button: the frame is 640x480, and holding a button
// changes the top panel only - nothing below it moves.
void test_nothing_is_pushed(songcore::Project& project) {
    std::vector<ui::Theme> themes = ui::theme_builtins();
    Frame frame;
    int   frames = 0;
    for (const ui::Theme& theme : themes) {
        for (const ui::VisualizerType panel : ui::SettingsModule::top_panel_cycle()) {
            for (const ui::ScreenType screen : SCREENS) {
                ui::AppState s;
                s.project              = &project;
                s.theme                = theme;
                s.theme.visualizerType = panel;
                s.currentScreen        = screen;
                const std::vector<uint32_t> idle = frame.draw(s);
                for (const auto& h : HELD) {
                    s.*h.held = true;
                    const std::vector<uint32_t> held = frame.draw(s);
                    ++frames;
                    // The locks' own box aside (none are locked here), only the panel may change.
                    CHECK(!differs_outside_panel(idle, held, h.held == &ui::AppState::rHeld && !full_screen(screen)));
                    CHECK(ui::guide_held(s) == (held != idle) || panel == ui::VisualizerType::GUIDE);
                    if (theme.name == "BLUE" && panel == ui::VisualizerType::OCTA)
                        shot("screen" + std::to_string(static_cast<int>(screen)) + "-held-" + h.name, held);
                    s.*h.held = false;
                }
            }
        }
    }
    std::printf("ok: a held button changes the top panel only (%d frames)\n", frames);
}

void test_popups(songcore::Project& project) {
    Frame frame;
    for (const auto& popup : POPUPS) {
        for (const ui::Theme& theme : ui::theme_builtins()) {
            ui::AppState s;
            s.project = &project;
            s.theme   = theme;
            popup.open(s);
            CHECK(ui::top_overlay(s) != nullptr);
            const std::vector<uint32_t> idle = frame.draw(s);
            for (const auto& h : HELD) {
                s.*h.held = true;
                const std::vector<uint32_t> held = frame.draw(s);
                const bool named = ui::guide_held(s);
                // TABLETOP covers the top panel: it names a held button in its two lines at the bottom.
                if (s.tabletop.open) CHECK(std::equal(idle.begin(), idle.begin() + 640 * 428, held.begin()));
                else if (!named) CHECK(!differs_outside_panel(idle, held, true));
                if (theme.name == "BLUE" && std::strcmp(h.name, "l") == 0)
                    shot(std::string("popup-") + popup.name + "-held-l", held);
                s.*h.held = false;
            }
        }
    }
    std::printf("ok: every popup draws in the 640x480 frame\n");
}

// ─── The window: where the 640x480 frame lands ───────────────────────────────────────────────────

struct Size {
    int w, h;
};
const Size PHONES[] = {{720, 1600},  {800, 1280},  {1008, 2244}, {1080, 2340}, {1080, 2400},
                       {1200, 1920}, {1280, 2856}, {1344, 2992}, {1440, 3120}};

bool same(const SDL_Rect& a, const SDL_Rect& b) { return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h; }

void set_skin(ptshell::PortraitSkin& portrait, const ptshell::DeviceSkinDef& d) {
    portrait.set_skin(d.casingFillArgb, d.labelRgb, d.bezelThicknessX, d.art);
}

// The portrait skins: the screen's size depends on the output and SCALING only.
void test_skins() {
    ptshell::PortraitSkin portrait;
    for (const Size out : PHONES) {
        for (const bool fit : {false, true}) {
            SDL_Rect first{};
            for (int i = 0; i < ptshell::kDeviceSkinCount; ++i) {
                set_skin(portrait, ptshell::kDeviceSkins[i]);
                portrait.layout(out.w, out.h, true, fit);
                CHECK(portrait.active());
                const SDL_Rect fr = portrait.frame_rect();
                if (i == 0) first = fr;
                if (fr.w != first.w || fr.h != first.h) {
                    std::fprintf(stderr, "%dx%d fit=%d skin %s: screen %dx%d, not %dx%d\n", out.w, out.h, fit,
                                 ptshell::kDeviceSkins[i].id, fr.w, fr.h, first.w, first.h);
                    CHECK(false);
                }
                // A theme does not move it.
                for (const ui::Theme& theme : ui::theme_builtins()) {
                    portrait.set_theme(theme.background, theme.textValue);
                    portrait.layout(out.w, out.h, true, fit);
                    CHECK(same(portrait.frame_rect(), fr));
                }
            }
            std::printf("ok: %dx%d %-7s every skin's screen is %dx%d\n", out.w, out.h, fit ? "FIT" : "INTEGER",
                        first.w, first.h);
        }
    }
}

// The window itself: presenting any screen, popup dim or letterbox colour leaves the frame's rect.
void test_window(songcore::Project& project) {
    SdlVideo video;
    CHECK(video.open("screen_test", 1280, 720));
    Frame frame;
    for (const ScalingMode mode : {ScalingMode::INTEGER, ScalingMode::FIT}) {
        video.set_scaling(mode);
        const SDL_Rect first = video.frame_rect();
        CHECK(first.w > 0 && first.h > 0);
        for (const ui::ScreenType screen : SCREENS) {
            ui::AppState s;
            s.project       = &project;
            s.currentScreen = screen;
            for (const bool held : {false, true}) {
                s.lHeld = held;
                frame.draw(s);
                video.present(frame.canvas, s.theme.background, {}, 0, held ? ui::MODAL_BACKDROP : 0);
                CHECK(same(video.frame_rect(), first));
            }
        }
    }
    video.close();
    std::printf("ok: the window's frame keeps its rect over every screen\n");
}

// ─── Touch and mouse ─────────────────────────────────────────────────────────────────────────────

// As app.cpp routes them: a finger to the touch layer, everything else to the input.
struct Pointer {
    SdlInput          input;
    SdlTouch          touch;
    ui::StickyButtons sticky;
    int               w = 0, h = 0;

    void send(const SDL_Event& e) {
        if (e.type == SDL_FINGERDOWN || e.type == SDL_FINGERUP || e.type == SDL_FINGERMOTION)
            touch.handle_finger(e, input, sticky, 1000);
        else
            input.handle_event(e, 1000);
    }
    void finger(Uint32 type, int x, int y, SDL_FingerID id = 1) {
        SDL_Event e{};
        e.type             = type;
        e.tfinger.fingerId = id;
        e.tfinger.x        = (static_cast<float>(x) + 0.5f) / static_cast<float>(w);
        e.tfinger.y        = (static_cast<float>(y) + 0.5f) / static_cast<float>(h);
        send(e);
    }
    void mouse(Uint32 type, int x, int y, Uint8 button) {
        SDL_Event e{};
        e.type = type;
        if (type == SDL_MOUSEMOTION) {
            e.motion.x = x; e.motion.y = y; e.motion.state = SDL_BUTTON_LMASK;
        } else if (type == SDL_MOUSEWHEEL) {
            e.wheel.x = 1; e.wheel.y = -1;
        } else {
            e.button.x = x; e.button.y = y; e.button.button = button; e.button.clicks = 2;
        }
        send(e);
    }
    bool silent() {
        ui::ButtonEvent be;
        for (int i = 0; i < static_cast<int>(ui::Button::COUNT); ++i)
            if (input.is_held(static_cast<ui::Button>(i))) return false;
        return !input.poll(be);
    }

    // Tap, drag and click everywhere on `r`.
    int poke(const SDL_Rect& r) {
        int points = 0;
        for (int y = r.y; y < r.y + r.h; y += 8) {
            for (int x = r.x; x < r.x + r.w; x += 8) {
                finger(SDL_FINGERDOWN, x, y);
                finger(SDL_FINGERMOTION, x + 4, y + 4);
                finger(SDL_FINGERUP, x + 4, y + 4);
                for (const Uint8 b : {SDL_BUTTON_LEFT, SDL_BUTTON_MIDDLE, SDL_BUTTON_RIGHT, SDL_BUTTON_X1}) {
                    mouse(SDL_MOUSEBUTTONDOWN, x, y, b);
                    mouse(SDL_MOUSEMOTION, x + 4, y + 4, b);
                    mouse(SDL_MOUSEBUTTONUP, x + 4, y + 4, b);
                }
                mouse(SDL_MOUSEWHEEL, x, y, 0);
                CHECK(silent());
                ++points;
            }
        }
        return points;
    }

    // The control: a finger on each simulated button does press it.
    void buttons(const tl::BoxRects& box, int ox, int oy) {
        for (int i = 0; i < box.count; ++i) {
            const tl::ButtonRect& br = box.r[i];
            const int x = ox + br.x + br.w / 2, y = oy + br.y + br.h / 2;
            finger(SDL_FINGERDOWN, x, y);
            ui::ButtonEvent be;
            CHECK(input.poll(be) && be.button == br.button && be.action == ui::ButtonAction::PRESSED);
            finger(SDL_FINGERUP, x, y);
            CHECK(input.poll(be) && be.button == br.button && be.action == ui::ButtonAction::RELEASED);
        }
    }
};

void test_touch_portrait() {
    int points = 0;
    for (const Size out : PHONES) {
        for (int i = 0; i < ptshell::kDeviceSkinCount; ++i) {
            for (const bool fit : {false, true}) {
                ptshell::PortraitSkin portrait;
                set_skin(portrait, ptshell::kDeviceSkins[i]);
                portrait.layout(out.w, out.h, true, fit);
                Pointer p;
                p.w = out.w;
                p.h = out.h;
                p.touch.set_enabled(true);
                p.touch.layout_portrait2(portrait.cluster_rect(), portrait.button_rects(), out.w, out.h);
                CHECK(p.touch.active());
                points += p.poke(portrait.frame_rect());
                points += p.poke(portrait.screen_rect());   // the glass around it, too
                p.buttons(portrait.button_rects(), portrait.cluster_rect().x, portrait.cluster_rect().y);
                // A finger that starts on the screen and slides onto a button presses nothing.
                const tl::ButtonRect& br = portrait.button_rects().r[0];
                p.finger(SDL_FINGERDOWN, portrait.frame_rect().x + 1, portrait.frame_rect().y + 1);
                p.finger(SDL_FINGERMOTION, portrait.cluster_rect().x + br.x + 1, portrait.cluster_rect().y + br.y + 1);
                CHECK(p.silent());
            }
        }
    }
    std::printf("ok: portrait: no touch or click on the screen does anything (%d points)\n", points);
}

void test_touch_landscape() {
    int points = 0;
    for (const Size out : {Size{2400, 1080}, Size{2340, 1080}, Size{1920, 720}}) {
        const int scale = std::max(1, std::min(out.w / 640, out.h / 480));
        const SDL_Rect frame{(out.w - 640 * scale) / 2, (out.h - 480 * scale) / 2, 640 * scale, 480 * scale};
        Pointer p;
        p.w = out.w;
        p.h = out.h;
        p.touch.set_enabled(true);
        p.touch.layout(frame, out.w, out.h);
        CHECK(p.touch.active());
        points += p.poke(frame);
        p.buttons(tl::left_rects(frame.x, out.h), 0, 0);
        p.buttons(tl::right_rects(out.w - frame.x - frame.w, out.h), frame.x + frame.w, 0);
        // With no on-screen buttons (a controller plugged in), the whole window is silent.
        p.touch.set_enabled(false);
        p.touch.layout(frame, out.w, out.h);
        points += p.poke(SDL_Rect{0, 0, out.w, out.h});
    }
    std::printf("ok: landscape: no touch or click on the screen does anything (%d points)\n", points);
}

}  // namespace

int main(int argc, char** argv) {
    if (argc > 2 && std::strcmp(argv[1], "--shots") == 0) g_shots = argv[2];
    SDL_setenv("SDL_VIDEODRIVER", "dummy", 1);
    SDL_SetMainReady();
    CHECK(SDL_Init(SDL_INIT_VIDEO) == 0);

    songcore::Project project = songcore::make_default_project();
    test_nothing_is_pushed(project);
    test_popups(project);
    test_skins();
    test_window(project);
    test_touch_portrait();
    test_touch_landscape();
    SDL_Quit();
    return 0;
}
