#!/usr/bin/env python3
"""Compile each kernel harness before and after its patch in each flag set, run both, compare the floats.
Run from the repo root after kernels.sh. Writes agent-out/ad/kernels.tsv."""
import os, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
import numpy as np

R = os.getcwd(); D = f'{R}/docs/perf/audio-diff'; W = f'{R}/agent-out/ad'
FLAGS = {                     # name: flags. "fma" = the CPU has multiply-add, as aarch64 has.
    'x86':          [],
    'x86 off':      ['-ffp-contract=off'],
    'fast':         ['-ffast-math'],
    'fast off':     ['-ffast-math', '-ffp-contract=off'],
    'fma':          ['-march=haswell'],
    'fma off':      ['-march=haswell', '-ffp-contract=off'],
    'fma fast':     ['-march=haswell', '-ffast-math'],
    'fma fast off': ['-march=haswell', '-ffast-math', '-ffp-contract=off'],
}
KERNELS = {  # name: (patches, sources, run args)
    'chorus':       (['p95'], [], [[]]),
    'mono presets': (['p97', 'p101'], ['synths/va/mono'], [['presets']]),
    'mono random':  (['p97', 'p101'], ['synths/va/mono'], [['random']]),
    'sf':           (['p107'], [], [[f'{R}/sounds/Soundfonts/Factory.sf2']]),
}

def build(kernel, variant, cxx, flags, name):
    src = f'{W}/src/{variant}/native'
    stem = kernel.split()[0]
    out = f'{W}/k/{stem}-{variant}-{cxx}-{name.replace(" ", "_")}'
    units = [f'{D}/kernels/{stem}.cpp']
    if stem == 'mono':
        units += [f'{src}/synths/va/mono/engine.cpp', f'{src}/synths/va/mono/mz101/Engine.cpp']
    if not os.path.exists(out):
        cmd = [cxx, '-std=gnu++17', '-O3', '-w', *flags]
        objs = []
        for i, u in enumerate(units):
            obj = f'{out}.{i}.o'
            # As native/CMakeLists.txt: the MONO files never get fast-math.
            extra = ['-fno-fast-math'] if '/synths/va/mono/' in u else []
            if extra and '-ffp-contract=off' in flags: extra.append('-ffp-contract=off')
            subprocess.run([*cmd, *extra, '-I', src, '-c', u, '-o', obj], check=True)
            objs.append(obj)
        subprocess.run([cxx, *flags, *objs, '-o', out], check=True)
    return out

def run(exe, args):
    f = exe + ('.' + args[0].split('/')[-1] if args else '') + '.f32'
    if not os.path.exists(f):
        subprocess.run([exe, f, *args], check=True)
    return np.memmap(f, dtype=np.float32, mode='r')

def compare(a, b):
    assert len(a) == len(b), (len(a), len(b))
    d = b.astype(np.float64) - a
    nz = np.flatnonzero(a.view(np.uint32) != b.view(np.uint32))
    return (len(a), len(nz), int(nz[0]) if len(nz) else -1,
            float(d[nz[0]]) if len(nz) else 0.0, float(np.abs(d).max()),
            float(np.sqrt(np.mean(d * d))), float(np.abs(a).max()))

def job(item):
    kernel, cxx, name = item
    patches, _, args = KERNELS[kernel]
    base = run(build(kernel, 'base', cxx, FLAGS[name], name), args[0])
    rows = []
    for p in patches:
        r = compare(base, run(build(kernel, p, cxx, FLAGS[name], name), args[0]))
        rows.append((p, kernel, cxx, name, *r))
        print(*rows[-1], flush=True)
    return rows

def main():
    items = [(k, c, f) for k in KERNELS for c in ('g++', 'clang++') for f in FLAGS]
    # mono presets and random share binaries: build serially per binary by running presets first.
    rows = []
    for group in (['chorus', 'mono presets', 'sf'], ['mono random']):
        with ThreadPoolExecutor(4) as ex:
            for r in ex.map(job, [i for i in items if i[0] in group]):
                rows += r
    with open(f'{W}/kernels.tsv', 'w') as f:
        f.write('patch\tkernel\tcxx\tflags\tsamples\tdiffer\tfirst\tfirst_size\tmax\trms\tpeak_signal\n')
        for r in sorted(rows):
            f.write('\t'.join(map(str, r)) + '\n')

if __name__ == '__main__':
    main()
