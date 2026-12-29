#pragma once
// What the tests share: an engine with a host, a project pushed as bytes, a render read back.
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

#include "songcore/host.h"

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            std::exit(1);                                                        \
        }                                                                        \
    } while (0)

inline std::string read_file(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}

struct Rig {
    std::unique_ptr<AudioEngine> engine = std::make_unique<AudioEngine>();
    songcore::SongcoreHost host{engine.get(), AudioEngine::SAMPLE_RATE};

    // Through the file's own bytes, so every render also reads back what a save writes.
    void load(const songcore::Project& p) {
        CHECK(host.push_project(songcore::serialize_project(p)));
        host.push_params();
    }
    songcore::Project open(const std::string& path) {
        CHECK(host.load_project_file(path, ""));
        return host.project();
    }
    std::string render(const songcore::Project& p, int stemsMode = 0) {
        load(p);
        songcore::RenderOptions opts;
        opts.stemsMode      = stemsMode;
        opts.applyMasterBus = stemsMode == 0;
        const std::string path = "bus_test.wav";
        const songcore::RenderStats stats = host.render_song_to_wav(path, opts);
        CHECK(stats.ok && stats.totalFrames > 0);
        std::string bytes = read_file(path);
        std::remove(path.c_str());
        return bytes;
    }
};

// Any sample off zero past the header.
inline bool audible(const std::string& wav) {
    for (size_t i = 44; i < wav.size(); ++i)
        if (wav[i] != 0) return true;
    return false;
}

inline void add_bus(songcore::Project& p, int bus, int type) {
    songcore::BusSlot& s = p.fxSlots[static_cast<size_t>(bus)];
    s      = songcore::BusSlot{};
    s.type = type;
    s.wet  = 0xC0;
    s.delay.time = 0x20;
}
