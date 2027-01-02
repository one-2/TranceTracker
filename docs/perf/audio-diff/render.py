#!/usr/bin/env python3
"""Render every material with every build; keep the export's float samples. Compare after with before.
Run from the repo root after engine.sh and material.py. Writes agent-out/ad/render.tsv."""
import os, subprocess
from concurrent.futures import ThreadPoolExecutor
import numpy as np

R = os.getcwd(); W = f'{R}/agent-out/ad'
CFGS, PATCHES = ['gcc', 'clang', 'arm'], ['p95', 'p97', 'p101', 'p107']
MATS = ['demo', 'v2_basic', 'v2_dragonfly', 'solo_mono', 'solo_sf', 'solo_pump_pad']

def render(cfg, v, mat, only='final', out=None):
    """The float32 samples of one tap (`only` None: every tap) of one render."""
    d = out or f'{W}/r/{cfg}-{v}-{mat}'
    if not os.path.exists(f'{d}/done-{only}'):
        os.makedirs(d, exist_ok=True)
        env = dict(os.environ, AD_TAPS=d)
        if only: env['AD_ONLY'] = only
        subprocess.run([f'{W}/bin/{cfg}-{v}', f'{W}/mat/{mat}.ptp', f'{R}/sounds', f'{d}/out.wav'],
                       env=env, cwd=d, check=True, stdout=subprocess.DEVNULL)
        os.remove(f'{d}/out.wav')
        open(f'{d}/done-{only}', 'w').close()
    return d

def floats(path):
    return np.memmap(path, dtype=np.float32, mode='r') if os.path.getsize(path) else np.zeros(0, np.float32)

def compare(a, b, block=1 << 22):
    """(samples, differing, first index, first size, max |d|, rms d, peak |a|); a chunk at a time."""
    n = min(len(a), len(b)); count = 0; first = -1; size = mx = sq = peak = 0.0
    for s in range(0, n, block):
        x, y = np.asarray(a[s:s + block]), np.asarray(b[s:s + block])
        d = y.astype(np.float64) - x
        nz = np.flatnonzero(x.view(np.uint32) != y.view(np.uint32))
        count += len(nz)
        if first < 0 and len(nz): first, size = s + int(nz[0]), float(d[nz[0]])
        mx = max(mx, float(np.abs(d).max())); sq += float(d @ d); peak = max(peak, float(np.abs(x).max()))
    return n, count, first, size, mx, (sq / max(n, 1)) ** 0.5, peak

def main():
    jobs = [(c, v, m) for c in CFGS for v in ['base', *PATCHES] for m in MATS]
    with ThreadPoolExecutor(3) as ex:
        list(ex.map(lambda j: render(*j), jobs))
    with open(f'{W}/render.tsv', 'w') as f:
        f.write('patch\tcfg\tmaterial\tsamples\tdiffer\tfirst\tfirst_size\tmax\trms\tpeak\tlength_change\n')
        for c in CFGS:
            for p in PATCHES:
                for m in MATS:
                    a, b = floats(f'{W}/r/{c}-base-{m}/final.f32'), floats(f'{W}/r/{c}-{p}-{m}/final.f32')
                    row = (p, c, m, *compare(a, b), len(b) - len(a))
                    f.write('\t'.join(map(str, row)) + '\n'); print(*row)

if __name__ == '__main__':
    main()
