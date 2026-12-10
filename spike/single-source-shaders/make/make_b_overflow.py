#!/usr/bin/env python3
"""Build the route (b) overlay for c_light_overflow_faces from the tree at HEAD.

GLSL side: the kernel file splits into a wrapper (version, local size) and a shared body; the
resource declarations of the body and of the includes that declare one are fenced with
`#ifndef IR_METAL_CONTEXT`; EDITS holds every other change to GLSL text.

Metal side: the entry file is written by hand (b_overflow_entry.metal.in). The uniform-block
structs are copied from today's Metal twins, and the context members that carry each block's
bare field names are generated from the GLSL block, paired with the Metal struct by position.
"""
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = subprocess.check_output(["git", "rev-parse", "--show-toplevel"], text=True).strip()
S = "engine/render/src/shaders/"
OUT = os.path.join(ROOT, "spike/single-source-shaders/overlays/b-overflow", S)
os.makedirs(OUT + "metal", exist_ok=True)
sys.path.insert(0, HERE)
from make_b_stage1 import GLSL_TYPES, fence_resources  # noqa: E402


def head(path):
    return subprocess.check_output(["git", "-C", ROOT, "show", "HEAD:" + S + path], text=True)


def overlay_or_head(cell, path):
    p = os.path.join(ROOT, "spike/single-source-shaders/overlays", cell, S, path)
    return open(p).read() if os.path.exists(p) else head(path)


def glsl_block_fields(text, block):
    body = text[text.index("uniform " + block + " {") :]
    body = body[: body.index("};")]
    body = re.sub(r"//[^\n]*", "", body)
    return re.findall(r"^\s*(?:uniform\s+)?(\w+)\s+(\w+)(\[\w+\])?;", body, flags=re.M)


def metal_struct(text, name):
    start = text.index("struct " + name + " {")
    end = text.index("};", start) + 2
    return text[start:end]


def metal_fields(struct_text):
    body = re.sub(r"//[^\n]*", "", struct_text)
    return re.findall(r"^\s*(\w+)\s+(\w+)(\[\w+\])?;", body, flags=re.M)


def paired_members(glsl_fields, metal_fields_, instance, only_named=False):
    members, inits = [], []
    if only_named:
        by_name = {n: (t, a) for t, n, a in metal_fields_}
        pairs = [((t, n, a), (by_name[n][0], n, by_name[n][1])) for t, n, a in glsl_fields if not n.startswith("_")]
    else:
        if len(glsl_fields) != len(metal_fields_):
            sys.exit(f"{instance}: {len(glsl_fields)} GLSL fields against {len(metal_fields_)} Metal fields")
        pairs = list(zip(glsl_fields, metal_fields_))
    for (gt, gn, ga), (mt, mn, ma) in pairs:
        if GLSL_TYPES.get(gt, gt) != mt:
            sys.exit(f"{instance}.{gn}: GLSL {gt} against Metal {mt} {mn}")
        members.append(f"    constant {mt} {'*' if ga else '&'}{gn};")
        inits.append(f"        {instance}.{mn}")
    return "\n".join(members), ",\n".join(inits)


kernel = head("c_light_overflow_faces.glsl")
split_at = kernel.index('#include "ir_iso_common.glsl"')
wrapper = kernel[:split_at] + '#include "c_light_overflow_faces_body.glsl"\n'
body = kernel[split_at:]

files = {
    "c_light_overflow_faces_body.glsl": body,
    "ir_sun_shadow_sample.glsl": overlay_or_head("c-overflow", "ir_sun_shadow_sample.glsl"),
    "ir_sun_face_query_layout.glsl": overlay_or_head("c-overflow", "ir_sun_face_query_layout.glsl"),
    "ir_sun_face_index.glsl": overlay_or_head("c-overflow", "ir_sun_face_index.glsl"),
    "ir_world_lighting.glsl": head("ir_world_lighting.glsl"),
    "ir_surface_light_volume.glsl": head("ir_surface_light_volume.glsl"),
    "ir_lighting_frame_data.glsl": head("ir_lighting_frame_data.glsl"),
}
import b_overflow_edits  # noqa: E402

for name in b_overflow_edits.EXTRA_FILES:
    files[name] = head(name)
for name, text in files.items():
    text = fence_resources(text)
    for old, new in b_overflow_edits.EDITS.get(name, []):
        if old not in text:
            sys.exit(f"edit anchor not found in {name}: {old[:70]!r}")
        text = text.replace(old, new)
    open(OUT + name, "w").write(text)
open(OUT + "c_light_overflow_faces.glsl", "w").write(wrapper)

sun_metal = head("metal/ir_sun_shadow_sample.metal")
world_metal = head("metal/ir_world_lighting.metal")
iso_metal = head("metal/ir_iso_common.metal")
structs = {
    "FrameDataSun": metal_struct(sun_metal, "FrameDataSun"),
    "GPULightSource": metal_struct(world_metal, "GPULightSource"),
    "FrameDataLightingToTrixel": metal_struct(world_metal, "FrameDataLightingToTrixel"),
    "LightVolumeParams": metal_struct(world_metal, "LightVolumeParams"),
}

entry = open(os.path.join(HERE, "b_overflow_entry.metal.in")).read()
entry = entry.replace("@STRUCTS@", "\n\n".join(structs.values()))
for tag, block, source, struct_text, instance, named in (
    ("SUN", "FrameDataSun", files["ir_sun_shadow_sample.glsl"], structs["FrameDataSun"], "sunFrameData", False),
    ("LIGHTING", "FrameDataLightingToTrixel", files["ir_lighting_frame_data.glsl"],
     structs["FrameDataLightingToTrixel"], "frameData", False),
    ("VOXEL", "FrameDataVoxelToTrixel", body, metal_struct(iso_metal, "FrameDataVoxelToTrixel"),
     "voxelFrameData", True),
    ("VOLUME", "LightVolumeParams", body, structs["LightVolumeParams"], "lightVolumeParams", False),
):
    members, inits = paired_members(glsl_block_fields(source, block), metal_fields(struct_text), instance, named)
    entry = entry.replace(f"@{tag}_MEMBERS@", members).replace(f"@{tag}_INIT@", inits)
open(OUT + "metal/c_light_overflow_faces.metal", "w").write(entry)
print("b-overflow written")
