// Binding 7 mirrors FrameDataVoxelToCanvas. All passes share the same std140 layout.
layout(std140, binding = 7) uniform FrameDataVoxelToTrixel {
    uniform vec2 frameCanvasOffset;  // floor(cameraIso)
    uniform ivec2 trixelCanvasOffsetZ1;
    uniform ivec2 voxelRenderOptions;
    uniform ivec2 voxelDispatchGrid;
    uniform int voxelCount;
    // Zero selects a single list. Per-axis raster uses 1/2/3 for X/Y/Z, while
    // visibility compact receives the element stride between the three lists.
    uniform int perAxisRoute;
    uniform ivec2 canvasSizePixels;
    uniform ivec2 cullIsoMin;
    uniform ivec2 cullIsoMax;
    uniform float visualYaw;
    uniform float rasterYaw;
    uniform float residualYaw;  // visualYaw - rasterYaw, in radians
    uniform float isDetachedCanvas;  // 0 world, 1 detached texture, 2 detached face records
    // Indexed by visible-face slot. Each matrix packs its columns into .xy and .zw.
    uniform vec4 faceDeform[3];
    uniform ivec4 visibleFaceIds;  // .xyz world face IDs, .w marks re-voxelization
    uniform vec4 voxelDepthAxis;  // both raster stages test depth along this model-space axis
    uniform vec4 detachedWorldReceive;  // .xyz world cell origin, .w enables world placement
    uniform ivec4 visibleIsoBounds;  // viewport before widening for offscreen shadow casters
    uniform int resolveMode;  // reserved
    uniform int occlusionCullMipCount;
    uniform int feederSubCap;
    uniform int feederPassTailBase;
    uniform ivec4 overflowScratchLayout;
    uniform ivec4 overflowSortStep;
    // Members of unnamed blocks share global scope. FrameDataLightingToTrixel
    // owns detachedViewToWorld and FrameDataSun owns fogCeilingEnabled.
    uniform vec4 voxelDetachedViewToWorld;
    uniform ivec4 perAxisStoreFrame;  // .xy store origin, .z view cardinal
    uniform ivec4 voxelFogCeilingEnabled;
    uniform vec4 cameraViewRotation;
};
