#pragma once

// The demo song (shell/web/demo.ptp, the one copy; each package ships it beside the factory sounds):
// installed into the user's Projects/, so that LOAD shows it. It never writes over a file that the user
// changed or made. Such a file stays, and the new song gets the next free name: DEMO-2, DEMO-3, ...

#include "factory-sounds.h"   // SoundReader

#include <cstdio>
#include <string>

namespace ptshell {

inline constexpr const char* DEMO_NAME = "DEMO";

// `song` with its project name set to `name`, so that SAVE writes to the file it was opened from.
inline std::string demo_named(std::string song, const std::string& name) {
    const std::string key = std::string("\"name\":\"") + DEMO_NAME + "\"";
    if (const size_t at = song.find(key); at != std::string::npos)
        song.replace(at, key.size(), "\"name\":\"" + name + "\"");
    return song;
}

struct DemoSong {
    std::string path;            // the file to open for the demo; empty when there is none
    bool        fresh = false;   // this start installed a song that differs from the last one
};

// demo.seed, beside the settings, is a copy of the file last written. It tells an untouched file from one
// that the user changed. A deleted DEMO.ptp comes back at the next start.
inline DemoSong install_demo_song(pt::ui::FileSystem& fs, const SoundReader& read) {
    DemoSong    out;
    std::string song;
    if (!read("demo.ptp", song)) return out;

    const std::string projects = fs.projects_directory();
    // Android with no folder chosen: there is nowhere to install to.
    if (projects.empty() || projects == fs.soundfonts_directory()) return out;

    const auto name_of = [](int n) { return n == 1 ? std::string(DEMO_NAME) : DEMO_NAME + ("-" + std::to_string(n)); };
    const auto path_of = [&](int n) { return projects + "/" + name_of(n) + ".ptp"; };
    constexpr int NAMES = 99;

    const std::string stamp = fs.parent_path(fs.settings_path()) + "/demo.seed";
    std::string       last;
    fs.read_file(stamp, last);

    // This song is installed already, and both its file and DEMO.ptp are there: nothing to write.
    int installed = 0;
    for (int n = 1; n <= NAMES && !installed; ++n)
        if (last == demo_named(song, name_of(n))) installed = n;
    if (installed && fs.file_exists(path_of(installed)) && fs.file_exists(path_of(1))) {
        out.path = path_of(installed);
        return out;
    }

    for (int n = 1; n <= NAMES; ++n) {
        const std::string path = path_of(n), wanted = demo_named(song, name_of(n));
        if (fs.file_exists(path)) {
            std::string have;
            if (!fs.read_file(path, have) || (have != last && have != wanted)) continue;   // the user's
        }
        if (!fs.write_file(path, wanted) || !fs.write_file(stamp, wanted)) {
            std::printf("demo:    INSTALL FAILED - %s\n", path.c_str());
            return out;
        }
        std::printf("demo:    installed as %s\n", path.c_str());
        out.path  = path;
        out.fresh = !installed;
        return out;
    }
    return out;
}

// Before a new demo opens in place of the last session: keeps unsaved work as Projects/RECOVERED.ptp, so
// that no recovery question stands in front of the song. False = the copy failed; the autosave stays.
inline bool demo_keep_unsaved(pt::ui::FileSystem& fs) {
    const std::string autosave = fs.autosave_file_path();
    if (!fs.file_exists(autosave)) return true;
    std::string content;
    if (!fs.read_file(autosave, content)) return false;
    std::string copy = fs.projects_directory() + "/RECOVERED.ptp";
    for (int n = 2; fs.file_exists(copy); ++n)
        copy = fs.projects_directory() + "/RECOVERED-" + std::to_string(n) + ".ptp";
    if (!fs.write_file(copy, content)) return false;
    std::printf("demo:    old work kept as %s\n", copy.c_str());
    return fs.delete_path(autosave);
}

}  // namespace ptshell
