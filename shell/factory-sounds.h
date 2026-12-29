#pragma once

// The factory sounds (sounds/ in the repo, factory-sounds/ in a package, assets in the APK): copied into
// the user's Samples/ and Soundfonts/, so that LOAD shows them. SOURCES.tsv there lists the files.

#include "ui/filesystem.h"

#include <cstdio>
#include <functional>
#include <string>

namespace ptshell {

// Reads a shipped file; `path` is relative to sounds/. False = not in this package.
using SoundReader = std::function<bool(const std::string& path, std::string& bytes)>;

// A copy of the list last installed, at the top of the user's folder. While it matches, nothing is copied,
// so a sound the user deletes stays deleted. Deleting this file brings the sounds back at the next start.
inline constexpr const char* FACTORY_STAMP = "factory-sounds.txt";

// Copies each listed file the user does not have. Never writes over a file. Returns the number copied.
inline int install_factory_sounds(pt::ui::FileSystem& fs, const SoundReader& read) {
    std::string list;
    if (!read("SOURCES.tsv", list)) return 0;

    const std::string samples    = fs.samples_directory();
    const std::string soundfonts = fs.soundfonts_directory();
    // Android with no folder chosen answers one place for every folder: there is nowhere to copy to.
    if (samples.empty() || samples == soundfonts) return 0;

    const std::string stamp = fs.parent_path(samples) + "/" + FACTORY_STAMP;
    std::string       done;
    if (fs.read_file(stamp, done) && done == list) return 0;

    int copied = 0, failed = 0;
    for (size_t at = 0, end = 0; at < list.size(); at = end + 1) {
        end = list.find('\n', at);
        if (end == std::string::npos) end = list.size();
        const std::string line = list.substr(at, end - at);
        if (line.empty() || line[0] == '#') continue;
        const std::string path = line.substr(0, line.find('\t'));

        size_t slash = path.find('/');
        if (slash == std::string::npos || path.find("..") != std::string::npos) continue;
        const std::string top = path.substr(0, slash);
        if (top != "Samples" && top != "Soundfonts") continue;

        std::string folder = top == "Samples" ? samples : soundfonts;
        for (size_t next = path.find('/', slash + 1); next != std::string::npos; next = path.find('/', slash + 1)) {
            const std::string name = path.substr(slash + 1, next - slash - 1);
            if (!fs.is_directory(folder + "/" + name)) fs.create_folder(folder, name);
            folder += "/" + name;
            slash = next;
        }

        const std::string target = folder + "/" + path.substr(slash + 1);
        if (fs.file_exists(target)) continue;
        std::string bytes;
        if (read(path, bytes) && fs.write_bytes(target, bytes.data(), bytes.size())) ++copied;
        else ++failed;
    }

    // A failure (a full card) is tried again at the next start.
    if (failed == 0) fs.write_file(stamp, list);
    std::printf("sounds:  %d factory file(s) copied, %d failed\n", copied, failed);
    return copied;
}

}  // namespace ptshell
