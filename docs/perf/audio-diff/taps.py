#!/usr/bin/env python3
"""The causal chain: after against before at every stage tap, and how the difference goes on in time.
Repo root; after render.py, loads.py and strip.py."""
import glob, os, subprocess
import numpy as np
import render as r

def stages(title, a, b):
    print(f'== {title}')
    for path in sorted(glob.glob(f'{a}/*.f32')):
        name = os.path.basename(path)
        x = r.compare(r.floats(path), r.floats(f'{b}/{name}'))
        print(f'{name:18s} n={x[0]:9d} differ={x[1]:9d} first={x[2]:9d} size={x[3]:.2e} max={x[4]:.2e} rms={x[5]:.2e}')

def every_tap(cfg, v, mat): return r.render(cfg, v, mat, None, out=f'{r.W}/t/{cfg}-{v}-{mat}')

for cfg, patch, mat in (('gcc', 'p97', 'solo_mono'), ('gcc', 'p101', 'solo_mono'), ('arm', 'p95', 'demo'), ('arm', 'p107', 'solo_sf')):
    stages(f'{patch} {cfg} {mat}', every_tap(cfg, 'base', mat), every_tap(cfg, patch, mat))
for v in ('base', 'p95'):                                    # the standard load alone
    d = f'{r.W}/t/std-{v}'
    os.makedirs(d, exist_ok=True)
    subprocess.run([f'{r.W}/bin/bench-arm-{v}', '--load', 'standard', '--runs', '1', '--seconds', '10'],
                   env=dict(os.environ, AD_TAPS=d), cwd=d, check=True, stdout=subprocess.DEVNULL)
stages('p95 arm standard load', f'{r.W}/t/std-base', f'{r.W}/t/std-p95')

print('== rms of the difference in each quarter of the render')
for patch, cfg, mat in (('p95', 'arm', 'demo'), ('p97', 'gcc', 'demo'), ('p101', 'gcc', 'demo'), ('p107', 'arm', 'demo')):
    a, b = (r.floats(r.render(cfg, v, mat) + '/final.f32') for v in ('base', patch))
    d = b.astype(float) - a
    q = len(d) // 4
    print(patch, ' '.join(f'{np.sqrt((d[i * q:(i + 1) * q] ** 2).mean()):.1e}' for i in range(4)),
          f'| last 2 s max {np.abs(d[-176400:]).max():.1e}')
