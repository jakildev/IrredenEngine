"""GLSL text edits route (b) needed for c_voxel_to_trixel_stage_1, beyond fencing the resource
declarations. Each entry is (old, new) applied to the fenced text."""
EDITS = {
    "c_voxel_to_trixel_stage_1_body.glsl": [
        # The element type of a storage block belongs with the block: Metal declares it once,
        # outside the context struct, so the entry declaration can name it.
        ("struct Voxel {\n    uint colorPacked;\n    uint materialFlagBone;\n    uint reserved;\n};\n",
         "#ifndef IR_METAL_CONTEXT\nstruct Voxel {\n    uint colorPacked;\n    uint materialFlagBone;\n    uint reserved;\n};\n#endif\n"),
    ],
    "ir_voxel_face_select.glsl": [
        # An `out` parameter has no spelling both compilers accept.
        ("    out int encodedDistance\n", "    IR_OUT(int) encodedDistance\n"),
        ('#ifndef IR_METAL_CONTEXT\n#include "ir_iso_common.glsl"\n#endif\n',
         '#ifndef IR_METAL_CONTEXT\n#include "ir_iso_common.glsl"\n#define IR_OUT(T) out T\n#define IR_INOUT(T) inout T\n#endif\n'),
    ],
}
