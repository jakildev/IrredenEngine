// The raster stages' GlobalConstants block. ir_per_axis_face_footprint.glsl
// declares its own instance-named copy for the compute kernels.
layout(std140, binding = 1) uniform GlobalConstants {
    int kMinTriangleDistance;
    int kMaxTriangleDistance;
};
