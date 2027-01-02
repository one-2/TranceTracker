#!/bin/sh
# Build ad_render for base and each patch in three flag sets. Repo root; after kernels.sh.
# gcc: the desktop build. clang: desktop clang. arm: the phone's flags on a CPU with multiply-add (not ARM).
set -e
R=$(pwd); D=$R/docs/perf/audio-diff; W=$R/agent-out/ad; mkdir -p "$W/bin"
for cfg in ${1:-gcc clang arm}; do
    case $cfg in
        gcc)   cc=gcc;   cxx=g++;     f="" ;;
        clang) cc=clang; cxx=clang++; f="" ;;
        arm)   cc=clang; cxx=clang++; f="-march=haswell" ;;
    esac
    live=$W/live/$cfg; rm -rf "$live" "$W/build/$cfg"; mkdir -p "$live"
    cp -r "$W/src/base/native" "$live/native"; mkdir -p "$live/tools"; cp -r "$R/tools/tests" "$R/tools/bench" "$live/tools/"
    python3 "$D/instrument.py" "$live/native"
    # arm: the engine target gets its aarch64 -ffast-math, and only it, as on the phone.
    [ $cfg != arm ] || sed -i 's/if (CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64|arm")/if (TRUE)/' "$live/native/CMakeLists.txt"
    cp -r "$live/native" "$live/instrumented"
    cmake -S "$D" -B "$W/build/$cfg" -DCMAKE_BUILD_TYPE=Release -DPT_NATIVE_DIR="$live/native" \
        -DCMAKE_C_COMPILER=$cc -DCMAKE_CXX_COMPILER=$cxx -DCMAKE_C_FLAGS="$f" -DCMAKE_CXX_FLAGS="$f" >/dev/null
    for v in base p95 p97 p101 p107; do
        [ $v = base ] || files=$(sed -n 's,^+++ b/native/\([^\t ]*\).*,\1,p' "$D/patches/$v.patch")
        [ $v = base ] || patch -s -d "$live" -p1 < "$D/patches/$v.patch"
        cmake --build "$W/build/$cfg" -j 4 --target ad_render ad_bench >"$W/build/$cfg.log" 2>&1 || { tail -30 "$W/build/$cfg.log"; exit 1; }
        cp "$W/build/$cfg/ad_render" "$W/bin/$cfg-$v"; cp "$W/build/$cfg/ad_bench" "$W/bin/bench-$cfg-$v"
        [ $v = base ] || for x in $files; do cp "$live/instrumented/$x" "$live/native/$x"; done
        echo "$cfg $v built"
    done
done
