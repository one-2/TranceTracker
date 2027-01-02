// demo_song_test <demo.ptp> <sounds dir> [shot.ppm] — the demo song is in PROJECT's LOAD (shell/demo-song.h):
// on a new install and after other songs were saved. An update never writes over a file of the user's.
// LOAD also has it with no folder and where the folder does not list it, in the tracker and from TABLETOP.
// With a third argument the LOAD screen is written there as an image.
#include "common.h"

#include <filesystem>

#include "demo-song.h"
#include "ui/input_dispatcher.h"
#include "ui/layout.h"
#include "ui/std_filesystem.h"

namespace fs = std::filesystem;
using namespace pt::ui;
using ptshell::DemoSong;

namespace {

const std::string HOME = "demo_test_home";

// The names LOAD lists, with the cursor left on `name`.
bool load_lists(AppState& s, InputDispatcher& dispatch, const std::string& name) {
    s.currentScreen       = ScreenType::PROJECT;
    s.projectCursor       = {static_cast<int>(ProjectRow::PROJECT), 2};   // LOAD
    dispatch.on_button_a();
    if (s.currentScreen != ScreenType::FILE_BROWSER) return false;
    for (size_t i = 0; i < s.fileBrowser.items.size(); ++i)
        if (s.fileBrowser.items[i].displayName == name) {
            s.fileBrowser.cursor = static_cast<int>(i);
            return true;
        }
    return false;
}

// Android with no folder chosen: every app folder is the list of folders, which holds only ADD FOLDER.
struct NoFolderFs : StdFileSystem {
    using StdFileSystem::StdFileSystem;
    const std::string ROOTS = "pt://roots";
    bool              granted = false;   // true: the user has chosen a folder
    std::string projects_directory() override { return granted ? StdFileSystem::projects_directory() : ROOTS; }
    std::string samples_directory() override { return granted ? StdFileSystem::samples_directory() : ROOTS; }
    std::string soundfonts_directory() override { return granted ? StdFileSystem::soundfonts_directory() : ROOTS; }
    std::string parent_path(const std::string& p) override { return p == ROOTS ? "" : StdFileSystem::parent_path(p); }
    bool is_directory(const std::string& p) override { return p == ROOTS || StdFileSystem::is_directory(p); }
    bool file_exists(const std::string& p) override { return p == ROOTS || StdFileSystem::file_exists(p); }
    bool write_file(const std::string& p, const std::string& c) override {
        return p.rfind(ROOTS, 0) != 0 && StdFileSystem::write_file(p, c);
    }
    std::vector<FileInfo> list_files(const std::string& d) override {
        if (d != ROOTS) return StdFileSystem::list_files(d);
        FileInfo add;
        add.path = ROOTS + "/add";
        add.name = "ADD FOLDER...";
        add.isAction = true;
        return {add};
    }
};

// Android 16 can list a full folder as empty; a file asked for by name is still there.
struct EmptyListingFs : StdFileSystem {
    using StdFileSystem::StdFileSystem;
    std::vector<FileInfo> list_files(const std::string&) override { return {}; }
};

// PROJECT's LOAD from TABLETOP: R+up goes to PROJECT.
void from_tabletop(AppState& s, InputDispatcher& dispatch) {
    s.currentScreen = ScreenType::PROJECT;
    s.projectCursor = {static_cast<int>(ProjectRow::TABLETOP), 1};
    dispatch.on_button_a();
    CHECK(s.tabletop.open);
    dispatch.on_r_up();
    CHECK(!s.tabletop.open && s.currentScreen == ScreenType::PROJECT);
}

int demo_rows(const AppState& s) {
    int n = 0;
    for (const auto& it : s.fileBrowser.items) n += it.displayName.rfind("DEMO", 0) == 0;
    return n;
}

void shot(const AppState& s, const std::string& path) {
    Canvas        canvas;
    TrackerLayout layout;
    layout.draw(canvas, s);
    std::ofstream out(path, std::ios::binary);
    out << "P6\n" << DESIGN_W << ' ' << DESIGN_H << "\n255\n";
    for (int i = 0; i < DESIGN_W * DESIGN_H; ++i) {
        const uint32_t p = canvas.pixels()[i];
        out.put(static_cast<char>(p >> 16)).put(static_cast<char>(p >> 8)).put(static_cast<char>(p));
    }
    CHECK(out.good());
}

}  // namespace

