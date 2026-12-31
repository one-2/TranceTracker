#!/bin/bash
# Build pt-bench as a static Android binary.  Usage: ndk-bench.sh <abi> <build dir> [target [cmake option...]]
set -euo pipefail

SRC=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
ABI=$1
BUILD=$2
TARGET=${3:-pt-bench}
shift $(($# < 3 ? $# : 3))
NDK=$ANDROID_HOME/ndk/27.0.12077973
CMAKE=$ANDROID_HOME/cmake/3.22.1/bin

"$CMAKE/cmake" -S "$SRC/tools/bench" -B "$BUILD" -G Ninja -DCMAKE_MAKE_PROGRAM="$CMAKE/ninja" \
    -DCMAKE_TOOLCHAIN_FILE="$NDK/build/cmake/android.toolchain.cmake" \
    -DANDROID_ABI="$ABI" -DANDROID_PLATFORM=android-26 -DANDROID_STL=c++_static \
    -DCMAKE_BUILD_TYPE=Release -DPT_BENCH_STATIC=ON "$@"
"$CMAKE/cmake" --build "$BUILD" --target "$TARGET"
file "$BUILD/$TARGET"
