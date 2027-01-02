#!/bin/sh
# Everything the report states, from nothing. Repo root, x86-64 with AVX2 and FMA, gcc, clang, numpy,
# scipy, matplotlib. About 20 GB under agent-out/ad. At most 4 build jobs.
set -e
D=docs/perf/audio-diff
sh $D/kernels.sh
python3 $D/kernels.py
python3 $D/attribute.py
python3 $D/sensitivity.py
mkdir -p agent-out/ad/tools
g++ -O2 $D/kernels/tanerr.cpp -o agent-out/ad/tools/tanerr && agent-out/ad/tools/tanerr
clang --target=aarch64-linux-gnu -O3 -S -o agent-out/ad/tools/fir_aarch64.s $D/kernels/fir_asm.c
sh $D/engine.sh
python3 $D/material.py
python3 $D/render.py
python3 $D/loads.py
python3 $D/strip.py
python3 $D/eqnoise.py
python3 $D/taps.py
python3 $D/analyze.py
