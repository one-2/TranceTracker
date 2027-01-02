// ad_render <project.ptp> <sounds dir> <out.wav>: one export, as PROJECT's export makes it.
#include "common.h"
using namespace songcore;
int main(int argc, char** argv) {
    CHECK(argc == 4);
    Rig rig;
    rig.host.set_app_root(argv[2]);
    const Project p = rig.open(argv[1]);
    const RenderStats s = rig.host.render_song_to_wav(argv[3], RenderOptions());
    CHECK(s.ok);
    std::printf("%lld frames, %d media failed\n", static_cast<long long>(s.totalFrames), rig.host.last_media_load().failed);
    return 0;
}