int main(int argc, char** argv) {
    CHECK(argc == 3 || argc == 4);
    const std::string song = read_file(argv[1]);
    const std::string sounds = argv[2];
    CHECK(song.find("\"name\":\"DEMO\"") != std::string::npos);   // or a renamed copy saves over DEMO.ptp

    std::string shipped = song;   // what the package holds
    const auto  package = [&](const std::string& path, std::string& bytes) {
        if (path == "demo.ptp") {
            bytes = shipped;
            return true;
        }
        if (!fs::is_regular_file(sounds + "/" + path)) return false;
        bytes = read_file(sounds + "/" + path);
        return true;
    };

    fs::remove_all(HOME);
    StdFileSystem files(HOME);
    ptshell::install_factory_sounds(files, package);
    const std::string demo = files.projects_directory() + "/DEMO.ptp";
    const std::string next = files.projects_directory() + "/DEMO-2.ptp";

    // A new install.
    DemoSong got = ptshell::install_demo_song(files, package);
    CHECK(got.fresh && got.path == demo);
    CHECK(read_file(demo) == song);

    // The next start writes nothing.
    got = ptshell::install_demo_song(files, package);
    CHECK(!got.fresh && got.path == demo);

    // After the user saved another song and opened it, LOAD still lists the demo and A opens it whole.
    {
        Rig rig;
        rig.host.set_app_root(HOME);
        AppState        state;
        state.project = &rig.host.edit_project();
        InputDispatcher dispatch(state, rig.host, files);
        dispatch.set_media_base_dir(HOME);
        songcore::Project mine = songcore::make_default_project();
        mine.name              = "MINE";
        CHECK(files.write_file(files.projects_directory() + "/MINE.ptp", songcore::serialize_project(mine)));
        rig.load(mine);
        CHECK(load_lists(state, dispatch, "DEMO"));
        if (argc == 4) shot(state, argv[3]);
        dispatch.on_button_a();
        CHECK(rig.host.project().name == "DEMO");
        CHECK(rig.host.last_media_load().failed == 0);
        CHECK(rig.host.last_media_load().loaded > 0);
    }

    // An update replaces an untouched demo.
    shipped = song + " ";
    got     = ptshell::install_demo_song(files, package);
    CHECK(got.fresh && got.path == demo);
    CHECK(read_file(demo) == shipped);
    CHECK(!files.file_exists(next));

    // An update beside an edited demo: the edit stays, the new song is DEMO-2 and saves as DEMO-2.
    CHECK(files.write_file(demo, "my edit"));
    got = ptshell::install_demo_song(files, package);
    CHECK(!got.fresh && got.path == demo && read_file(demo) == "my edit");   // no update: nothing happens
    shipped = song + "  ";
    got     = ptshell::install_demo_song(files, package);
    CHECK(got.fresh && got.path == next);
    CHECK(read_file(demo) == "my edit");
    CHECK(read_file(next) == ptshell::demo_named(shipped, "DEMO-2"));
    CHECK(read_file(next).find("\"name\":\"DEMO-2\"") != std::string::npos);
    got = ptshell::install_demo_song(files, package);
    CHECK(!got.fresh && got.path == next);

    // The next update replaces the untouched DEMO-2; an edited one stays too.
    shipped = song + "   ";
    got     = ptshell::install_demo_song(files, package);
    CHECK(got.fresh && got.path == next && read_file(next) == ptshell::demo_named(shipped, "DEMO-2"));
    CHECK(files.write_file(next, "my second edit"));
    shipped = song + "    ";
    got     = ptshell::install_demo_song(files, package);
    CHECK(got.fresh && got.path == files.projects_directory() + "/DEMO-3.ptp");
    CHECK(read_file(demo) == "my edit" && read_file(next) == "my second edit");

    // A deleted DEMO comes back.
    CHECK(files.delete_path(demo));
    got = ptshell::install_demo_song(files, package);
    CHECK(read_file(demo) == shipped);

    // A file of the user's own named DEMO, before the first install.
    fs::remove_all(HOME);
    CHECK(files.write_file(files.projects_directory() + "/DEMO.ptp", "mine"));
    got = ptshell::install_demo_song(files, package);
    CHECK(got.fresh && got.path == next && read_file(demo) == "mine");

    // A package without the song does nothing.
    CHECK(ptshell::install_demo_song(files, [](const std::string&, std::string&) { return false; }).path.empty());

    // Unsaved work is kept as a project, and the autosave goes.
    CHECK(files.write_file(files.autosave_file_path(), "unsaved"));
    CHECK(ptshell::demo_keep_unsaved(files));
    CHECK(!files.file_exists(files.autosave_file_path()));
    CHECK(read_file(files.projects_directory() + "/RECOVERED.ptp") == "unsaved");

    // LOAD with the demo from the app (ui/factory_files.h), where the installed file cannot be listed:
    // no folder chosen, a folder that lists empty, and a projects folder of the user's in config.json.
    // From the tracker and from TABLETOP.
    for (int kind = 0; kind < 3; ++kind)
        for (const bool tabletop : {false, true}) {
            fs::remove_all(HOME);
            const std::string own = HOME + "/private";
            StdFileSystem     privateFiles(own);
            NoFolderFs        none(HOME + "/shared", own);
            EmptyListingFs    empty(own);
            StdFileSystem     plain(own);
            StdFileSystem&    f = kind == 0 ? static_cast<StdFileSystem&>(none) : kind == 1 ? empty : plain;
            ptshell::install_factory_sounds(privateFiles, package);   // android-main.cpp, and with a folder
            const DemoSong d = ptshell::install_demo_song(f, package);
            CHECK(d.path.empty() == (kind == 0));

            Rig rig;
            rig.host.set_app_root(kind == 0 ? "pt://roots" : own);
            AppState state;
            state.project = &rig.host.edit_project();
            InputDispatcher dispatch(state, rig.host, f);
            dispatch.set_demo(song, d.path, own);
            if (kind == 2) {
                CHECK(!plain.make_app_folder("Mine").empty());
                state.folderConfig.projects = "Mine";
            }
            if (tabletop) from_tabletop(state, dispatch);

            CHECK(load_lists(state, dispatch, "DEMO"));
            CHECK(demo_rows(state) == 1);
            CHECK(state.fileBrowser.current()->isFactory);
            if (argc == 4 && !tabletop) shot(state, std::string(argv[3]) + "." + std::to_string(kind));
            // Read only: SELECT+B arms no delete.
            dispatch.on_select_b();
            CHECK(state.fileBrowser.mode == BrowserMode::NORMAL && !state.fileBrowser.statusMessage.empty() && !state.fileBrowser.statusSuccess);
            dispatch.on_button_a();
            CHECK(rig.host.project().name == "DEMO");
            CHECK(rig.host.last_media_load().failed == 0);
            CHECK(rig.host.last_media_load().loaded > 0);
            if (tabletop) {
                dispatch.on_r_down();
                CHECK(state.tabletop.open);
            }
        }

    // A folder chosen after the start (app.cpp, back from Android's picker): the installed file is listed.
    {
        fs::remove_all(HOME);
        const std::string own = HOME + "/private";
        NoFolderFs        later(HOME + "/shared", own);
        Rig               rig;
        AppState          state;
        state.project = &rig.host.edit_project();
        InputDispatcher dispatch(state, rig.host, later);
        dispatch.set_demo(song, ptshell::install_demo_song(later, package).path, own);
        CHECK(load_lists(state, dispatch, "DEMO") && state.fileBrowser.current()->isFactory);
        dispatch.on_button_b();
        later.granted = true;
        dispatch.set_demo(song, ptshell::install_demo_song(later, package).path, own);
        CHECK(load_lists(state, dispatch, "DEMO") && demo_rows(state) == 1);
        CHECK(!state.fileBrowser.current()->isFactory);
    }

    // SAVE of the app's demo, after a folder with a DEMO of the user's was chosen: DEMO-2.
    {
        fs::remove_all(HOME);
        const std::string own = HOME + "/private";
        StdFileSystem     files2(own);
        const std::string mine = files2.projects_directory() + "/DEMO.ptp";
        CHECK(files2.write_file(mine, "mine"));
        Rig      rig;
        AppState state;
        state.project = &rig.host.edit_project();
        InputDispatcher dispatch(state, rig.host, files2);
        const auto      save = [&] {
            state.currentScreen = ScreenType::PROJECT;
            state.projectCursor = {static_cast<int>(ProjectRow::PROJECT), 1};
            dispatch.on_button_a();
        };
        dispatch.set_demo(song, "", own);
        CHECK(load_lists(state, dispatch, "DEMO") && demo_rows(state) == 2);
        while (!state.fileBrowser.current()->isFactory) ++state.fileBrowser.cursor;
        dispatch.on_button_a();
        save();
        CHECK(read_file(mine) == "mine");
        CHECK(rig.host.project().name == "DEMO-2");
        CHECK(state.statusMessage == "SAVED AS DEMO-2");
        save();   // its own file now
        CHECK(state.statusMessage == "SAVED");
        CHECK(!files2.file_exists(files2.projects_directory() + "/DEMO-3.ptp"));
    }

    fs::remove_all(HOME);
    std::printf("demo_song_test: ok\n");
    return 0;
}
