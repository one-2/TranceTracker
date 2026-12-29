// render_ptp <project.ptp> <out.wav> [stemsMode] — the project's whole song, as an export makes it.
#include <cstdio>
#include <cstdlib>
#include <memory>

#include "songcore/host.h"

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: render_ptp <project.ptp> <out.wav> [stemsMode]\n");
        return 2;
    }
    auto engine = std::make_unique<AudioEngine>();
    songcore::SongcoreHost host(engine.get(), AudioEngine::SAMPLE_RATE);
    if (!host.load_project_file(argv[1], "")) {
        std::fprintf(stderr, "cannot load %s\n", argv[1]);
        return 1;
    }
    songcore::RenderOptions opts;
    opts.stemsMode      = argc > 3 ? std::atoi(argv[3]) : 0;
    opts.applyMasterBus = opts.stemsMode == 0;
    const songcore::RenderStats stats = host.render_song_to_wav(argv[2], opts);
    if (!stats.ok || stats.totalFrames <= 0) {
        std::fprintf(stderr, "render failed\n");
        return 1;
    }
    std::printf("%s: %lld frames\n", argv[2], static_cast<long long>(stats.totalFrames));
    return 0;
}
