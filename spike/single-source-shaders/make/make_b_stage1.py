#!/usr/bin/env python3
"""Build the route (b) overlay for c_voxel_to_trixel_stage_1 from the tree at HEAD.

GLSL side: every resource declaration of the shared body and of ir_voxel_face_select.glsl is
fenced with `#ifndef IR_METAL_CONTEXT`, so OpenGL still sees it and Metal does not. Nothing
else in the GLSL text changes unless EDITS below says so.

Metal side: the entry file is written by hand (the string at the bottom); the members that
carry the bare names of the two uniform blocks are generated from the GLSL block text so the
two cannot disagree.
"""
import os
import re
import subprocess
import sys

ROOT = subprocess.check_output(["git", "rev-parse", "--show-toplevel"], text=True).strip()
S = "engine/render/src/shaders/"
OUT = os.path.join(ROOT, "spike/single-source-shaders/overlays/b-stage1", S)
os.makedirs(OUT + "metal", exist_ok=True)


def head(path):
    return subprocess.check_output(["git", "-C", ROOT, "show", "HEAD:" + S + path], text=True)


def fence_resources(text):
    """Wrap each top-level `layout(...) ... ;` declaration in #ifndef IR_METAL_CONTEXT."""
    out, i, lines = [], 0, text.split("\n")
    while i < len(lines):
        if lines[i].startswith("layout("):
            j = i
            depth = 0
            while True:
                depth += lines[j].count("{") - lines[j].count("}")
                if depth == 0 and lines[j].rstrip().endswith(";"):
                    break
                j += 1
            out.append("#ifndef IR_METAL_CONTEXT")
            out.extend(lines[i : j + 1])
            out.append("#endif")
            i = j + 1
        else:
            out.append(lines[i])
            i += 1
    return "\n".join(out)


GLSL_TYPES = {
    "vec2": "float2", "vec3": "float3", "vec4": "float4",
    "ivec2": "int2", "ivec3": "int3", "ivec4": "int4",
    "uvec2": "uint2", "uvec3": "uint3", "uvec4": "uint4",
    "float": "float", "int": "int", "uint": "uint", "mat4": "float4x4",
}


def block_fields(text, block):
    body = text[text.index(block + " {") :]
    body = body[: body.index("};")]
    body = re.sub(r"//[^\n]*", "", body)
    return re.findall(r"^\s*(?:uniform\s+)?(\w+)\s+(\w+)(\[\w+\])?;", body, flags=re.M)


def members(fields, space):
    rows = []
    for type_, name, array in fields:
        if array:
            rows.append(f"    {space} {GLSL_TYPES[type_]} *{name};")
        else:
            rows.append(f"    {space} {GLSL_TYPES[type_]} &{name};")
    return "\n".join(rows)


def initializers(fields, instance):
    return ",\n".join(f"        {instance}.{name}" for _, name, _ in fields)


body = head("c_voxel_to_trixel_stage_1_body.glsl")
select = head("ir_voxel_face_select.glsl")

EDITS = {
    "c_voxel_to_trixel_stage_1_body.glsl": [],
    "ir_voxel_face_select.glsl": [
        # The face-select fragment pulls in ir_iso_common itself; under Metal that include is
        # the hand-written twin, included by the entry file before the context struct.
        ('#include "ir_iso_common.glsl"\n',
         '#ifndef IR_METAL_CONTEXT\n#include "ir_iso_common.glsl"\n#endif\n'),
    ],
}
if os.path.exists(os.path.join(os.path.dirname(__file__), "b_stage1_edits.py")):
    sys.path.insert(0, os.path.dirname(__file__))
    import b_stage1_edits
    for name, edits in b_stage1_edits.EDITS.items():
        EDITS[name].extend(edits)

for name, text in (("c_voxel_to_trixel_stage_1_body.glsl", body), ("ir_voxel_face_select.glsl", select)):
    text = fence_resources(text)
    for old, new in EDITS[name]:
        if old not in text:
            sys.exit(f"edit anchor not found in {name}: {old[:60]!r}")
        text = text.replace(old, new)
    open(OUT + name, "w").write(text)

frame_fields = block_fields(body, "uniform FrameDataVoxelToTrixel")
fog_fields = block_fields(select, "uniform FogObserverData")

entry = open(os.path.join(os.path.dirname(__file__), "b_stage1_entry.metal.in")).read()
entry = entry.replace("@FRAME_MEMBERS@", members(frame_fields, "constant"))
entry = entry.replace("@FRAME_INIT@", initializers(frame_fields, "frameData"))
entry = entry.replace("@FOG_MEMBERS@", members(fog_fields, "constant"))
entry = entry.replace("@FOG_INIT@", initializers(fog_fields, "fogObservers"))
entry = entry.replace("@FOG_STRUCT@", "\n".join(
    f"    {GLSL_TYPES[t]} {n}{a};" for t, n, a in fog_fields))
open(OUT + "metal/c_voxel_to_trixel_stage_1.metal", "w").write(entry)
print(f"b-stage1: {len(frame_fields)} frame fields, {len(fog_fields)} fog fields")
