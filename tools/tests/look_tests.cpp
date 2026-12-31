// look_tests — the PHOSPHOR theme, the OLED button skin and the synth drawing on INSTRUMENT.
//
//   look_tests               the checks
//   look_tests --shots DIR   the checks, and the screens as PPM files in DIR
//   look_tests --cost        the checks, and what the drawing costs to draw on this machine
#include "common.h"

#include <algorithm>
#include <chrono>
#include <cmath>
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

// The drawing only ever paints ground: no field, label or cursor under it, at any scroll position,
// with every control at either end and every key up or down.
void test_covers_nothing() {
    Rig rig;
    rig.load(make_default_project());
    for (const ui::Theme& theme : ui::theme_builtins()) {
        for (const InstrumentType type : SYNTHS) {
            ui::AppState s = instrument_screen(rig, type, theme);
            const synth::va::Engine& engine = synth::va::engine(va_engine_index(type));
            Screen screen;
            for (int end = 0; end < 2; ++end) {
                for (int i = 0; i < engine.paramCount; ++i)
                    va_set(rig.host.edit_project().instruments[0], engine, i, end ? 0xFF : 0);
                for (int row = 0; row < ui::instrument_row_count(type); ++row) {
                    s.instrumentCursor = {row, 1};
                    s.settings.synthArt = false;
                    const auto bare = screen.draw(s);
                    s.settings.synthArt = true;
                    // With the drawing off the word RACK stands in its place.
                    const ui::RackRect word = ui::InstrumentEditorModule::rack_box(type, row, false);
                    for (const uint64_t keys : {uint64_t{0}, ~uint64_t{0}}) {
                        s.synthArtKeys = keys;
                        const auto with = screen.draw(s);
                        int changed = 0, top = ui::DESIGN_H, bottom = 0;
                        for (int y = 0; y < ui::DESIGN_H; ++y) {
                            for (int x = 0; x < ui::DESIGN_W; ++x) {
                                const size_t i = static_cast<size_t>(y * ui::DESIGN_W + x);
                                if (bare[i] == with[i]) continue;
                                ++changed;
                                top    = std::min(top, y);
                                bottom = std::max(bottom, y);
                                const int left = ui::SIDE_SPACER + ui::InstrumentEditorModule::ART_X;
                                const bool onWord = x >= left - ui::CHAR_SPACING && x < left + word.w &&
                                                    y >= ui::EDITOR_Y + word.y &&
                                                    y < ui::EDITOR_Y + word.y + word.h;
                                CHECK(onWord || bare[i] == theme.background);
                                CHECK(x >= left && x < left + ui::SYNTH_ART_W && x < ui::EDITOR_CLIP_RIGHT);
                                CHECK(y >= ui::EDITOR_Y && y < ui::EDITOR_Y + ui::InstrumentEditorModule::HEIGHT);
                            }
                        }
                        CHECK(changed > 0);   // and it is there, wherever the cursor is
                        CHECK(bottom - top + 1 > ui::SYNTH_ART_W);   // upright
                    }
                }
                // The cursor's frame round the drawing, its way into the rack, covers no field either.
                const int row = ui::instrument_row_count(type) - 1;
                for (int r = 0; r <= row; ++r) {
                    if (ui::instrument_row(type, r).cells[1] != ui::InstrumentCell::RACK) continue;
                    s.instrumentCursor  = {r, 3};
                    s.settings.synthArt = false;
                    const auto bare = screen.draw(s);
                    s.settings.synthArt = true;
                    const auto with = screen.draw(s);
                    const ui::RackRect word = ui::InstrumentEditorModule::rack_box(type, r, false);
                    const int left = ui::SIDE_SPACER + ui::InstrumentEditorModule::ART_X;
                    for (int y = 0; y < ui::DESIGN_H; ++y) {
                        for (int x = 0; x < ui::DESIGN_W; ++x) {
                            const size_t i = static_cast<size_t>(y * ui::DESIGN_W + x);
                            if (bare[i] == with[i]) continue;
                            const bool onWord = x >= left - ui::CHAR_SPACING && x < left + word.w &&
                                                y >= ui::EDITOR_Y + word.y && y < ui::EDITOR_Y + word.y + word.h;
                            CHECK(onWord || bare[i] == theme.background);
                            CHECK(x >= left - 2 && x < left + ui::SYNTH_ART_W + 2 && x < ui::EDITOR_CLIP_RIGHT);
                        }
                    }
                }
            }
        }
    }
    std::puts("ok: the synth drawing is upright and covers no field (every theme, engine and row)");
}

std::vector<uint32_t> art(int engine, const uint8_t* values, uint64_t keys, const ui::Theme& t) {
    ui::Canvas c;
    c.fill_rect(0, 0, ui::DESIGN_W, ui::DESIGN_H, t.background);
    ui::draw_synth_art(c, 0, 0, engine, values, keys, t);
    return std::vector<uint32_t>(c.pixels(), c.pixels() + ui::DESIGN_W * ui::DESIGN_H);
}

