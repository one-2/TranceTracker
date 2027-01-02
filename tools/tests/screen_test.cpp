// screen_test — the screen keeps one size, a held button pushes nothing, and only the simulated buttons
// take a touch. The shell's real layout, video, input and touch code, on SDL's dummy video driver.
//
//   screen_test               the checks
//   screen_test --shots DIR   the checks, and the screens as PPM files in DIR
#include "common.h"

#include <algorithm>
#include <cstring>
#include <filesystem>

#include "sdl/sdl-input.h"
#include "sdl/sdl-touch.h"
#include "sdl/sdl-video.h"
#include "skin/device_skin.h"
#include "skin/portrait2.h"
#include "skin/font.h"
#include "skin/image.h"
#include "skin/skin.h"
#include "tabletop/state.h"
#include "ui/guide.h"
#include "ui/help_topic.h"
#include "ui/modules/settings_editor.h"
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
    {"tabletop-fm", [](ui::AppState& s) {
         s.currentScreen               = ui::ScreenType::PROJECT;
         s.tabletop.open               = true;
         s.tabletop.screen             = pt::tabletop::Screen::DEVICE;
         s.tabletop.rig.count          = 1;
         s.tabletop.rig.device[0].kind = pt::tabletop::DeviceKind::FM;
     }},
    {"tabletop-soundfont", [](ui::AppState& s) {
         s.currentScreen               = ui::ScreenType::PROJECT;
         s.tabletop.open               = true;
         s.tabletop.screen             = pt::tabletop::Screen::DEVICE;
         s.tabletop.rig.count          = 1;
         s.tabletop.rig.device[0].kind = pt::tabletop::DeviceKind::SOUNDFONT;
     }},
    {"tabletop-midiout", [](ui::AppState& s) {
         s.currentScreen               = ui::ScreenType::PROJECT;
         s.tabletop.open               = true;
         s.tabletop.screen             = pt::tabletop::Screen::DEVICE;
         s.tabletop.rig.count          = 1;
         s.tabletop.rig.device[0].kind = pt::tabletop::DeviceKind::MIDI;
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
                CHECK(!differs_outside_panel(idle, held, true));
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
    portrait.set_skin(d.casingFillArgb, d.labelRgb, d.bezelThicknessX, d.art, d.faders);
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

// ─── The faders on the case ──────────────────────────────────────────────────────────────────────

bool overlap(const tl::LayoutRect& a, const tl::ButtonRect& b) {
    return a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h;
}

// The faders stand clear of the buttons, inside their box; a finger takes a cap and drags it from
// where it was; nothing else moves one.
void check_faders(Pointer& p, const tl::FaderRects& faders, const tl::BoxRects& buttons, int ox, int oy, int boxW,
                  int boxH) {
    std::vector<std::pair<int, int>> moves;
    p.touch.on_fader = [&](int i, int pos) { moves.emplace_back(i, pos); };
    ptshell::FaderFaces faces{};
    faces[1].pos = 100;
    p.touch.set_faders(faces);
    for (int i = 0; i < tl::FADERS; ++i) {
        const tl::LayoutRect& r = faders.fader[i];
        CHECK(r.w >= 8 && 2 * r.h >= 5 * r.w && r.x >= 0 && r.y >= 0 && r.x + r.w <= boxW && r.y + r.h <= boxH);
        for (int b = 0; b < buttons.count; ++b) CHECK(!overlap(r, buttons.r[b]));
    }
    const tl::LayoutRect& panel = faders.panel;
    CHECK(panel.x >= 0 && panel.y >= 0 && panel.x + panel.w <= boxW && panel.y + panel.h <= boxH);
    for (int b = 0; b < buttons.count; ++b) CHECK(!overlap(panel, buttons.r[b]));
    const tl::LayoutRect& r = faders.fader[1];
    const int x = ox + r.x + r.w / 2, y = oy + r.y + r.h - 2, travel = tl::fader_travel(r);
    moves.clear();
    p.finger(SDL_FINGERDOWN, x, y);
    CHECK(moves.empty() && p.silent());   // a touch alone moves nothing
    p.finger(SDL_FINGERMOTION, x, y - travel / 4);
    CHECK(moves.size() == 1 && moves[0].first == 1 && moves[0].second > 150 && moves[0].second < 175);
    p.finger(SDL_FINGERMOTION, x, y - 2 * travel);
    CHECK(moves.back().second == ui::SLIDER_TOP);
    p.finger(SDL_FINGERUP, x, y - 2 * travel);
    moves.clear();
    p.finger(SDL_FINGERMOTION, x, y);
    CHECK(moves.empty() && p.silent());
    p.touch.on_fader = [](int, int) { CHECK(false && "the screen moved a fader"); };
}

void shot_case(const std::string& name, int w, int h, const char* skinId, const ui::AppState& state) {
    if (g_shots.empty()) return;
    SDL_Surface*  surface = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_ARGB8888);
    SDL_Renderer* r       = SDL_CreateSoftwareRenderer(surface);
    CHECK(surface && r);
    {
        const ptshell::DeviceSkinDef& d = ptshell::kDeviceSkins[ptshell::device_skin_index(skinId)];
        ptshell::Skin skin;
        ptshell::Font font;
        skin.load(r, d.id, false, d.art);
        font.load(r, "fonts/LiberationSans-Regular.ttf", false);
        ptshell::PortraitSkin portrait;
        set_skin(portrait, d);
        portrait.set_theme(state.theme.background, state.theme.textValue);
        portrait.layout(w, h, true, false);
        SdlTouch   side;   // a phone on its side: the panels
        const int  scale = std::max(1, std::min(w / 640, h / 480));
        const SDL_Rect mid{(w - 640 * scale) / 2, (h - 480 * scale) / 2, 640 * scale, 480 * scale};
        side.set_enabled(true);
        side.layout(mid, w, h);
        ptshell::FaderFaces faces{};
        faces[0] = {200, true, "T3 VOL", "C8", -1};
        faces[1] = {60, true, "00 CUTOFF", "90", 144};
        portrait.set_faders(faces);
        side.set_faders(faces);
        Frame frame;
        frame.draw(state);
        const uint32_t clear = portrait.active() ? portrait.casing_argb() : state.theme.background;
        SDL_SetRenderDrawColor(r, (clear >> 16) & 0xFF, (clear >> 8) & 0xFF, clear & 0xFF, 255);
        SDL_RenderClear(r);
        portrait.draw_chrome(r, skin, state.theme.background);
        SDL_Texture* tex = SDL_CreateTexture(r, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, 640, 480);
        SDL_UpdateTexture(tex, nullptr, frame.canvas.pixels(), frame.canvas.pitch_bytes());
        const SDL_Rect fr = portrait.active() ? portrait.frame_rect() : mid;
        SDL_RenderCopy(r, tex, nullptr, &fr);
        SdlInput           input;
        ui::StickyButtons sticky;
        portrait.draw_buttons(r, skin, font, input, sticky);
        if (!portrait.active()) side.draw(r, input, sticky);
        SDL_RenderPresent(r);
        SDL_DestroyTexture(tex);
        font.unload();
        skin.unload();
    }
    std::ofstream f(g_shots + "/" + name + ".ppm", std::ios::binary);
    f << "P6\n" << w << " " << h << "\n255\n";
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const uint32_t c = static_cast<const uint32_t*>(surface->pixels)[y * surface->pitch / 4 + x];
            const char rgb[3] = {static_cast<char>(c >> 16), static_cast<char>(c >> 8), static_cast<char>(c)};
            f.write(rgb, 3);
        }
    SDL_DestroyRenderer(r);
    SDL_FreeSurface(surface);
}

