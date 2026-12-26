#!/bin/bash
#
# Replaces third_party/sims with the simulator of another commit of
# https://github.com/rcornwell/sims, with BMMainframe's changes
# (src/patches/sims) made to it:
#
#   tools/update_sims.sh COMMIT
#
set -eu
COMMIT=${1:?Usage: tools/update_sims.sh COMMIT}
ROOT=$(cd "$(dirname "$0")/.." && pwd)
SIMS=$ROOT/third_party/sims
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT

git -C "$TMP" init -q
git -C "$TMP" fetch -q --depth 1 https://github.com/rcornwell/sims "$COMMIT"
git -C "$TMP" checkout -q FETCH_HEAD
for p in "$ROOT"/src/patches/sims/*.diff; do
    echo "  $(basename "$p")"
    patch -s -d "$TMP" -p1 < "$p"
done
# The files that are here now: a new one has to be added by hand (and to
# src/port/sims.mk).
(cd "$SIMS" && find . -name '*.[ch]') | while read -r f; do
    cp "$TMP/$f" "$SIMS/$f"
done
git -C "$TMP" rev-parse --short=7 HEAD > "$SIMS/COMMIT"
echo "third_party/sims is now $(cat "$SIMS/COMMIT")"
