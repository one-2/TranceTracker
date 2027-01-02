#!/usr/bin/env python3
"""Why a difference of the voice grows 100x: the EQ's own rounding. The MONO voice of both builds
through one bell (the demo's MONO BASS band), in float32 as the engine computes it and in float64.
Repo root; after render.py."""
import math
import numpy as np
import render as r

def bell(freq_hex, gain_hex, q_hex, sr=44100.0):     # eqBiquadCoeffs, EQ_BELL
    hz = 20.0 * 1000.0 ** (freq_hex / 255.0)
    db = gain_hex / 10.0 - 12.0; q = 0.1 * 100.0 ** (q_hex / 255.0)
    w0 = 2 * math.pi * hz / sr; V = 10 ** (abs(db) / 20); k = math.tan(w0 / 2); kk = k * k
    nk, dk = (V * k / q, k / q) if db >= 0 else (k / q, V * k / q)
    b = [1 + nk + kk, 2 * (kk - 1), 1 - nk + kk]; a = [1 + dk + kk, 2 * (kk - 1), 1 - dk + kk]
    return [v / a[0] for v in b + a[1:]]

def df1(x, c, f):
    b0, b1, b2, a1, a2 = (f(v) for v in c)
    y = np.empty(len(x)); x1 = x2 = y1 = y2 = f(0)
    for i, v in enumerate(x):
        v = f(v)
        o = b0 * v + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2
        x2, x1, y2, y1 = x1, v, y1, o
        y[i] = o
    return y

def peak(x): return float(np.abs(x).max())

name = 'strip_no_EQ'
for patch in ('p97', 'p101'):
    a = r.floats(r.render('gcc', 'base', name, 'mono1_voice') + '/mono1_voice.f32')
    b = r.floats(r.render('gcc', patch, name, 'mono1_voice') + '/mono1_voice.f32')
    s = int(np.argmax(np.abs(a) > 0.01)); a, b = a[s:s + 220500].copy(), b[s:s + 220500].copy()
    c = bell(59, 160, 128)
    A32, B32, A64, B64 = df1(a, c, np.float32), df1(b, c, np.float32), df1(a, c, float), df1(b, c, float)
    print(f'{patch}: n={len(a)} voice diff {peak(b - a.astype(float)):.2e} | float64 EQ diff {peak(B64 - A64):.2e}'
          f' | float32 EQ diff {peak(B32 - A32):.2e} | float32 EQ own error, before {peak(A32 - A64):.2e}'
          f' after {peak(B32 - B64):.2e}')