void test_faders(const songcore::Project& project) {
    for (const Size out : PHONES) {
        ptshell::PortraitSkin portrait;
        set_skin(portrait, ptshell::kDeviceSkins[0]);
        portrait.layout(out.w, out.h, true, false);
        Pointer p;
        p.w = out.w;
        p.h = out.h;
        p.touch.set_enabled(true);
        p.touch.layout_portrait2(portrait.cluster_rect(), portrait.button_rects(), out.w, out.h);
        const SDL_Rect c = portrait.cluster_rect();
        check_faders(p, portrait.fader_rects(), portrait.button_rects(), c.x, c.y, c.w, std::max(c.h, 100));
        p.poke(portrait.frame_rect());
    }
    for (const Size out : {Size{2400, 1080}, Size{2340, 1080}, Size{1920, 720}}) {
        const int scale = std::max(1, std::min(out.w / 640, out.h / 480));
        const SDL_Rect frame{(out.w - 640 * scale) / 2, (out.h - 480 * scale) / 2, 640 * scale, 480 * scale};
        Pointer p;
        p.w = out.w;
        p.h = out.h;
        p.touch.set_enabled(true);
        p.touch.layout(frame, out.w, out.h);
        const int x = frame.x + frame.w, width = out.w - x;
        check_faders(p, tl::right_faders(width, out.h), tl::right_rects(width, out.h), x, 0, width, out.h);
        p.poke(frame);
    }
    ui::AppState s;
    songcore::Project copy = project;
    s.project = &copy;
    for (const char* skin : {"amiga-2", "amiga", "oled", "amiga-transparent"})
        shot_case(std::string("case-") + skin, 1080, 2340, skin, s);
    shot_case("case-short-phone", 800, 1280, "amiga-2", s);
    for (const char* skin : {"amiga-2", "amiga", "oled", "amiga-transparent"}) {
        shot_case(std::string("pixel8pro-") + skin, 1344, 2992, skin, s);
        shot_case(std::string("pixel8pro-side-") + skin, 2992, 1344, skin, s);
    }
    std::printf("ok: two faders clear of the buttons; only a finger on a cap moves one\n");
}

