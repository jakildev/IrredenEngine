"""GLSL text edits route (b) needed for c_light_overflow_faces, beyond the wrapper/body split,
fencing the resource declarations, and the bound-length macro shared with route (c)."""
EXTRA_FILES = []
EDITS = {
    "ir_world_lighting.glsl": [
        # The element type of a storage block belongs with the block: Metal declares it once,
        # outside the context struct, so the entry declaration can name it.
        ("struct GPULightSource {\n    vec4 originAndType;\n    vec4 colorAndIntensity;\n    vec4 directionAndRadius;\n    vec4 coneAndSeedAlpha;\n    vec4 trueOriginVoxel;\n};\n",
         "#ifndef IR_METAL_CONTEXT\nstruct GPULightSource {\n    vec4 originAndType;\n    vec4 colorAndIntensity;\n    vec4 directionAndRadius;\n    vec4 coneAndSeedAlpha;\n    vec4 trueOriginVoxel;\n};\n#endif\n"),
    ],
}
