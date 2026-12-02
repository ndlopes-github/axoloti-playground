#!/usr/bin/env bash
# make_dexed_banks.sh: builds the dexed patch's four cartridges (e-pianos,
# Rhodes, Prophets, FM basses; 32 voices each) from the CC0
# Yamaha-DX7-patch-library at a pinned commit. The method is in
# tests/make_dexed_banks.cpp.
#   tools/make_dexed_banks.sh [library dir]      (make dexed_banks)
# Without a library dir, it fetches the library (git, about 10 MB) into a
# temporary directory. Writes objects/dexed_syx/*.syx, objects/dexed_syx/
# index.txt and docs/dexed_banks.tex.
set -euo pipefail
export LC_ALL=C

REPO=https://github.com/visualizersdotnl/Yamaha-DX7-patch-library.git
COMMIT=6b17188f645b0a23950a8bbaba3c9b04bda817dc

lib=${1:-}
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
if [ -z "$lib" ]; then
    git clone -q --filter=blob:none "$REPO" "$work/lib"
    git -C "$work/lib" checkout -q "$COMMIT"
    lib="$work/lib"
elif [ -d "$lib/.git" ] && [ "$(git -C "$lib" rev-parse HEAD)" != "$COMMIT" ]; then
    echo "warning: $lib is not at $COMMIT" >&2
fi

mkdir -p objects/dexed_syx
${CXX:-g++} -std=c++11 -O2 -Wall -Wextra -o "$work/make_dexed_banks" tests/make_dexed_banks.cpp
"$work/make_dexed_banks" "$lib" objects/dexed_syx docs/dexed_banks.tex
