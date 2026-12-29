#pragma once

// Debug builds only: the bundled demo song (shell/web/demo.ptp, an APK asset), put in front of the
// tester at start. It follows `install_demo` in shell/web/main-web.cpp; here there may be no folder yet.

#include "ui/filesystem.h"

#include <SDL.h>

#include <cstdio>
#include <string>

namespace ptshell {

// Copies the file at `path` to a free Projects/<name>[-n].ptp. True when `path` may be overwritten or
// deleted: there is no file, it equals `seed`, or the copy is written.
inline bool demo_keep_copy(pt::ui::FileSystem& fs, const std::string& path, const std::string& name,
                           const std::string& seed) {
    if (!fs.file_exists(path)) return true;
    std::string content;
    if (!fs.read_file(path, content)) return false;
    if (content == seed) return true;
    std::string copy = fs.projects_directory() + "/" + name + ".ptp";
    for (int n = 2; fs.file_exists(copy); ++n)
        copy = fs.projects_directory() + "/" + name + "-" + std::to_string(n) + ".ptp";
    if (!fs.write_file(copy, content)) return false;
    std::printf("demo:    old work kept as %s\n", copy.c_str());
    return true;
}

// Installs Projects/DEMO.ptp when it is missing or the bundled song changed. True = open the song in
// `blob` now. The app does not remember the last project, so the demo opens at each start in place of
// an empty one, unless unsaved work waits for RECOVER WORK?. The stamp is written only after an
// install, so the start that first has a folder still opens the demo.
// `hasFolder` false = nothing can be saved, so there is no project of the user's to take over.
inline bool boot_demo(pt::ui::FileSystem& fs, const std::string& privateRoot, bool hasFolder,
                      std::string& blob, std::string& path) {
    size_t size  = 0;
    void*  bytes = SDL_LoadFile("demo.ptp", &size);   // a relative path reads the APK's assets
    if (!bytes) {
        std::printf("demo:    not in the APK - %s\n", SDL_GetError());
        return false;
    }
    const std::string seed(static_cast<const char*>(bytes), size);
    SDL_free(bytes);

    const std::string autosave = fs.autosave_file_path();

    if (!hasFolder) {
        // Unsaved work cannot be copied anywhere yet: leave it to RECOVER WORK?.
        if (fs.file_exists(autosave)) return false;
        blob = seed;
        path = "demo.ptp (in the APK)";
        std::printf("demo:    opened from the APK (no folder chosen yet)\n");
        return true;
    }

    const std::string stamp = privateRoot + "/demo.seed";
    const std::string demo  = fs.projects_directory() + "/DEMO.ptp";
    std::string       installed;
    const bool        changed = !fs.read_file(stamp, installed) || installed != seed;
    if (!changed && fs.file_exists(demo)) {
        if (fs.file_exists(autosave) || !fs.read_file(demo, blob)) return false;
        path = demo;
        std::printf("demo:    opened\n");
        return true;
    }

    // A new song opens with no recovery question in front of it; the unsaved work is kept first.
    if (changed) {
        if (!demo_keep_copy(fs, autosave, "RECOVERED", seed)) return false;
        if (fs.file_exists(autosave)) fs.delete_path(autosave);
    }

    if (demo_keep_copy(fs, demo, "DEMO-OLD", seed) && fs.write_file(demo, seed) && fs.write_file(stamp, seed))
        std::printf("demo:    installed as %s\n", demo.c_str());
    else
        std::printf("demo:    INSTALL FAILED - %s\n", demo.c_str());

    if (!changed) return false;
    blob = seed;
    path = demo;
    std::printf("demo:    opened\n");
    return true;
}

}  // namespace ptshell