// The case as the app draws it, read back: each fader has its slot and, where its value is, a cap with a
// position line in the skin's colours, clear of the screen's edges. No panel of its own stands behind
// them. `faces` is what the faders show.
void check_drawn(SDL_Surface* surface, const tl::FaderRects& faders, int ox, int oy,
                 const ptshell::FaderFaces& faces, const ptshell::FaderLook& look, uint32_t ground) {
    const auto at = [&](int x, int y) {
        return static_cast<const uint32_t*>(surface->pixels)[y * surface->pitch / 4 + x] & 0xFFFFFFu;
    };
    CHECK(at(ox + faders.panel.x, oy + faders.panel.y) == ground);
    for (int i = 0; i < tl::FADERS; ++i) {
        const tl::LayoutRect&     r = faders.fader[i];
        const ui::SliderFace&     f = faces[static_cast<size_t>(i)];
        CHECK(!r.empty());
        CHECK(ox + r.x >= 0 && ox + r.x + r.w <= surface->w && oy + r.y + r.h <= surface->h);
        const int cap = tl::fader_cap_height(r), travel = tl::fader_travel(r);
        const int x = ox + r.x + r.w / 2, cy = oy + r.y + travel * (ui::SLIDER_TOP - f.pos) / ui::SLIDER_TOP;
        int line = 0;   // rows of the position line, in the upper three quarters of the cap: the top face
        for (int y = cy + cap / 5; y < cy + cap * 3 / 5; ++y) line += at(x, y) == look.mark;
        CHECK(line >= 3);
        // The slot, left of its middle, half the travel from the cap.
        const int sw = std::max(2 * tl::fader_edge(faders.panel) + 2, r.w / 4);
        const int sx = ox + r.x + (r.w - sw) / 2 + sw / 4;
        const int away = f.pos > ui::SLIDER_TOP / 2 ? oy + r.y + r.h * 7 / 8 : oy + r.y + r.h / 8;
        CHECK(at(sx, away) == look.hole);
        if (f.pickup >= 0) {
            const int py = oy + r.y + cap / 2 + travel * (ui::SLIDER_TOP - f.pickup) / ui::SLIDER_TOP;
            CHECK(at(ox + r.x + r.w / 8, py) == look.mark);
        }
    }
}

void test_faders_drawn() {
    for (const Size out : {Size{1344, 2992}, Size{1008, 2244}, Size{2992, 1344}, Size{800, 1280}}) {
        for (const ptshell::DeviceSkinDef& d : ptshell::kDeviceSkins) {
            SDL_Surface*  surface = SDL_CreateRGBSurfaceWithFormat(0, out.w, out.h, 32, SDL_PIXELFORMAT_ARGB8888);
            SDL_Renderer* r       = SDL_CreateSoftwareRenderer(surface);
            CHECK(surface && r);
            ptshell::Skin      skin;
            ptshell::Font      font;
            SdlInput           input;
            ui::StickyButtons  sticky;
            const ui::Theme    theme = ui::theme_builtins().front();
            SDL_SetRenderDrawColor(r, 0, 0, 0, 255);
            SDL_RenderClear(r);
            // One at the foot, one at the top with a value to pick up in the middle.
            ptshell::FaderFaces faces{};
            faces[1].pos    = ui::SLIDER_TOP;
            faces[1].pickup = ui::SLIDER_TOP / 2;
            if (out.h > out.w) {
                ptshell::PortraitSkin portrait;
                set_skin(portrait, d);
                portrait.set_theme(theme.background, theme.textValue);
                portrait.layout(out.w, out.h, true, false);
                portrait.set_faders(faces);
                portrait.draw_buttons(r, skin, font, input, sticky);
                const SDL_Rect c = portrait.cluster_rect();
                SDL_RenderPresent(r);
                check_drawn(surface, portrait.fader_rects(), c.x, c.y, faces,
                            d.art == ptshell::SkinArt::Transparent
                                ? ptshell::fader_line_art(theme.background & 0xFFFFFFu, theme.textValue & 0xFFFFFFu)
                                : d.faders,
                            0);
            } else {
                const SDL_Rect frame{(out.w - 1280) / 2, (out.h - 960) / 2, 1280, 960};
                SdlTouch       touch;
                touch.set_enabled(true);
                touch.layout(frame, out.w, out.h);
                touch.set_faders(faces);
                touch.draw(r, input, sticky);
                SDL_RenderPresent(r);
                const int x = frame.x + frame.w;
                check_drawn(surface, tl::right_faders(out.w - x, out.h), x, 0, faces, ptshell::FADER_DARK,
                            0x1A1A1A);   // the side box
            }
            SDL_DestroyRenderer(r);
            SDL_FreeSurface(surface);
        }
    }
    std::printf("ok: the two faders are drawn in every skin\n");
}

