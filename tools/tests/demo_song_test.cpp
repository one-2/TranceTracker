// demo_song_test <demo.ptp> <sounds dir> [shot.ppm] — the demo song is in PROJECT's LOAD (shell/demo-song.h):
// on a new install and after other songs were saved. An update never writes over a file of the user's.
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
        if (argc == 4) {
            Canvas        canvas;
            TrackerLayout layout;
            layout.draw(canvas, state);
            std::ofstream shot(argv[3], std::ios::binary);
            shot << "P6\n" << DESIGN_W << ' ' << DESIGN_H << "\n255\n";
            for (int i = 0; i < DESIGN_W * DESIGN_H; ++i) {
                const uint32_t p = canvas.pixels()[i];
                shot.put(static_cast<char>(p >> 16)).put(static_cast<char>(p >> 8)).put(static_cast<char>(p));
            }
            CHECK(shot.good());
        }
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

    fs::remove_all(HOME);
    std::printf("demo_song_test: ok\n");
    return 0;
}
