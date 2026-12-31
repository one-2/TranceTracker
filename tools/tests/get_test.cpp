// get_test [screenshot dir] — the sample LOAD browser's GET row: A opens the address and shows it, A or B
// closes it, SETTINGS > GET ROW hides the row, and settings.json keeps the choice. With a directory, it
// also writes each screen there as a PPM.
#include "common.h"

#include <filesystem>

#include "ui/input_dispatcher.h"
#include "ui/layout.h"
#include "ui/settings_store.h"
#include "ui/std_filesystem.h"

using namespace pt::ui;

namespace {

std::string shots;

void shot(const AppState& state, const std::string& name) {
    if (shots.empty()) return;
    static TrackerLayout layout;
    auto c = std::make_unique<Canvas>();
    layout.draw(*c, state);
    std::ofstream f(shots + "/" + name + ".ppm", std::ios::binary);
    f << "P6 " << DESIGN_W << " " << DESIGN_H << " 255\n";
    for (int i = 0; i < DESIGN_W * DESIGN_H; ++i) {
        const uint32_t p = c->pixels()[i];
        f.put(static_cast<char>(p >> 16)).put(static_cast<char>(p >> 8)).put(static_cast<char>(p));
    }
}

int get_row(const AppState& state) {
    const auto& items = state.fileBrowser.items;
    for (size_t i = 0; i < items.size(); ++i)
        if (items[i].path == GET_ROW_PATH) return static_cast<int>(i);
    return -1;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc > 1) shots = argv[1];
    std::filesystem::remove_all("get_test_home");
    StdFileSystem files("get_test_home");

    Rig  rig;
    auto state     = std::make_unique<AppState>();
    state->project = &rig.host.edit_project();
    state->caps    = PlatformCaps::sdl(false);
    InputDispatcher dispatch(*state, rig.host, files);
    std::vector<std::string> opened;
    dispatch.openUrl = [&opened](const std::string& url) { opened.push_back(url); };

    // A on an empty pool slot opens the sample LOAD browser.
    const auto browse = [&] {
        state->currentScreen    = ScreenType::INST_POOL;
        state->poolCursorColumn = 0;
        dispatch.on_button_a();
        CHECK(state->currentScreen == ScreenType::FILE_BROWSER);
    };

    browse();
    const int row = get_row(*state);
    CHECK(row >= 0);
    CHECK(state->fileBrowser.items[static_cast<size_t>(row)].displayName == "GET");
    while (state->fileBrowser.cursor != row) dispatch.on_dpad_down();
    shot(*state, "browser-get-row");
    state->helpFull = true;   // what SELECT shows
    shot(*state, "help-get-row");
    state->helpFull = false;

    // SELECT+B on it deletes nothing and asks nothing.
    dispatch.on_select_b();
    CHECK(state->fileBrowser.mode == BrowserMode::NORMAL);

    CHECK(opened.empty());
    dispatch.on_button_a();
    CHECK(opened.size() == 1 && opened[0] == GET_SAMPLES_URL);
    CHECK(state->fileBrowser.mode == BrowserMode::GET_LINK);
    shot(*state, "browser-get-address");

    // Nothing moves behind the address, and A closes it without opening the page again.
    dispatch.on_dpad_down();
    CHECK(state->fileBrowser.cursor == row);
    dispatch.on_button_a();
    CHECK(state->fileBrowser.mode == BrowserMode::NORMAL && opened.size() == 1);

    // B closes it too, and stays in the browser.
    dispatch.on_button_a();
    dispatch.on_button_b();
    CHECK(state->fileBrowser.mode == BrowserMode::NORMAL && state->currentScreen == ScreenType::FILE_BROWSER);

    // With no way to open a browser the address still shows.
    dispatch.openUrl = nullptr;
    dispatch.on_button_a();
    CHECK(state->fileBrowser.mode == BrowserMode::GET_LINK);
    dispatch.on_button_b();
    dispatch.on_button_b();   // leaves the browser

    // SETTINGS > GET ROW turns it off.
    state->currentScreen  = ScreenType::SETTINGS;
    state->settingsCursor.row    = static_cast<int>(SettingsRow::GET_ROW);
    state->settingsCursor.column = 1;
    shot(*state, "settings-get-row");
    state->helpFull = true;
    shot(*state, "help-settings-get-row");
    state->helpFull = false;
    CHECK(state->settings.getRow);
    dispatch.on_a_left();
    CHECK(!state->settings.getRow);

    CHECK(save_settings(files, state->settings, state->theme));
    SettingsValues loaded;
    Theme          theme = theme_classic();
    CHECK(load_settings(files, loaded, theme));
    CHECK(!loaded.getRow);

    browse();
    CHECK(get_row(*state) < 0);

    // A SoundFont instrument's browser never has it.
    dispatch.on_button_b();
    state->settings.getRow = true;
    rig.host.edit_project().instruments[static_cast<size_t>(state->currentInstrument)].instrumentType =
        songcore::InstrumentType::SOUNDFONT;
    browse();
    CHECK(get_row(*state) < 0);

    std::printf("get_test ok\n");
}