// Every skin loads all its pieces, and each texture holds the pixels of its own file.
void test_skin_pieces() {
    namespace fs = std::filesystem;
    char*         base   = SDL_GetBasePath();
    const fs::path themes = fs::path(base ? base : ".") / "themes";   // where the app reads them from
    SDL_free(base);
    fs::remove_all(themes);   // left by a run that failed
    fs::copy(PT_REPO_DIR "/app/src/main/assets/themes", themes, fs::copy_options::recursive);

    SDL_Surface*  surface = SDL_CreateRGBSurfaceWithFormat(0, 1200, 1200, 32, SDL_PIXELFORMAT_ARGB8888);
    SDL_Renderer* r       = SDL_CreateSoftwareRenderer(surface);
    CHECK(surface && r);
    const char* const names[] = {"bg_top_panel", "bg_branding_panel", "bg_button_backing", "bg_screen_bezel",
                                 "btn_square_normal", "btn_square_pressed", "btn_square_normal_dark",
                                 "btn_square_pressed_dark", "btn_wide_normal", "btn_wide_pressed"};
    for (const ptshell::DeviceSkinDef& d : ptshell::kDeviceSkins) {
        ptshell::Skin skin;
        const int     loaded = skin.load(r, d.id, false, d.art);
        CHECK(loaded == (d.art == ptshell::SkinArt::Chrome ? 10 : 4));
        for (int i = 0; i < static_cast<int>(ptshell::SkinPiece::COUNT); ++i) {
            const ptshell::SkinTexture& t = skin.piece(static_cast<ptshell::SkinPiece>(i));
            if (!t) continue;
            const ptshell::Image file =
                ptshell::decode_png_file((themes / d.id / (std::string(names[i]) + ".png")).string());
            CHECK(file.ok() && t.width == file.width && t.height == file.height);
            CHECK(t.width <= surface->w && t.height <= surface->h);
            const SDL_Rect at{0, 0, t.width, t.height};
            std::vector<uint32_t> drawn(file.pixels.size());
            SDL_SetTextureBlendMode(t.tex, SDL_BLENDMODE_NONE);   // the texture itself, not a blend
            CHECK(SDL_RenderCopy(r, t.tex, nullptr, &at) == 0);
            CHECK(SDL_RenderReadPixels(r, &at, SDL_PIXELFORMAT_ARGB8888, drawn.data(), t.width * 4) == 0);
            CHECK(drawn == file.pixels);
        }
    }
    SDL_DestroyRenderer(r);
    SDL_FreeSurface(surface);
    fs::remove_all(themes);
    std::printf("ok: every skin loads all its pieces, pixel for pixel\n");
}

// SETTINGS > BUILD: the last row, read only, drawn, and SELECT explains it.
void test_build_row(songcore::Project& project) {
    CHECK(ui::SETTINGS_DISPLAY_ORDER[ui::SETTINGS_ROW_COUNT - 1] == ui::SettingsRow::BUILD);
    const int row = static_cast<int>(ui::SettingsRow::BUILD);
    ui::AppState s0;
    s0.project = &project;
    s0.currentScreen      = ui::ScreenType::SETTINGS;
    s0.settingsCursor.row = row;
    CHECK(ui::help_topic(s0) == ui::HelpTopic::SET_BUILD);
    ui::AppState s;
    s.project            = &project;
    s.currentScreen      = ui::ScreenType::SETTINGS;
    s.settingsCursor.row = row;
    const ui::SettingsValues values;
    ui::SettingsState        st{values};
    st.cursorRow = row;
    st.caps      = s.caps;
    CHECK(!ui::SettingsModule{}.cursor_context(st).is_editable());
    Frame frame;
    s.appBuild = "mobile-test-24";
    const std::vector<uint32_t> test = frame.draw(s);
    shot("settings-build", test);
    s.appBuild = "0.9.9.5 c23382a";
    const std::vector<uint32_t> release = frame.draw(s);
    shot("settings-build-release", release);
    CHECK(test != release);
    std::printf("ok: SETTINGS ends with BUILD, read only\n");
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
    test_faders(project);
    test_faders_drawn();
    test_build_row(project);
    test_skin_pieces();   // last: it puts the skins beside the program, and takes them away
    SDL_Quit();
    return 0;
}
