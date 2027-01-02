#!/usr/bin/env bash
# The "same" check (docs/SPLIT-TABLETOP.md): does this tree make the same audio and the same pixels,
# byte for byte, as its parent commit? For a change that only moves code.
#
#   tools/ci/same_check.sh [parent commit]      (default HEAD^; JOBS=4)
#
# Both sides run this tree's tools/ (the test programs) on their own native/, shell/ and sounds, on one
# machine with one compiler. Everything goes under build/same/.
#   audio:  the fixtures, the demo song, TABLETOP's starter song and a full TABLETOP song
#   pixels: the screens of screen_test, tabletop_test and manual_test
set -euo pipefail
cd "$(dirname "$0")/../.."
root=$PWD
parent=${1:-HEAD^}
jobs=${JOBS:-4}
work=$root/build/same
rm -rf "$work/src" "$work/out" "$work/tmp"
mkdir -p "$work/src" "$work/out/songs" "$work/tmp"
# The tests name folders in the temporary directory on screen: both sides get the same one.
export TMPDIR=$work/tmp

git rev-parse --verify --quiet "$parent^{commit}" >/dev/null || { echo "no commit $parent"; exit 2; }
git archive "$parent" | tar -x -C "$work/src"
rm -rf "$work/src/tools"
cp -a tools "$work/src/tools"

build() {   # build <side> <source tree>
    local log=$work/$1.log
    echo "building $1 (log: $log)"
    {
        cmake -S "$2/tools/tests" -B "$work/$1/tests" -DCMAKE_BUILD_TYPE=Release
        cmake --build "$work/$1/tests" -j "$jobs" --target render_ptp screen_test tabletop_test manual_test
        cmake -S "$2/tools/bench" -B "$work/$1/bench" -DCMAKE_BUILD_TYPE=Release
        cmake --build "$work/$1/bench" -j "$jobs" --target pt-tabletop-load
    } >"$log" 2>&1 || { tail -40 "$log"; exit 1; }
}
build parent "$work/src"
build head "$root"

# ─── pixels ──────────────────────────────────────────────────────────────────────────────────────
# ⚠️ The test programs find the sounds and the skins in the tree they were built from.
shots() {   # shots <side> <source tree>
    local bin=$work/$1/tests out=$work/out/$1
    mkdir -p "$out/screen" "$out/tabletop" "$out/manual" "$work/run"
    echo "screens: $1"
    (
        cd "$work/run"
        "$bin/screen_test" --shots "$out/screen"
        "$bin/tabletop_test" --shots "$out/tabletop" "$root/sounds"
        "$bin/manual_test" "$root/sounds" "$out/manual"
    ) >>"$work/$1.log" 2>&1 || { tail -40 "$work/$1.log"; exit 1; }
    rm -rf "$work/run"
}
shots parent "$work/src"
shots head "$root"

# The two TABLETOP songs, made once, by the parent: both sides render the same file.
mv "$work/out/parent/manual/starter.ptp" "$work/out/songs/tabletop-starter.ptp"
rm "$work/out/head/manual/starter.ptp"
"$work/parent/bench/pt-tabletop-load" "$root/sounds" --seconds 1 --save "$work/out/songs/tabletop-full.ptp" >/dev/null

status=0
count=0
for set in screen tabletop manual; do
    a=$work/out/parent/$set b=$work/out/head/$set
    n=$(find "$a" -name '*.ppm' | wc -l)
    [ "$n" -gt 0 ] || { echo "no $set screens"; exit 1; }
    count=$((count + n))
    diff -rq "$a" "$b" >>"$work/out/differ.txt" || status=1
done
echo "pixels: $count screens compared"

# ─── audio ───────────────────────────────────────────────────────────────────────────────────────
count=0
for song in tools/tests/fixtures/*.ptp shell/web/demo.ptp "$work"/out/songs/*.ptp; do
    name=$(basename "$song" .ptp)
    for mode in 0 1 2 9 10; do   # the mix, tracks 1 and 2, the REV and DEL returns
        for side in parent head; do
            "$work/$side/tests/render_ptp" "$song" "$work/out/$side/$name-$mode.wav" "$mode" "$root/sounds" \
                >>"$work/$side.log" 2>&1 || { echo "$side: render of $name, mode $mode, failed"; exit 1; }
        done
        # Two silent files compare equal and prove nothing. A stem may be silent: an empty track, a return.
        if [ "$mode" -eq 0 ] && [ "$(tail -c +45 "$work/out/head/$name-$mode.wav" | tr -d '\0' | head -c 1 | wc -c)" -eq 0 ]; then
            echo "$name, mode $mode: silent"; status=1
        fi
        if cmp "$work/out/parent/$name-$mode.wav" "$work/out/head/$name-$mode.wav" >>"$work/out/differ.txt"; then
            rm "$work/out/parent/$name-$mode.wav" "$work/out/head/$name-$mode.wav"
        else
            status=1
        fi
        count=$((count + 1))
    done
done
echo "audio: $count renders compared"

if [ "$status" -ne 0 ]; then
    head -40 "$work/out/differ.txt"
    echo "FAILED against $parent: different or silent (see $work/out/)"
    exit 1
fi
rm -rf "$work/out" "$work/tmp" "$work/src"
echo "SAME as $(git rev-parse --short "$parent")"
