#!/usr/bin/env bash
# apply.sh <cell>|base — put one spike cell's files over the engine tree, or take them off.
#
# A cell is spike/single-source-shaders/overlays/<cell>/, a tree of files relative to the
# repository root. Applying a cell first removes whatever cell was applied before, so the
# tree always holds the base plus at most one cell. Stage the result next to the executable
# with `fleet-build --target IRPerfGrid` (the shader directory is copied at build time).
set -euo pipefail
ROOT="$(git rev-parse --show-toplevel)"
SPIKE="$ROOT/spike/single-source-shaders"
STATE="$SPIKE/.applied"
CELL="${1:?usage: apply.sh <cell>|base}"

if [[ -f "$STATE" ]]; then
    while IFS= read -r path; do
        [[ -z "$path" ]] && continue
        if git -C "$ROOT" cat-file -e "HEAD:$path" 2>/dev/null; then
            git -C "$ROOT" checkout HEAD -- "$path"
        else
            rm -f "$ROOT/$path"
        fi
    done < <(tail -n +2 "$STATE")
    rm -f "$STATE"
fi

if [[ "$CELL" == "base" ]]; then
    echo "apply.sh: tree is the base"
    exit 0
fi

OVERLAY="$SPIKE/overlays/$CELL"
[[ -d "$OVERLAY" ]] || { echo "apply.sh: no overlay $OVERLAY" >&2; exit 2; }
echo "$CELL" > "$STATE"
(cd "$OVERLAY" && find . -type f | sed 's#^\./##' | sort) | while IFS= read -r path; do
    mkdir -p "$ROOT/$(dirname "$path")"
    cp "$OVERLAY/$path" "$ROOT/$path"
    echo "$path" >> "$STATE"
done
echo "apply.sh: applied $CELL ($(($(wc -l < "$STATE") - 1)) file(s))"
