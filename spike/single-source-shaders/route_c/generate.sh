#!/usr/bin/env bash
# generate.sh [--check] — regenerate the Metal file of every route (c) cell from that cell's
# GLSL (the base tree at HEAD plus the cell's GLSL edits) with the flags each program needs.
# --check writes nothing and reports whether the committed overlays are what the generator
# produces. The generator binary is $GLSL2MSL (default /tmp/w5472/route_c_build/glsl2msl).
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SPIKE="$(dirname "$HERE")"
G="${GLSL2MSL:-/tmp/w5472/route_c_build/glsl2msl}"
CHECK=0
[[ "${1:-}" == "--check" ]] && CHECK=1
export SPIKE_TREE_ROOT="${SPIKE_GEN_TREE_ROOT:-/tmp/w5472/gentree}"
STATUS=0

emit() {   # <cell> <metal file> <generated text file>
    local dest="$SPIKE/overlays/$1/engine/render/src/shaders/metal/$2"
    if [[ $CHECK -eq 1 ]]; then
        if cmp -s "$3" "$dest"; then echo "$1/$2: identical"; else echo "$1/$2: DIFFERS"; STATUS=1; fi
    else
        cp "$3" "$dest"
        echo "$1/$2: written"
    fi
}

compute() {   # <cell> <program> [generator flags]
    local cell="$1" program="$2"
    shift 2
    local shaders out
    shaders="$("$SPIKE/tree.sh" "$cell")"
    out="$(mktemp)"
    "$G" --stage comp --in "$shaders/$program.glsl" --entry "$program" --out "$out" "$@" > /dev/null
    emit "$cell" "$program.metal" "$out"
    rm -f "$out"
}

raster() {   # <cell> [vertex-only generator flags]
    local cell="$1"
    shift
    local shaders vert frag out
    shaders="$("$SPIKE/tree.sh" "$cell")"
    vert="$(mktemp)"; frag="$(mktemp)"; out="$(mktemp)"
    "$G" --stage vert --in "$shaders/v_framebuffer_to_screen.glsl" --entry v_framebuffer_to_screen \
        --out "$vert" --flip-y --sampler 0=nearest,clamp --sampler 1=nearest,clamp "$@" > /dev/null
    "$G" --stage frag --in "$shaders/f_framebuffer_to_screen.glsl" --entry f_framebuffer_to_screen \
        --out "$frag" --sampler 0=nearest,clamp > /dev/null
    cat "$vert" "$frag" > "$out"
    emit "$cell" framebuffer_to_screen.metal "$out"
    rm -f "$vert" "$frag" "$out"
}

compute c-compact c_per_axis_cell_compact
compute c-stage1 c_voxel_to_trixel_stage_1 --define IR_TARGET_METAL --atomic 1=16
compute c-overflow c_light_overflow_faces --define IR_TARGET_METAL \
    --image 4=10 --image 5=11 --image 6=12 --sampler 3=nearest,clamp --sampler 5=linear,clamp
raster c-raster-unmodified
raster c-raster --define IR_TARGET_METAL
exit $STATUS
