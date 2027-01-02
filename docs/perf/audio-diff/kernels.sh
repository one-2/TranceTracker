#!/bin/sh
# Build and run the kernel harnesses, before and after each patch, for each compiler and flag set.
# Usage (repo root): sh docs/perf/audio-diff/kernels.sh [extra-flag-sets...]
set -e
R=$(pwd); D=$R/docs/perf/audio-diff; W=$R/agent-out/ad; mkdir -p "$W/k"
for v in base p95 p97 p101 p107; do
    rm -rf "$W/src/$v"; mkdir -p "$W/src/$v"
    tar -C "$R" -cf - --exclude=native/vendor/SDL2 native | tar -C "$W/src/$v" -xf -
    [ $v = base ] || patch -s -d "$W/src/$v" -p1 < "$D/patches/$v.patch"
done