// A slider, switch or display shows its parameter, each hex digit of a switch parameter its own. The
// drawings have no knobs: a knob parameter changes nothing in them.
void test_controls_show_parameters() {
    const std::vector<std::string> NAMES[4] = {
        {"WAVE", "CUTOFF", "RESO", "ENVMOD", "DECAY", "ACCENT", "SLIDE", "TUNE", "DIST"},
        {"SWITCH", "PWM", "SUB", "NOISE", "CUTOFF", "RESO", "ENV", "LFOVCF", "KYBD", "ATK", "DEC", "SUS",
         "REL", "RATE", "DELAY", "LFODCO"},
        {"OSC", "PW", "SUB", "NOISE", "CUTOFF", "RESO", "ENV", "KYBD", "MOD", "LFO", "ATTACK", "DECAY",
         "SUSTN", "RELSE", "PORTA", "SW"},
        {"WAVE", "SUB", "HPF.NS", "PW", "PWM", "CUTOFF", "RESO", "DEPTH", "LFO", "T1", "L1", "T2", "L2",
         "T3", "L3", "T4"}};
    // The parameters whose two hex digits are two settings.
    const std::set<std::string> DIGITS[4] = {
        {}, {"SWITCH"}, {"OSC", "SW"}, {"WAVE", "SUB", "HPF.NS", "DEPTH", "LFO"}};
    // The knobs of the machines: in their rows and on the rack panel only.
    const std::set<std::string> NOT_DRAWN[4] = {
        {"CUTOFF", "RESO", "ENVMOD", "DECAY", "ACCENT", "SLIDE", "TUNE", "DIST"}, {}, {"PORTA"}, {"CUTOFF"}};
    const ui::Theme t = ui::theme_classic();
    for (int e = 0; e < 4; ++e) {
        const synth::va::Engine& engine = synth::va::engine(e);
        // The drawing knows the parameters by number.
        CHECK(engine.paramCount == static_cast<int>(NAMES[e].size()));
        for (int i = 0; i < engine.paramCount; ++i) CHECK(NAMES[e][static_cast<size_t>(i)] == engine.params[i].name);
        for (int i = 0; i < engine.paramCount; ++i) {
            uint8_t v[synth::va::PARAMS] = {};
            const auto low = art(e, v, 0, t);
            const uint8_t top = engine.params[i].top;
            if (NOT_DRAWN[e].count(engine.params[i].name)) {
                for (int value = 1; value <= top; ++value) {
                    v[i] = static_cast<uint8_t>(value);
                    CHECK(art(e, v, 0, t) == low);
                }
                continue;
            }
            if (!DIGITS[e].count(engine.params[i].name)) {
                v[i] = top;
                CHECK(art(e, v, 0, t) != low);
                continue;
            }
            v[i] = static_cast<uint8_t>(top & 0x0F);
            CHECK(art(e, v, 0, t) != low);
            v[i] = static_cast<uint8_t>(top & 0xF0);
            CHECK(art(e, v, 0, t) != low);
        }
    }
    // The wave switch and a slider take more than a few positions.
    for (const int e : {0, 1}) {
        const int param = e == 0 ? 0 : 4;   // ACID WAVE, POLY CUTOFF
        std::set<std::vector<uint32_t>> seen;
        uint8_t v[synth::va::PARAMS] = {};
        for (int value = 0; value <= 0xFF; ++value) {
            v[param] = static_cast<uint8_t>(value);
            seen.insert(art(e, v, 0, t));
        }
        CHECK(seen.size() >= 13);
    }

    // An edit of the instrument shows on the screen, with nothing else changed but the value itself.
    Rig rig;
    rig.load(make_default_project());
    for (const InstrumentType type : SYNTHS) {
        ui::AppState s = instrument_screen(rig, type, t);
        const synth::va::Engine& engine = synth::va::engine(va_engine_index(type));
        // ACID WAVE, POLY and MONO CUTOFF, SUCKER PW.
        const int shown = va_engine_index(type) == 0 ? 0 : va_engine_index(type) == 3 ? 3 : 4;
        Screen screen;
        const auto box = [&](const std::vector<uint32_t>& px) {
            std::vector<uint32_t> out;
            const int left = ui::SIDE_SPACER + ui::InstrumentEditorModule::ART_X;
            for (int y = 0; y < ui::DESIGN_H; ++y)
                for (int x = left; x < left + ui::SYNTH_ART_W; ++x)
                    out.push_back(px[static_cast<size_t>(y * ui::DESIGN_W + x)]);
            return out;
        };
        va_set(rig.host.edit_project().instruments[0], engine, shown, 0);
        const auto before = box(screen.draw(s));
        va_set(rig.host.edit_project().instruments[0], engine, shown, 0xFF);
        CHECK(box(screen.draw(s)) != before);
    }
    std::puts("ok: the drawings' sliders and switches show their parameters, and there are no knobs");
}

