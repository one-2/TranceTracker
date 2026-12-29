#pragma once
// Not from Open303: written for this tree, in place of the upstream header of the same name. Only what
// the files copied into this folder use. All of it in namespace rosic.
#include <math.h>
#include <stdlib.h>

#include "GlobalDefinitions.h"

namespace rosic {

inline double dB2amp(double dB) { return exp(dB * 0.11512925464970228420089957273422); }
inline double amp2dB(double amp) { return 8.6858896380650365530225783783321 * log(amp); }
inline double pitchOffsetToFreqFactor(double semitones) { return exp(0.057762265046662109118102676788181 * semitones); }

inline void sinCos(double x, double* s, double* c) {
    *s = sin(x);
    *c = cos(x);
}

template <class T>
inline T clip(T x, T lo, T hi) {
    return x > hi ? hi : x < lo ? lo : x;
}

}  // namespace rosic
