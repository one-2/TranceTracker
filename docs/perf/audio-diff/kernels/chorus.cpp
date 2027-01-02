// #95: the CHORUS bus alone, noise muted as the engine mutes it. Stereo float32.
// Inputs: saw, noise burst then silence, quiet sine. Modes I, II, I+II.
#include <cmath>
#include "effects/modules/bus-chorus.h"
#include "common.h"
int main(int argc, char** argv) {
    for (int mode = 1; mode <= 3; ++mode)
        for (int sig = 0; sig < 3; ++sig) {
            kr106::Chorus c;
            c.mAnalogMul = c.mMainsMul = c.mClockMul = 0.0f;
            c.Init(48000.0f);
            c.SetMode(mode);
            for (int i = 0; i < 48000 * 10; ++i) {
                float in;
                if (sig == 0) in = 0.5f * (2.0f * std::fmod(i * 110.0f / 48000.0f, 1.0f) - 1.0f);
                else if (sig == 1) in = (i % 96000 < 4800) ? (int(rnd() % 20001) - 10000) / 20000.0f : 0.0f;
                else in = 0.01f * std::sin(2 * 3.14159265f * 440.0f * i / 48000.0f);
                float l = 0, r = 0;
                c.Process(in, l, r);
                g_out.push_back(l);
                g_out.push_back(r);
            }
        }
    return argc > 1 ? write_out(argv[1]) : 1;
}