double luminance(uint32_t p) {
    const auto lin = [](uint32_t c) { return std::pow(c / 255.0, 2.2); };
    return 0.2126 * lin((p >> 16) & 0xFF) + 0.7152 * lin((p >> 8) & 0xFF) + 0.0722 * lin(p & 0xFF);
}

// Each key has its own place, and a key that is down stands out in every theme.
void test_keys() {
    CHECK(ui::synth_art_key(1, 48) == 0 && ui::synth_art_key(1, 60) == 12 && ui::synth_art_key(1, 83) == 35);
    CHECK(ui::synth_art_key(1, 47) == 11 && ui::synth_art_key(1, 84) == 24);   // off the keyboard
    CHECK(ui::synth_art_key(2, 0) == 0 && ui::synth_art_key(3, 127) == 31);
    CHECK(ui::synth_art_key(0, 48) == 0 && ui::synth_art_key(0, 60) == 12 && ui::synth_art_key(0, 72) == 12);
    CHECK(ui::synth_art_key(0, 49) == 1 && ui::synth_art_key(0, 71) == 11);

    const uint8_t v[synth::va::PARAMS] = {};
    double worst = 1000;
    for (const ui::Theme& theme : ui::theme_builtins()) {
        for (int e = 0; e < 4; ++e) {
            const auto rest = art(e, v, 0, theme);
            std::set<std::vector<uint32_t>> seen{rest};
            const int keys = e == 0 ? 13 : ui::SYNTH_ART_KEYS;
            for (int k = 0; k < keys; ++k) {
                const auto down = art(e, v, 1ull << k, theme);
                seen.insert(down);
                for (size_t i = 0; i < down.size(); ++i) {
                    if (down[i] == rest[i]) continue;
                    const double a = luminance(down[i]) + 0.05, b = luminance(rest[i]) + 0.05;
                    worst = std::min(worst, std::max(a, b) / std::min(a, b));
                }
            }
            CHECK(static_cast<int>(seen.size()) == keys + 1);
        }
    }
    CHECK(worst >= 1.5);
    std::printf("ok: every key shows, contrast down to rest at least %.2f\n", worst);

    // A theme change shows in the next frame drawn: only the new theme's colours in the box.
    for (int e = 0; e < 4; ++e) {
        const auto px = art(e, v, 0x5, ui::theme_phosphor());
        for (const uint32_t c : std::set<uint32_t>(px.begin(), px.end())) {
            const uint32_t r = (c >> 16) & 0xFF, g = (c >> 8) & 0xFF, b = c & 0xFF;
            CHECK(g >= r && g >= b);   // PHOSPHOR is one green
        }
    }

    // Other instruments have no drawing.
    Rig rig;
    rig.load(make_default_project());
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
        s.synthArtKeys = 0x91;
        CHECK(screen.draw(s) == bare);
    }
}

// The engine, the feed and the keys, one block at a time.
struct Playing {
    Rig            rig;
    ui::AppState   s;
    ui::EngineFeed feed;
    long long      now = 1000;

    explicit Playing(InstrumentType type, void (*write)(Project&) = nullptr) {
        Project p = make_default_project();
        p.instruments[0].instrumentType = type;
        va_apply_preset(p.instruments[0], synth::va::engine(va_engine_index(type)), 1);
        if (write) write(p);
        rig.load(p);
        s = instrument_screen(rig, type, ui::theme_classic());
        if (write) write(rig.host.edit_project());
    }
    void blocks(int n) {
        float out[256 * 2];
        for (int i = 0; i < n; ++i) {
            rig.host.poll();
            rig.engine->processLiveBlock(out, 256, 2, 48000.0f);
        }
    }
    uint64_t poll() {
        feed.poll(*rig.engine, rig.host, s, now += 16);
        return s.synthArtKeys;
    }
};

uint64_t keys_of(int engine, std::initializer_list<int> notes) {
    uint64_t keys = 0;
    for (const int n : notes) keys |= 1ull << ui::synth_art_key(engine, n);
    return keys;
}

