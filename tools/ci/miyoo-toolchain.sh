#!/bin/bash
# Fetch the Miyoo toolchain into build-miyoo.sh's cache, check its pinned SHA-256, unpack it.
set -euo pipefail

SRC=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
CACHE=${MIYOO_CACHE:-$HOME/.cache/pockettracker-miyoo}
TAG=v0.0.3
URL="https://github.com/shauninman/miyoomini-toolchain-buildroot/releases/download/$TAG/miyoomini-toolchain.tar.xz"
FILE=$CACHE/dl/miyoomini-toolchain.tar.xz

. "$SRC/tools/ci/pins.env"

mkdir -p "$CACHE/dl" "$CACHE/tc"
[ -f "$FILE" ] || { curl -fsSL --retry 3 -o "$FILE.part" "$URL" && mv "$FILE.part" "$FILE"; }
GOT=$(sha256sum "$FILE" | cut -d' ' -f1)
echo "miyoomini-toolchain $TAG sha256: $GOT"
if [ -z "${MIYOO_TOOLCHAIN_SHA256:-}" ]; then
    echo "::warning::Miyoo toolchain not pinned yet and not verified against a publisher checksum. Set MIYOO_TOOLCHAIN_SHA256=$GOT in tools/ci/pins.env."
elif [ "$GOT" != "$MIYOO_TOOLCHAIN_SHA256" ]; then
    rm -f "$FILE"
    echo "FAIL: SHA-256 mismatch, expected $MIYOO_TOOLCHAIN_SHA256"
    exit 1
else
    echo "matches the pin (not verified against a publisher checksum)"
fi
if [ ! -d "$CACHE/miyoomini-toolchain" ]; then
    tar -xf "$FILE" -C "$CACHE/tc"
    mv "$CACHE/tc/miyoomini-toolchain" "$CACHE/miyoomini-toolchain"
fi
