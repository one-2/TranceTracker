// demo_test <demo.ptp> <out.wav> <resaved.json> <sounds dir> — the bundled demo loads with every factory
// sound it names, names only synth parameters that exist, and renders as a whole song. tools/ci/demo_check.py
// then reads the two files it writes.
#include "common.h"

#include <cstring>

using namespace songcore;

int main(int argc, char** argv) {
    CHECK(argc == 5);
    Rig rig;
    rig.host.set_app_root(argv[4]);   // the song's Samples/ and Soundfonts/ paths
    const Project p = rig.open(argv[1]);
    CHECK(rig.host.last_media_load().failed == 0);
    CHECK(rig.host.last_media_load().loaded > 0);

    // A value the loader did not understand is dropped or changed here; demo_check.py compares.
    std::ofstream resaved(argv[3], std::ios::binary);
    resaved << serialize_project(p);
    resaved.close();
    CHECK(resaved.good());

    // Parameter names are free text to the loader, so a wrong one would be kept and do nothing.
    for (const Instrument& ins : p.instruments)
        for (const auto& patch : ins.va) {
            const int index = va_engine_index(ins.instrumentType);
            CHECK(index >= 0);
            const synth::va::Engine& e = synth::va::engine(index);
            CHECK(patch.first == e.key());
            for (const auto& param : patch.second.params) {
                int i = 0;
                while (i < e.paramCount && param.first != e.params[i].name) ++i;
                if (i == e.paramCount || !synth::va::takes(static_cast<uint8_t>(param.second), e.params[i].top)) {
                    std::fprintf(stderr, "instrument %d: %s has no %s = %d\n", ins.id, e.name, param.first.c_str(),
                                 param.second);
                    return 1;
                }
            }
        }

    RenderOptions opts;
    const RenderStats stats = rig.host.render_song_to_wav(argv[2], opts);
    CHECK(stats.ok && stats.songFrames > 0);
    std::printf("song %lld frames, tail %lld frames\n", static_cast<long long>(stats.songFrames),
                static_cast<long long>(stats.tailFrames));
    return 0;
}
