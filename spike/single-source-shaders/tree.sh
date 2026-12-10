#!/usr/bin/env bash
# tree.sh <cell>|base — materialize the base shader tree at HEAD plus one cell's overlay in a
# scratch directory and print the path of its shaders/ directory. The generator and the probe
# read from it, so neither touches the working tree or the build directory.
set -euo pipefail
ROOT="$(git rev-parse --show-toplevel)"
CELL="${1:?usage: tree.sh <cell>|base}"
TREE="${SPIKE_TREE_ROOT:-/tmp/w5472/tree}/$CELL"
mkdir -p "$TREE"
git -C "$ROOT" archive HEAD engine/render/src/shaders | tar -x -C "$TREE"
if [[ "$CELL" != "base" ]]; then
    cp -R "$ROOT/spike/single-source-shaders/overlays/$CELL/." "$TREE/"
fi
echo "$TREE/engine/render/src/shaders"
