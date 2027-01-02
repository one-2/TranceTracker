#!/usr/bin/env python3
"""Which part of -ffast-math makes the bytes differ: switch one part off at a time (before vs after).
Run from the repo root after kernels.py. Writes agent-out/ad/attribute.tsv."""
import os
import kernels as k

F = ['-march=haswell', '-ffast-math']
OFF = {
    'nothing': [],
    'contract': ['-ffp-contract=off'],
    'associative-math': ['-fno-associative-math'],
    'reciprocal-math': ['-fno-reciprocal-math'],
    'signed-zeros (keep them)': ['-fsigned-zeros'],
    'finite-math-only': ['-fno-finite-math-only'],
    'vectorizers': ['-fno-tree-vectorize', '-fno-tree-slp-vectorize'],
    'associative + contract': ['-fno-associative-math', '-ffp-contract=off'],
}
rows = []
for patch, kernel, args in (('p95', 'chorus', []), ('p107', 'sf', k.KERNELS['sf'][2][0])):
    for cxx in ('g++', 'clang++'):
        for name, off in OFF.items():
            flags = F + off
            if cxx == 'clang++' and name == 'vectorizers': flags = F + ['-fno-vectorize', '-fno-slp-vectorize']
            tag = 'at ' + name
            a = k.run(k.build(kernel, 'base', cxx, flags, tag), args)
            b = k.run(k.build(kernel, patch, cxx, flags, tag), args)
            r = k.compare(a, b)
            rows.append((patch, cxx, name, r[1], r[4]))
            print(*rows[-1], flush=True)
with open(f'{k.W}/attribute.tsv', 'w') as f:
    f.write('patch\tcxx\tswitched_off\tdiffer\tmax\n')
    for r in rows: f.write('\t'.join(map(str, r)) + '\n')
