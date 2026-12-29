#!/bin/sh
# Puts trance-radio, at the commit in radio.pin, into <dir>, with this tree as its engine.
#   sh shell/web/stream/fetch-radio.sh <dir>
set -eu
here=$(cd "$(dirname "$0")" && pwd)
tree=$(cd "$here/../../.." && pwd)
dir=$1
pin=$(cat "$here/radio.pin")
[ -d "$dir/.git" ] || git init -q "$dir"
git -C "$dir" fetch -q --depth 1 https://github.com/one-2/trance-radio.git "$pin"
git -C "$dir" checkout -q --detach "$pin"
test "$(git -C "$dir" rev-parse HEAD)" = "$pin"
# trance-radio's CMake reads engine/native. Its own engine.pin is not used: the page shows this tree.
ln -sfn "$tree" "$dir/engine"
echo "$dir is at $pin"
