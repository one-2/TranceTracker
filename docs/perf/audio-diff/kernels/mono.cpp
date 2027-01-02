// #97 and #101: the MONO voice as the tracker drives it (synths/va/mono). Mono float32.
// mono OUT presets | random [first count] . `random`: 400 settings, 2 s each, from a fixed seed.
#include <cstdlib>
#include <cstring>
#include "synths/va/va-voice.h"
#include "common.h"
int main(int argc, char** argv) {
    if (argc < 3) return 1;
    const synth::va::Engine& e = synth::va::mono_engine();
    const bool random = !std::strcmp(argv[2], "random");
    const int patches = random ? 400 : e.presetCount;
    const int frames = random ? 96000 : 48000 * 10;
    float buf[256];
    for (int p = 0; p < patches; ++p) {
        auto v = e.make();
        v->prepare(48000.0f);
        for (int i = 0; i < e.paramCount; ++i) {
            uint8_t val = e.presets[random ? 0 : p].value[i];
            if (random) {
                val = rnd() & 0xFF;
                while (!synth::va::takes(val, e.params[i].top)) val = rnd() & 0xFF;
            }
            v->set(i, val);
        }
        float note = 36;
        for (int at = 0, k = 0; at < frames; at += 256, ++k) {
            if (k % 90 == 0) { note = 36 + (k / 90 * 7) % 24; v->noteOn(note, 100, false); }
            if (k % 90 == 45) v->noteOff();
            v->render(buf, 256, note);
            g_out.insert(g_out.end(), buf, buf + 256);
        }
    }
    return write_out(argv[1]);
}
