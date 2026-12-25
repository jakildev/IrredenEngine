"""Scratch-only probes of the Metal lighting body. Never applied to the repository.

usage: patch.py <pristine.metal> <out.metal> <mode> [shape]
  none        the pristine text
  field       under residual yaw on the main canvas, every texel is lit with the central-difference
              gradient of the engine's own evaluateSDF for the fixture's type and parameters
  owned       the same normal, only inside the shape-receiver variant and only where
              shapeSampleIsOwned is true
  ownedconst  one fixed normal on every owned shape texel under residual yaw (a reach count)
The fixtures sit at the world origin with identity rotation, so world position is local position.
"""
import sys

src, out, mode = sys.argv[1:4]
shape = sys.argv[4] if len(sys.argv) > 4 else None
text = open(src).read()
if mode == "none":
    open(out, "w").write(text)
    sys.exit(0)

anchor = "#if IR_SHAPE_RECEIVER\n    worldNormal = receiverFaceNormal("
assert text.count(anchor) == 1, text.count(anchor)

# The eight cases[] rows of creations/demos/shape_debug/main.cpp, box excluded.
fixtures = {
    "sphere": ("SHAPE_SPHERE", "4.0f, 4.0f, 4.0f, 0.0f"),
    "cylinder": ("SHAPE_CYLINDER", "3.0f, 3.0f, 7.0f, 0.0f"),
    "ellipsoid": ("SHAPE_ELLIPSOID", "8.0f, 6.0f, 4.0f, 0.0f"),
    "cone": ("SHAPE_CONE", "4.0f, 4.0f, 8.0f, 0.0f"),
    "torus": ("SHAPE_TORUS", "4.0f, 2.0f, 0.0f, 0.0f"),
    "wedge": ("SHAPE_WEDGE", "7.0f, 7.0f, 7.0f, 0.0f"),
    "curved_panel": ("SHAPE_CURVED_PANEL", "8.0f, 8.0f, 2.0f, 0.5f"),
}

GATE = ("!sourceMode && !detachedCanvas && voxelFrameData.perAxisRoute == 0 &&\n"
        "        voxelFrameData.residualYaw != 0.0f")
OWNED = (" &&\n        shapeSampleIsOwned(pixel, size.x, frameData.shapeReceiverOptions.x, "
         "receiverOwners, receiverTiles)")
GRADIENT = """        const float3 probeP = trixelCanvasPixelToWorld3DSmoothYaw(
            pixel, rawDepth, voxelFrameData.trixelCanvasOffsetZ1, voxelFrameData.frameCanvasOffset,
            voxelFrameData.voxelRenderOptions, voxelFrameData.visualYaw);
        const float e = 0.03f;
        const float3 g = float3(
            probeField(probeP + float3(e, 0, 0)) - probeField(probeP - float3(e, 0, 0)),
            probeField(probeP + float3(0, e, 0)) - probeField(probeP - float3(0, e, 0)),
            probeField(probeP + float3(0, 0, e)) - probeField(probeP - float3(0, 0, e)));
        if (dot(g, g) > 1.0e-12f) worldNormal = normalize(g);
"""

if mode == "ownedconst":
    block = ("#if IR_SHAPE_RECEIVER\n    if (" + GATE + OWNED + ") {\n"
             "        worldNormal = normalize(float3(0.3f, -0.5f, -0.8f));\n    }\n#endif\n")
    open(out, "w").write(text.replace(anchor, block + anchor))
    sys.exit(0)

kind, params = fixtures[shape]
inc = '#include "ir_surface_material.metal"\n'
assert text.count(inc) == 1
text = text.replace(inc, inc + (
    "static inline float probeField(metal::float3 q) {\n"
    f"    return evaluateSDF(q, {kind}, metal::float4({params}));\n"
    "}\n"))
if mode == "field":
    block = "    if (" + GATE + ") {\n" + GRADIENT + "    }\n"
elif mode == "owned":
    block = "#if IR_SHAPE_RECEIVER\n    if (" + GATE + OWNED + ") {\n" + GRADIENT + "    }\n#endif\n"
else:
    raise SystemExit(f"unknown mode {mode}")
open(out, "w").write(text.replace(anchor, block + anchor))
