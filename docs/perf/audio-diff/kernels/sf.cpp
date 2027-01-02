// #107: tsf_voice_render alone. Every preset of the SoundFont, 6 keys, low-pass on and off. Stereo float32.
// sf OUT font.sf2
#include <cstdlib>
#define TSF_IMPLEMENTATION
#define TSF_END_FADE 64.0
#include "vendor/tsf/tsf.h"
#include "common.h"
int main(int argc, char** argv) {
    if (argc < 3) return 1;
    tsf* h = tsf_load_filename(argv[2]);
    if (!h) return 2;
    tsf_set_output(h, TSF_STEREO_INTERLEAVED, 44100, -6.0f);
    const int keys[6] = {28, 40, 52, 64, 76, 91};
    float buf[512];
    for (int p = 0; p < tsf_get_presetcount(h); ++p)
        for (int k = 0; k < 6; ++k) {
            tsf_reset(h);
            tsf_note_on(h, p, keys[k], 0.4f + 0.1f * k);
            for (int b = 0; b < 344; ++b) {           // 2 s
                const int n = 1 + int(rnd() % 256);   // uneven block sizes, as strums and note-offs make
                if (b == 250) tsf_note_off(h, p, keys[k]);
                tsf_render_float(h, buf, n, 0);
                g_out.insert(g_out.end(), buf, buf + 2 * n);
            }
        }
    tsf_close(h);
    return write_out(argv[1]);
}
