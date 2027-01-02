#!/usr/bin/env python3
"""#101's large differences: are they bigger than what the unchanged voice does to itself? 400 random
MONO settings, 2 s each. Against the original build: the patch; the original with multiply-add (as on
aarch64); the original with the filter's g moved up by one float step. Repo root; after kernels.py."""
import os, shutil
import numpy as np
import kernels as k

def per_patch(x): return np.asarray(x).reshape(400, -1).astype(np.float64)

def bands(x):                                   # third-octave powers, 31 Hz to 16 kHz
    n = 4096; w = np.hanning(n); p = 0
    for s in range(0, len(x) - n, 2048): p = p + np.abs(np.fft.rfft(x[s:s + n] * w)) ** 2
    f = np.fft.rfftfreq(n, 1 / 48000)
    return np.array([p[(f >= c / 2 ** (1 / 6)) & (f < c * 2 ** (1 / 6))].sum() for c in 1000 * 2 ** (np.arange(-15, 13) / 3)])

def main():
    ulp = f'{k.W}/src/ulp'
    if not os.path.exists(ulp):
        shutil.copytree(f'{k.W}/src/base', ulp)
        p = f'{ulp}/native/synths/va/mono/mz101/Engine.cpp'
        s = open(p).read(); old = 'const float g = std::tan((float) pi * fc / rateInt);'
        assert old in s
        open(p, 'w').write(s.replace(old, 'const float g = std::nextafter(std::tan((float) pi * fc / rateInt), 10.0f);'))
    run = lambda v, flags: per_patch(k.run(k.build('mono random', v, 'g++', k.FLAGS[flags], flags), ['random']))
    a = run('base', 'x86')
    others = {'patch #101': run('p101', 'x86'), 'patch #97': run('p97', 'x86'),
              'original, multiply-add': run('base', 'fma'), 'original, g + 1 float step': run('ulp', 'x86')}
    ref = [bands(x) for x in a]
    rows = []
    for name, b in others.items():
        mx = np.abs(b - a).max(1)
        level, band = [], []
        for i in range(400):
            ra, rb = np.sqrt((a[i] ** 2).mean()), np.sqrt((b[i] ** 2).mean())
            if ra < 1e-3: continue
            level.append(abs(20 * np.log10(rb / ra)))
            B = bands(b[i]); m = ref[i] > ref[i].max() * 1e-3        # bands within 30 dB of the strongest
            band.append(np.abs(10 * np.log10(B[m] / ref[i][m])).max())
        rows.append((name, int((mx > 1e-5).sum()), int((mx > 1e-3).sum()), int((mx > 0.1).sum()), mx.max(),
                     max(level), int((np.array(band) > 1).sum()), max(band), len(band)))
        print('%-28s >1e-5 %3d  >1e-3 %3d  >0.1 %3d  max %.2f  level max %.2f dB  bands>1dB %d (max %.1f dB) of %d' % rows[-1])
    with open(f'{k.W}/sensitivity.tsv', 'w') as f:
        for r in rows: f.write('\t'.join(map(str, r)) + '\n')

if __name__ == '__main__':
    main()
