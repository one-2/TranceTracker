#pragma once

// Debug builds only: the demo song (demo-song.h) opens at start, in front of the tester. It follows the
// start of shell/web/main-web.cpp; here there may be no folder yet.

#include "demo-song.h"

#include <cstdio>
#include <string>

namespace ptshell {

// True = open the song in `blob` now. The app does not remember the last project, so the demo opens at
// each start in place of an empty one, unless unsaved work waits for RECOVER WORK?.
// `hasFolder` false = nothing can be saved, so there is no project of the user's to take over.
inline bool boot_demo(pt::ui::FileSystem& fs, const SoundReader& read, bool hasFolder, std::string& blob,
                      std::string& path) {
    const std::string autosave = fs.autosave_file_path();

    if (!hasFolder) {
        // Unsaved work cannot be copied anywhere yet: leave it to RECOVER WORK?.
        if (fs.file_exists(autosave) || !read("demo.ptp", blob)) return false;
        path = "demo.ptp (in the APK)";
        std::printf("demo:    opened from the APK (no folder chosen yet)\n");
        return true;
    }

    const DemoSong demo = install_demo_song(fs, read);
    if (demo.path.empty()) return false;
    // A new song opens with no recovery question in front of it; the unsaved work is kept first.
    if (demo.fresh ? !demo_keep_unsaved(fs) : fs.file_exists(autosave)) return false;
    if (!fs.read_file(demo.path, blob)) return false;
    path = demo.path;
    std::printf("demo:    opened\n");
    return true;
}

}  // namespace ptshell