// The keys are the notes that sound, by pitch, and up otherwise.
void test_follows_the_notes() {
    for (const InstrumentType type : SYNTHS) {
        const int e = va_engine_index(type);
        Playing p(type);
        p.blocks(4);
        CHECK(p.poll() == 0);
        CHECK(p.rig.engine->getInstrumentNotes(0).none());

        p.rig.host.preview_instrument(0);
        p.blocks(8);
        CHECK(p.rig.engine->getInstrumentNotes(0).count() == 1);
        CHECK(p.rig.engine->getInstrumentNotes(1).none());
        CHECK(p.poll() == keys_of(e, {60}));   // ROOT, C-4
        CHECK(p.poll() == keys_of(e, {60}));   // no clock: a held note changes nothing

        p.s.settings.synthArt = false;
        CHECK(p.poll() == 0);
        p.s.settings.synthArt = true;
        p.s.currentScreen = ui::ScreenType::PHRASE;
        CHECK(p.poll() == 0);
        p.s.currentScreen = ui::ScreenType::INSTRUMENT;
        p.s.currentInstrument = 1;
        CHECK(p.poll() == 0);
        p.s.currentInstrument = 0;

        p.rig.host.stop_preview(/*cut=*/true);
        p.blocks(400);   // ~2 s: past the fade
        CHECK(p.poll() == 0);

        // Two tracks on one instrument: both notes.
        Playing two(type, [](Project& pr) {
            for (int t = 0; t < 2; ++t) {
                pr.tracks[static_cast<size_t>(t)].chainRefs = {t};
                pr.chains[static_cast<size_t>(t)].phraseRefs[0] = t;
            }
            pr.phrases[0].steps[0].note = Note{0, 4};   // C-4
            pr.phrases[1].steps[0].note = Note{7, 3};   // G-3
        });
        two.rig.host.play_song(0);
        two.blocks(8);
        CHECK(two.poll() == keys_of(e, {60, 55}));
        two.rig.host.stop();
        two.blocks(400);
        CHECK(two.poll() == 0);

        // A pitch effect moves the key: ARP 47 walks C, E, G.
        Playing arp(type, [](Project& pr) {
            pr.tracks[0].chainRefs = {0};
            pr.chains[0].phraseRefs[0] = 0;
            pr.phrases[0].steps[0].note = Note{0, 4};
            pr.phrases[0].steps[0].fx[0] = FxSlot{FX_ARPEGGIO, 0x47};
        });
        arp.rig.host.play_song(0);
        uint64_t seen = 0;
        for (int i = 0; i < 200; ++i) {
            arp.blocks(1);
            seen |= arp.poll();
        }
        CHECK(seen == keys_of(e, {60, 64, 67}));
    }
    std::puts("ok: the keys are the notes that sound, pitch effects included");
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
            const std::string stem = dir + "/instrument-" + SYNTH_FILES[e] +
                                     (theme.name == "PHOSPHOR" ? "-phosphor" : "-blue");
            ui::AppState s = instrument_screen(rig, SYNTHS[e], theme);
            Screen screen;
            write_ppm(stem + "-idle.ppm", screen.draw(s));
            // Playing: the keys of the engine's own voices, read through the feed. A chord as three
            // tracks on the instrument.
            Playing p(SYNTHS[e], [](Project& pr) {
                const Note notes[3] = {Note{0, 4}, Note{4, 4}, Note{7, 4}};
                for (int t = 0; t < 3; ++t) {
                    pr.tracks[static_cast<size_t>(t)].chainRefs = {t};
                    pr.chains[static_cast<size_t>(t)].phraseRefs[0] = t;
                    pr.phrases[static_cast<size_t>(t)].steps[0].note = notes[t];
                }
            });
            p.s.theme = theme;
            if (e == 0 || e == 2) {   // ACID and MONO play one note
                p.rig.host.preview_instrument(0);
            } else {
                p.rig.host.play_song(0);
            }
            p.blocks(8);
            CHECK(p.poll() != 0);
            write_ppm(stem + "-playing.ppm", screen.draw(p.s));
        }
        ui::AppState s = instrument_screen(rig, SYNTHS[e], ui::theme_default());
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
        const synth::va::Engine& engine = synth::va::engine(e);
        uint8_t values[synth::va::PARAMS] = {};
        for (int i = 0; i < engine.paramCount; ++i) values[i] = engine.params[i].def;
        cost((std::string("drawing only, ") + SYNTH_FILES[e]).c_str(), 5000,
             [&](int i) { ui::draw_synth_art(c, 226, 250, e, values, 1ull << (i % 12), t); });
    }
    ui::AppState s = instrument_screen(rig, InstrumentType::POLY, ui::theme_classic());
    Screen screen;
    for (const bool on : {false, true}) {
        s.settings.synthArt = on;
        cost(on ? "INSTRUMENT frame, art on" : "INSTRUMENT frame, art off", 1000, [&](int i) {
            s.synthArtKeys = 1ull << (i % 12);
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
    test_controls_show_parameters();
    test_keys();
    test_follows_the_notes();
    if (argc > 2 && std::strcmp(argv[1], "--shots") == 0) screenshots(argv[2]);
    if (argc > 1 && std::strcmp(argv[1], "--cost") == 0) measure();
    return 0;
}
