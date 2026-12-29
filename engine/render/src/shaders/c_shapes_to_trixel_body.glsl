// Iso-projected SDF surface finding: iterate 2D iso-space footprint, solve
// for the front surface analytically along the (1,1,1) depth axis.
// Each thread handles one trixel pixel and evaluates all three faces.

layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;

#include "ir_iso_common.glsl"
#include "ir_constants.glsl"
#include "ir_sdf_common.glsl"
#include "ir_shape_data.glsl"
#include "ir_shape_sun_ray.glsl"
#if IR_SHAPE_PASS == 2
layout(rg32ui, binding = 4) readonly uniform uimage2D fogShadowWindow;
#include "ir_fog_shadow_caster.glsl"
#endif

layout(std140, binding = 23) uniform ShapesFrameData {
    uniform vec2 frameCanvasOffset;
    uniform ivec2 trixelCanvasOffsetZ1;
    uniform ivec2 canvasSize;
    uniform int shapeCount;
    uniform int finiteCoverage;
    uniform ivec2 voxelRenderOptions;
    uniform ivec2 cullIsoMin;
    uniform ivec2 cullIsoMax;
    // Continuous Z-yaw is split into a cardinal-snap component (rasterYaw,
    // exact multiple of pi/2) and a residual component (residualYaw, in
    // [-pi/4, pi/4]). The cardinal path rasterizes at rasterYaw — so its
    // output lines up trixel-for-trixel with the voxel pool's cardinal-snap
    // raster — and `faceDeform[face]` deforms its sub-pixel offset in 2D iso
    // space to recover continuous yaw geometrically.
    uniform float visualYaw;
    uniform float rasterYaw;
    uniform float residualYaw;
    uniform int tileGridX;
    // Smooth camera Z-yaw. 1 = continuous-yaw SDF path (full visualYaw query +
    // continuous center reposition + yawedIsoDistance depth); 0 = cardinal
    // rasterYaw + faceDeform path. Set per canvas (the main world canvas and
    // entity canvases).
    // smoothYawEnabled and latticeShapes fill the 8 bytes before faceDeform so
    // the block size matches the C++ sizeof exactly.
    uniform int smoothYawEnabled;
    // 1 = a density-1 shape under smooth yaw is a lattice occupant: the
    // lattice walk with the continuous-yaw SDF query, anchored on the snapped
    // view cell, emitting the hexagons of the cells it covers (entity
    // canvases, whose voxels are lattice cells at every yaw).
    uniform int latticeShapes;
    // Per-face deformation matrix packed column-major into vec4: .xy = col0,
    // .zw = col1 of IRMath::faceDeformationMatrix(face, residualYaw).
    // Identity at residualYaw==0.
    uniform vec4 faceDeform[3];
    uniform vec4 cameraViewRotation;
};

layout(std430, binding = 20) readonly buffer ShapeBuffer {
    ShapeDescriptor shapes[];
};

layout(std430, binding = 22) buffer ShapeOwnerBuffer {
    uint sampleOwners[];
};

layout(r32i, binding = 1) uniform iimage2D triangleCanvasDistances;
// `triangleCanvasColors` is read+write (not `writeonly`) so the
// SHAPE_FLAG_XRAY_OCCLUDED branch in pass 1 can load the existing pixel
// and blend the elected occluded sample's color on top at reduced alpha.
layout(rgba8, binding = 0) uniform image2D triangleCanvasColors;
layout(rg32ui, binding = 2) writeonly uniform uimage2D triangleCanvasEntityIds;

const uint FLAG_HOLLOW = 1u;
const uint FLAG_VISIBLE = 8u;
const uint FLAG_FOG_BODY = 16u;
const uint FLAG_XRAY_OCCLUDED = 128u;

// X-ray silhouette intensity. On a pixel no sample of this submission owns,
// pass 1 blends the elected occluded SHAPE_FLAG_XRAY_OCCLUDED sample over
// the canvas pixel at this alpha, so the shape reads as a faint silhouette
// through content drawn before the shape stage.
const float kXrayOccludedAlpha = 0.25;

// An occluded x-ray sample contends for its pixel under its owner key with
// this bit set. Every owner key has the bit clear, so a sample at the stored
// depth outranks every candidate, and no candidate equals the cleared word
// 0xFFFFFFFF. The CPU side asserts the key range that keeps the bit free.
const uint kXrayCandidateBit = 0x80000000u;

// FP→int snap guard for analytical depth solvers. dEntry/dIntExit are
// FMA-reordered across GPU scheduling, so a mathematically-integer entry
// of 5.0 can arrive as 4.9999999 or 5.0000001 on different frames, and
// ceil() flips between 5 and 6 → ±1 surfaceD jitter → static-scene flicker
// along shape silhouettes and checker cell boundaries. Biasing the ceil
// input by a small negative epsilon collapses both neighborhoods of
// noise-around-integer into the same integer output, eliminating the
// flip without meaningfully altering non-knife-edge behavior.
const float kCeilBiasEpsilon = 1.0e-3;
int stableCeilToInt(float x) {
    return int(ceil(x - kCeilBiasEpsilon));
}
// SDF carve-threshold jitter guard. The "sdf <= 0.5" carve test flips
// in/out on FMA noise when the evaluated SDF lands exactly at ±0.5.
// Biasing the thresholds slightly outward makes borderline voxels
// consistently included across frames, eliminating parity flips on
// checker cells that sit on a surface-d boundary.
const float kSdfBiasEpsilon = 1.0e-3;

// Per-tile descriptor stream. CPU batches every tile of every visible
// shape into this SSBO, then issues one dispatchCompute(totalTiles, 1, 1).
// Each workgroup handles one 8×8 iso-pixel tile; shapeIndex selects which
// shape in the ShapeBuffer it belongs to, and tileIsoOrigin is that tile's
// iso-space origin (already pre-aligned on CPU).

layout(std430, binding = 30) readonly buffer ShapeTileBuffer {
    ShapeTileDescriptor tiles[];
};

// ---------------------------------------------------------------
// O(1) analytical depth-axis intersection.
//
// p(d) = isoToLocal3D(isoRel, d) is linear in d (slope 1/3 per axis):
//   x(d) = (2d - 3*isoX - isoY) / 6
//   y(d) = (2d + 3*isoX - isoY) / 6
//   z(d) = (d + isoY) / 3
//
// Box: slab intersection of 3 linear intervals in d.
// Sphere/circle/ellipse: quadratic in d.
// Each returns the nearest integer depth where sdf <= 0.5
// (and sdf >= -0.5 for hollow shapes).
// ---------------------------------------------------------------

// Classic HSV->RGB used for per-voxel depth coloring.  h,s,v all in [0,1].
vec3 hsvToRgb(vec3 c) {
    vec4 K = vec4(1.0, 2.0 / 3.0, 1.0 / 3.0, 3.0);
    vec3 p = abs(fract(c.xxx + K.xyz) * 6.0 - K.www);
    return c.z * mix(K.xxx, clamp(p - K.xxx, 0.0, 1.0), c.y);
}

// Axis-aligned slab intersection: depth interval [dEntry, dExit] where
// |x(d)| <= hExt.x AND |y(d)| <= hExt.y AND |z(d)| <= hExt.z.
bool boxSlabIntersect(float isoX, float isoY, vec3 hExt,
                      out float dEntry, out float dExit) {
    float dxLo = (-6.0 * hExt.x + 3.0 * isoX + isoY) * 0.5;
    float dxHi = ( 6.0 * hExt.x + 3.0 * isoX + isoY) * 0.5;
    float dyLo = (-6.0 * hExt.y - 3.0 * isoX + isoY) * 0.5;
    float dyHi = ( 6.0 * hExt.y - 3.0 * isoX + isoY) * 0.5;
    float dzLo = -3.0 * hExt.z - isoY;
    float dzHi =  3.0 * hExt.z - isoY;

    dEntry = max(dxLo, max(dyLo, dzLo));
    dExit  = min(dxHi, min(dyHi, dzHi));
    return dEntry <= dExit;
}

// Yaw-aware box slab. pLocal_i(d) = a_i*d + b_i in shape-local coords, with
// pLocal = R_z(+yaw) . pView. z-axis is rotation-invariant under z-yaw.
bool boxSlabIntersectYaw(ivec2 isoRel, vec3 hExt, float yawC, float yawS,
                         out float dEntry, out float dExit) {
    vec3 entryNormal;
    return boxSurfaceIntervalYaw(float(isoRel.x), float(isoRel.y), hExt,
                                 yawC, yawS, dEntry, dExit, entryNormal);
}

// Transform pView (view space) to pLocal (shape-local). Camera yaws by
// +yaw around +Z so world appears rotated by -yaw from view's POV; the
// inverse R_z(+yaw) rotates back to shape-local coords.
vec3 viewToLocalYaw(vec3 pView, float yawC, float yawS) {
    return vec3(yawC * pView.x - yawS * pView.y,
                yawS * pView.x + yawC * pView.y,
                pView.z);
}

// Z-height slab: depth interval where |z(d)| <= hZ.
void zSlabInterval(float isoY, float hZ, out float dLo, out float dHi) {
    dLo = -3.0 * hZ - isoY;
    dHi =  3.0 * hZ - isoY;
}

// XY circular cross-section: depth interval where x(d)^2 + y(d)^2 <= R^2.
// Since (x - y) = -isoX is constant along the depth axis, the constraint
// reduces to: (2d - isoY)^2 / 18 + isoX^2 / 2 <= R^2.
bool circleDepthInterval(float isoX, float isoY, float R,
                         out float dLo, out float dHi) {
    float disc = 18.0 * R * R - 9.0 * isoX * isoX;
    if (disc < 0.0) return false;
    float halfRange = sqrt(disc);
    dLo = (isoY - halfRange) * 0.5;
    dHi = (isoY + halfRange) * 0.5;
    return true;
}

// O(1) box depth intersection via slab intersection of 3 axis constraints.
int boxDepthIntersect(ivec2 isoRel, vec3 halfExtents, bool hollow) {
    float isoX = float(isoRel.x);
    float isoY = float(isoRel.y);

    float dEntry, dExit;
    if (!boxSlabIntersect(isoX, isoY, halfExtents + vec3(0.5), dEntry, dExit)) {
        return kInvalidDepth;
    }

    if (!hollow) {
        int candidate = stableCeilToInt(dEntry);
        if (float(candidate) > dExit) return kInvalidDepth;
        vec3 p = isoToLocal3D(isoRel, float(candidate));
        if (sdfBox(p, halfExtents) <= 0.5 + kSdfBiasEpsilon) return candidate;
        if (float(candidate + 1) <= dExit) return candidate + 1;
        return kInvalidDepth;
    }

    // Exclude interior where ALL |p.c| < halfExtents.c - 0.5 (sdf < -0.5).
    vec3 hInt = halfExtents - vec3(0.5);
    float dIntEntry = 1.0, dIntExit = 0.0;
    if (hInt.x > 0.0 && hInt.y > 0.0 && hInt.z > 0.0) {
        boxSlabIntersect(isoX, isoY, hInt, dIntEntry, dIntExit);
    }

    int candidate = stableCeilToInt(dEntry);
    if (float(candidate) > dExit) return kInvalidDepth;
    if (dIntEntry > dIntExit || float(candidate) <= dIntEntry) return candidate;
    candidate = stableCeilToInt(dIntExit);
    if (float(candidate) <= dExit) return candidate;
    return kInvalidDepth;
}

// Yaw-aware box depth intersection. Same structure as boxDepthIntersect, but
// the slab and SDF eval are evaluated in shape-local coords (after rotating
// pView by R_z(+yaw)). At yaw=0 the formulas collapse to the unrotated path.
int boxDepthIntersectYaw(ivec2 isoRel, vec3 halfExtents, bool hollow,
                         float yawC, float yawS) {
    float dEntry, dExit;
    if (!boxSlabIntersectYaw(isoRel, halfExtents + vec3(0.5),
                             yawC, yawS, dEntry, dExit)) {
        return kInvalidDepth;
    }

    if (!hollow) {
        int candidate = stableCeilToInt(dEntry);
        if (float(candidate) > dExit) return kInvalidDepth;
        vec3 pLocal = viewToLocalYaw(
            isoToLocal3D(isoRel, float(candidate)), yawC, yawS);
        if (sdfBox(pLocal, halfExtents) <= 0.5 + kSdfBiasEpsilon) return candidate;
        if (float(candidate + 1) <= dExit) return candidate + 1;
        return kInvalidDepth;
    }

    vec3 hInt = halfExtents - vec3(0.5);
    float dIntEntry = 1.0, dIntExit = 0.0;
    if (hInt.x > 0.0 && hInt.y > 0.0 && hInt.z > 0.0) {
        boxSlabIntersectYaw(isoRel, hInt, yawC, yawS, dIntEntry, dIntExit);
    }

    int candidate = stableCeilToInt(dEntry);
    if (float(candidate) > dExit) return kInvalidDepth;
    if (dIntEntry > dIntExit || float(candidate) <= dIntEntry) return candidate;
    candidate = stableCeilToInt(dIntExit);
    if (float(candidate) <= dExit) return candidate;
    return kInvalidDepth;
}

// O(1) sphere depth intersection via quadratic closest-approach solve.
int sphereDepthIntersect(ivec2 isoRel, float radius, bool hollow) {
    float R = radius + 0.5;
    vec3 p0 = isoToLocal3D(isoRel, 0.0);
    // dp/dd = (1/3, 1/3, 1/3), |dp/dd|^2 = 1/3.
    // Closest approach: t0 = -dot(p0, dp/dd) / |dp/dd|^2 = -(p0.x+p0.y+p0.z).
    float tClosest = -pos3DtoDistance(p0);
    vec3 pClosest = isoToLocal3D(isoRel, tClosest);
    float perpDistSq = dot(pClosest, pClosest);

    if (perpDistSq > R * R) return kInvalidDepth;

    // |p(d)|^2 = perpDistSq + (d - tClosest)^2 / 3.
    // Solve for |p(d)| = R: halfChord = sqrt(3 * (R^2 - perpDistSq)).
    float halfChord = sqrt(3.0 * (R * R - perpDistSq));
    float tEntry = tClosest - halfChord;
    float tExit  = tClosest + halfChord;

    if (!hollow) {
        int candidate = stableCeilToInt(tEntry);
        if (float(candidate) > tExit) return kInvalidDepth;
        vec3 p = isoToLocal3D(isoRel, float(candidate));
        if (sdfSphere(p, radius) <= 0.5 + kSdfBiasEpsilon) return candidate;
        if (float(candidate + 1) <= tExit) return candidate + 1;
        return kInvalidDepth;
    }

    // Inner sphere exclusion: |p| < radius - 0.5.
    float Rint = radius - 0.5;
    float tIntEntry = tExit + 1.0, tIntExit = tEntry - 1.0;
    if (Rint > 0.0 && perpDistSq <= Rint * Rint) {
        float intHalfChord = sqrt(3.0 * (Rint * Rint - perpDistSq));
        tIntEntry = tClosest - intHalfChord;
        tIntExit  = tClosest + intHalfChord;
    }

    int entryBase = stableCeilToInt(tEntry);
    for (int i = 0; i < 2; i++) {
        int candidate = entryBase + i;
        if (float(candidate) > min(tIntEntry, tExit)) break;
        vec3 p = isoToLocal3D(isoRel, float(candidate));
        float sdf = sdfSphere(p, radius);
        if (sdf <= 0.5 + kSdfBiasEpsilon && sdf >= -0.5 - kSdfBiasEpsilon) return candidate;
    }
    int exitBase = stableCeilToInt(tIntExit);
    for (int i = 0; i < 2; i++) {
        int candidate = exitBase + i;
        if (float(candidate) > tExit) break;
        vec3 p = isoToLocal3D(isoRel, float(candidate));
        float sdf = sdfSphere(p, radius);
        if (sdf <= 0.5 + kSdfBiasEpsilon && sdf >= -0.5 - kSdfBiasEpsilon) return candidate;
    }
    return kInvalidDepth;
}

// O(1) cylinder depth intersection: z-height slab + xy-circle quadratic.
int cylinderDepthIntersect(ivec2 isoRel, float radius, float halfHeight,
                           bool hollow) {
    float isoX = float(isoRel.x);
    float isoY = float(isoRel.y);

    float dCircLo, dCircHi;
    if (!circleDepthInterval(isoX, isoY, radius + 0.5, dCircLo, dCircHi)) {
        return kInvalidDepth;
    }
    float dZLo, dZHi;
    zSlabInterval(isoY, halfHeight + 0.5, dZLo, dZHi);

    float dEntry = max(dCircLo, dZLo);
    float dExit  = min(dCircHi, dZHi);
    if (dEntry > dExit) return kInvalidDepth;

    if (!hollow) {
        int candidate = stableCeilToInt(dEntry);
        if (float(candidate) > dExit) return kInvalidDepth;
        vec3 p = isoToLocal3D(isoRel, float(candidate));
        if (sdfCylinder(p, radius, halfHeight) <= 0.5 + kSdfBiasEpsilon) return candidate;
        if (float(candidate + 1) <= dExit) return candidate + 1;
        return kInvalidDepth;
    }

    float Rint = radius - 0.5;
    float Hint = halfHeight - 0.5;
    float dIntEntry = dExit + 1.0, dIntExit = dEntry - 1.0;
    if (Rint > 0.0 && Hint > 0.0) {
        float diCircLo, diCircHi;
        if (circleDepthInterval(isoX, isoY, Rint, diCircLo, diCircHi)) {
            float diZLo, diZHi;
            zSlabInterval(isoY, Hint, diZLo, diZHi);
            dIntEntry = max(diCircLo, diZLo);
            dIntExit  = min(diCircHi, diZHi);
        }
    }

    int entryBase = stableCeilToInt(dEntry);
    for (int i = 0; i < 2; i++) {
        int candidate = entryBase + i;
        if (float(candidate) > min(dIntEntry, dExit)) break;
        vec3 p = isoToLocal3D(isoRel, float(candidate));
        float sdf = sdfCylinder(p, radius, halfHeight);
        if (sdf <= 0.5 + kSdfBiasEpsilon && sdf >= -0.5 - kSdfBiasEpsilon) return candidate;
    }
    int exitBase = stableCeilToInt(dIntExit);
    for (int i = 0; i < 2; i++) {
        int candidate = exitBase + i;
        if (float(candidate) > dExit) break;
        vec3 p = isoToLocal3D(isoRel, float(candidate));
        float sdf = sdfCylinder(p, radius, halfHeight);
        if (sdf <= 0.5 + kSdfBiasEpsilon && sdf >= -0.5 - kSdfBiasEpsilon) return candidate;
    }
    return kInvalidDepth;
}

// O(1) ellipsoid depth intersection via quadratic on the scaled-ellipsoid bound.
// Uses a conservative envelope (radii + 0.5) to compute an analytical entry/exit
// interval, then verifies with the actual IQ-style ellipsoid SDF.
int ellipsoidDepthIntersect(ivec2 isoRel, vec3 radii, bool hollow) {
    float isoX = float(isoRel.x);
    float isoY = float(isoRel.y);

    // Solve (x/Rx)^2 + (y/Ry)^2 + (z/Rz)^2 <= 1 for R = radii + 0.5.
    // Each scaled component is linear in d: si(d) = ai*d + bi.
    vec3 R = radii + vec3(0.5);
    float ax = 1.0 / (3.0 * R.x);
    float bx = (-3.0 * isoX - isoY) / (6.0 * R.x);
    float ay = 1.0 / (3.0 * R.y);
    float by = (3.0 * isoX - isoY) / (6.0 * R.y);
    float az = 1.0 / (3.0 * R.z);
    float bz = isoY / (3.0 * R.z);

    float A = ax*ax + ay*ay + az*az;
    float B = 2.0 * (ax*bx + ay*by + az*bz);
    float C = bx*bx + by*by + bz*bz - 1.0;

    float disc = B*B - 4.0*A*C;
    if (disc < 0.0) return kInvalidDepth;

    float sqrtDisc = sqrt(disc);
    float inv2A = 0.5 / A;
    float dEntry = (-B - sqrtDisc) * inv2A;
    float dExit  = (-B + sqrtDisc) * inv2A;

    if (!hollow) {
        int entryBase = stableCeilToInt(dEntry);
        for (int i = 0; i < 3; i++) {
            int candidate = entryBase + i;
            if (float(candidate) > dExit) return kInvalidDepth;
            vec3 p = isoToLocal3D(isoRel, float(candidate));
            if (sdfEllipsoid(p, radii) <= 0.5 + kSdfBiasEpsilon) return candidate;
        }
        return kInvalidDepth;
    }

    // Inner ellipsoid exclusion with radii - 0.5.
    vec3 Rint = radii - vec3(0.5);
    float dIntEntry = dExit + 1.0, dIntExit = dEntry - 1.0;
    if (Rint.x > 0.0 && Rint.y > 0.0 && Rint.z > 0.0) {
        float iax = 1.0 / (3.0 * Rint.x);
        float ibx = (-3.0 * isoX - isoY) / (6.0 * Rint.x);
        float iay = 1.0 / (3.0 * Rint.y);
        float iby = (3.0 * isoX - isoY) / (6.0 * Rint.y);
        float iaz = 1.0 / (3.0 * Rint.z);
        float ibz = isoY / (3.0 * Rint.z);

        float iA = iax*iax + iay*iay + iaz*iaz;
        float iB = 2.0 * (iax*ibx + iay*iby + iaz*ibz);
        float iC = ibx*ibx + iby*iby + ibz*ibz - 1.0;

        float iDisc = iB*iB - 4.0*iA*iC;
        if (iDisc >= 0.0) {
            float iSqrt = sqrt(iDisc);
            float iInv2A = 0.5 / iA;
            dIntEntry = (-iB - iSqrt) * iInv2A;
            dIntExit  = (-iB + iSqrt) * iInv2A;
        }
    }

    int entryBase = stableCeilToInt(dEntry);
    for (int i = 0; i < 3; i++) {
        int candidate = entryBase + i;
        if (float(candidate) > min(dIntEntry, dExit)) break;
        vec3 p = isoToLocal3D(isoRel, float(candidate));
        float sdf = sdfEllipsoid(p, radii);
        if (sdf <= 0.5 + kSdfBiasEpsilon && sdf >= -0.5 - kSdfBiasEpsilon) return candidate;
    }
    int exitBase = stableCeilToInt(dIntExit);
    for (int i = 0; i < 3; i++) {
        int candidate = exitBase + i;
        if (float(candidate) > dExit) break;
        vec3 p = isoToLocal3D(isoRel, float(candidate));
        float sdf = sdfEllipsoid(p, radii);
        if (sdf <= 0.5 + kSdfBiasEpsilon && sdf >= -0.5 - kSdfBiasEpsilon) return candidate;
    }
    return kInvalidDepth;
}

// Yaw-aware ellipsoid depth intersection. Each axis's pLocal_i(d) = a_i*d+b_i
// is scaled by 1/R_i to feed the same |q|^2 = 1 quadratic in d as the
// unrotated path. The per-axis numerators are independent of R, so the outer
// shell (R = radii + 0.5) and inner shell (R = radii - 0.5) reuse them. At
// yaw=0 the per-axis (a, b) collapse to the unrotated formulas exactly.
int ellipsoidDepthIntersectYaw(ivec2 isoRel, vec3 radii, bool hollow,
                               float yawC, float yawS) {
    float iX = float(isoRel.x);
    float iY = float(isoRel.y);

    vec3 aNum = vec3((yawC - yawS) / 3.0,
                     (yawC + yawS) / 3.0,
                     1.0 / 3.0);
    vec3 bNum = vec3(-(yawC + yawS) * 0.5 * iX - (yawC - yawS) * iY / 6.0,
                      (yawC - yawS) * 0.5 * iX - (yawC + yawS) * iY / 6.0,
                      iY / 3.0);

    vec3 R = radii + vec3(0.5);
    vec3 a = aNum / R;
    vec3 b = bNum / R;

    float A = dot(a, a);
    float B = 2.0 * dot(a, b);
    float C = dot(b, b) - 1.0;

    float disc = B*B - 4.0*A*C;
    if (disc < 0.0) return kInvalidDepth;

    float sqrtDisc = sqrt(disc);
    float inv2A = 0.5 / A;
    float dEntry = (-B - sqrtDisc) * inv2A;
    float dExit  = (-B + sqrtDisc) * inv2A;

    if (!hollow) {
        int entryBase = stableCeilToInt(dEntry);
        for (int i = 0; i < 3; i++) {
            int candidate = entryBase + i;
            if (float(candidate) > dExit) return kInvalidDepth;
            vec3 pLocal = viewToLocalYaw(
                isoToLocal3D(isoRel, float(candidate)), yawC, yawS);
            if (sdfEllipsoid(pLocal, radii) <= 0.5 + kSdfBiasEpsilon) return candidate;
        }
        return kInvalidDepth;
    }

    vec3 Rint = radii - vec3(0.5);
    float dIntEntry = dExit + 1.0, dIntExit = dEntry - 1.0;
    if (Rint.x > 0.0 && Rint.y > 0.0 && Rint.z > 0.0) {
        vec3 ia = aNum / Rint;
        vec3 ib = bNum / Rint;

        float iA = dot(ia, ia);
        float iB = 2.0 * dot(ia, ib);
        float iC = dot(ib, ib) - 1.0;

        float iDisc = iB*iB - 4.0*iA*iC;
        if (iDisc >= 0.0) {
            float iSqrt = sqrt(iDisc);
            float iInv2A = 0.5 / iA;
            dIntEntry = (-iB - iSqrt) * iInv2A;
            dIntExit  = (-iB + iSqrt) * iInv2A;
        }
    }

    int entryBase = stableCeilToInt(dEntry);
    for (int i = 0; i < 3; i++) {
        int candidate = entryBase + i;
        if (float(candidate) > min(dIntEntry, dExit)) break;
        vec3 pLocal = viewToLocalYaw(
            isoToLocal3D(isoRel, float(candidate)), yawC, yawS);
        float sdf = sdfEllipsoid(pLocal, radii);
        if (sdf <= 0.5 + kSdfBiasEpsilon && sdf >= -0.5 - kSdfBiasEpsilon) return candidate;
    }
    int exitBase = stableCeilToInt(dIntExit);
    for (int i = 0; i < 3; i++) {
        int candidate = exitBase + i;
        if (float(candidate) > dExit) break;
        vec3 pLocal = viewToLocalYaw(
            isoToLocal3D(isoRel, float(candidate)), yawC, yawS);
        float sdf = sdfEllipsoid(pLocal, radii);
        if (sdf <= 0.5 + kSdfBiasEpsilon && sdf >= -0.5 - kSdfBiasEpsilon) return candidate;
    }
    return kInvalidDepth;
}

// General SDF depth search (fallback for shapes without O(1) intersection).
// Depth is LOCAL (relative to shape origin), consistent with O(1) functions.
int generalDepthSearch(ivec2 isoRel, uint shapeType, vec4 params, bool hollow,
                       float dExtent) {
    int dMin = int(floor(-dExtent));
    int dMax = int(ceil(dExtent));
    for (int d = dMin; d <= dMax; d += 1) {
        vec3 p = isoToLocal3D(isoRel, float(d));
        float sdf = evaluateSDF(p, shapeType, params);
        if (sdf <= 0.5 + kSdfBiasEpsilon &&
            (!hollow || sdf >= -0.5 - kSdfBiasEpsilon)) {
            return d;
        }
    }
    return kInvalidDepth;
}

// Yaw-aware general SDF depth search for shape types without an O(1)
// analytical path (cone, torus, curved_panel). The iso projection is fixed in
// view space, but the SDF's local frame is world-aligned. Camera yaw rotates
// the world by -yaw from the view's POV, so the world-local query point is the
// view-local point rotated by +yaw around Z.
int generalDepthSearchYaw(ivec2 isoRel, uint shapeType, vec4 params, bool hollow,
                          float dExtent, float yawC, float yawS) {
    int dMin = int(floor(-dExtent));
    int dMax = int(ceil(dExtent));
    for (int d = dMin; d <= dMax; d += 1) {
        vec3 pView = isoToLocal3D(isoRel, float(d));
        vec3 p = vec3(yawC * pView.x - yawS * pView.y,
                      yawS * pView.x + yawC * pView.y,
                      pView.z);
        float sdf = evaluateSDF(p, shapeType, params);
        if (sdf <= 0.5 + kSdfBiasEpsilon &&
            (!hollow || sdf >= -0.5 - kSdfBiasEpsilon)) {
            return d;
        }
    }
    return kInvalidDepth;
}

// Entity-rotation-aware general SDF depth search. Composes camera Z-yaw with
// an arbitrary per-entity quaternion rotation. The view-local query point is
// first rotated by +yaw into world space, then by the inverse entity
// quaternion into shape-local space.
int generalDepthSearchEntityRot(ivec2 isoRel, uint shapeType, vec4 params,
                                bool hollow, float dExtent,
                                float yawC, float yawS, vec4 entityRot) {
    int dMin = int(floor(-dExtent));
    int dMax = int(ceil(dExtent));
    for (int d = dMin; d <= dMax; d += 1) {
        vec3 pView = isoToLocal3D(isoRel, float(d));
        vec3 pWorld = vec3(yawC * pView.x - yawS * pView.y,
                           yawS * pView.x + yawC * pView.y,
                           pView.z);
        vec3 p = rotateByInverseQuat(pWorld, entityRot);
        float sdf = evaluateSDF(p, shapeType, params);
        if (sdf <= 0.5 + kSdfBiasEpsilon &&
            (!hollow || sdf >= -0.5 - kSdfBiasEpsilon)) {
            return d;
        }
    }
    return kInvalidDepth;
}

int spatialSurfaceDepth(ivec2 isoRel, uint shapeType, vec4 params, bool hollow,
                               float dExtent, vec4 viewRotation, vec4 entityRotation) {
    vec3 origin = rotateByInverseQuat(rotateByQuat(isoToLocal3D(isoRel, 0.0), viewRotation), entityRotation);
    vec3 direction = rotateByInverseQuat(rotateByQuat(normalize(vec3(1.0)), viewRotation), entityRotation);
    float nearDepth = -dExtent / sqrt(3.0);
    float farDepth = dExtent / sqrt(3.0);
    if (!hollow && shapeType == SHAPE_BOX) {
        vec3 extent = params.xyz * 0.5 + vec3(0.5);
        for (int axis = 0; axis < 3; ++axis)
            if (!sdfRaySlab(origin[axis], direction[axis], -extent[axis], extent[axis], nearDepth, farDepth))
                return kInvalidDepth;
        int depth = int(ceil(nearDepth * sqrt(3.0) - kSdfBiasEpsilon));
        return float(depth) <= farDepth * sqrt(3.0) + kSdfBiasEpsilon ? depth : kInvalidDepth;
    }
    bool analytic = shapeType == SHAPE_SPHERE || shapeType == SHAPE_CYLINDER ||
                    shapeType == SHAPE_CONE || shapeType == SHAPE_TORUS;
    if (!hollow && analytic) {
        float entry;
        if (!sdfRayHit(shapeType, params, origin, direction, 0.5, nearDepth, farDepth, entry))
            return kInvalidDepth;
        return int(ceil(entry * sqrt(3.0) - kSdfBiasEpsilon));
    }
    for (int depth = int(floor(-dExtent)); depth <= int(ceil(dExtent)); ++depth) {
        vec3 local = rotateByInverseQuat(rotateByQuat(isoToLocal3D(isoRel, float(depth)),
                                                    viewRotation), entityRotation);
        float distance = evaluateSDF(local, shapeType, params);
        if (distance <= 0.5 + kSdfBiasEpsilon &&
            (!hollow || distance >= -0.5 - kSdfBiasEpsilon)) return depth;
    }
    return kInvalidDepth;
}

// Snap-mode lattice walk. At sub=1 the analytical SDF entry point isn't
// on the integer lattice, which can miss the true front-most voxel; so we
// walk the (isoX + isoY) even sublattice in steps of 3 along the iso
// column and take the first hit. Matches CPU voxel-pool carving exactly.
//
// rasterYaw is always an exact multiple of pi/2, and R_z(+rasterYaw)
// maps integer voxels to integer voxels — so the iso lattice still
// aligns with world voxels at any cardinal yaw. We rotate the recovered
// view-space integer voxel into shape-local (= world) coords before
// evaluating the SDF. At cardinalIndex==0 the rotation is identity and
// the body collapses to the bit-exact integer-only yaw=0 walk.
int snapLatticeWalk(ivec2 isoPixelRel, uint shapeType, vec4 paramsScaled,
                    float dExtent, int cardinalIndex) {
    if (((isoPixelRel.x + isoPixelRel.y) & 1) != 0) return kInvalidDepth;
    int isoY = isoPixelRel.y;
    int dMin = int(floor(-dExtent)) - 3;
    int dMax = int(ceil(dExtent)) + 3;
    int rem = ((dMin + isoY) % 3 + 3) % 3;
    int dStart = dMin + ((3 - rem) % 3);
    for (int d = dStart; d <= dMax; d += 3) {
        vec3 p = isoToLocal3D(isoPixelRel, float(d));
        ivec3 voxelPos = roundHalfUp(p);
        if (pos3DtoPos2DIso(voxelPos) != isoPixelRel) continue;
        // voxelPos lives in VIEW frame; the SDF is parametric in shape-local
        // (= world) coords. R_z(+rasterYaw) is integer-valued at cardinal
        // yaws, so the rotated point is still a lattice voxel.
        ivec3 voxelLocal = rotateCardinalZInvI(voxelPos, cardinalIndex);
        if (evaluateSDF(vec3(voxelLocal), shapeType, paramsScaled) <= 0.5) {
            return pos3DtoDistance(voxelPos);
        }
    }
    return kInvalidDepth;
}

// The lattice walk under a continuous camera yaw: the same even-sublattice
// walk, with the view-frame lattice voxel rotated by R_z(+yaw) into
// shape-local coords before the SDF test. The lattice stays the integer view
// lattice (the shape is voxelized where the canvas's voxels are), only the
// query point turns; at a cardinal yaw this is snapLatticeWalk.
int snapLatticeWalkYawed(ivec2 isoPixelRel, uint shapeType, vec4 paramsScaled,
                         float dExtent, float yawC, float yawS, bool hollow) {
    if (((isoPixelRel.x + isoPixelRel.y) & 1) != 0) return kInvalidDepth;
    int isoY = isoPixelRel.y;
    int dMin = int(floor(-dExtent)) - 3;
    int dMax = int(ceil(dExtent)) + 3;
    int rem = ((dMin + isoY) % 3 + 3) % 3;
    int dStart = dMin + ((3 - rem) % 3);
    for (int d = dStart; d <= dMax; d += 3) {
        vec3 p = isoToLocal3D(isoPixelRel, float(d));
        ivec3 voxelPos = roundHalfUp(p);
        if (pos3DtoPos2DIso(voxelPos) != isoPixelRel) continue;
        vec3 v = vec3(voxelPos);
        vec3 voxelLocal = vec3(yawC * v.x - yawS * v.y, yawS * v.x + yawC * v.y, v.z);
        float sdf = evaluateSDF(voxelLocal, shapeType, paramsScaled);
        if (sdf <= 0.5 && (!hollow || sdf >= -0.5 - kSdfBiasEpsilon)) {
            return pos3DtoDistance(voxelPos);
        }
    }
    return kInvalidDepth;
}

// Analytical surface depth dispatcher for smooth mode and smooth yaw.
// - Sphere: rotation-invariant (|p| under z-yaw unchanged); analytical works
//   at any yaw without modification.
// - Cylinder: z-axis aligned, |p.xy| invariant under z-yaw; same.
// - Box, ellipsoid: shape-axes don't align with view-axes under yaw; the
//   yaw-aware variant re-derives the per-axis linear coefficients. A box at an
//   exact cardinal keeps the unrotated solver.
// - All other shapes: general SDF search (yaw-aware via R_z(+yaw) on the
//   query point).
int findSurfaceDepth(ivec2 isoRel, uint shapeType, vec4 params, uint flags,
                     float dExtent, float yawC, float yawS) {
    bool hollow = (flags & FLAG_HOLLOW) != 0u;
    vec3 halfSize = params.xyz * 0.5;
    bool yawZero = (yawC == 1.0 && yawS == 0.0);

    if (shapeType == SHAPE_SPHERE) {
        return sphereDepthIntersect(isoRel, params.x, hollow);
    }
    if (shapeType == SHAPE_CYLINDER) {
        return cylinderDepthIntersect(isoRel, params.x, halfSize.z, hollow);
    }
    if (shapeType == SHAPE_BOX) {
        // A quarter turn maps the box onto an axis-aligned box. The yaw solver
        // divides by 3 and 6, so on the silhouette column, where a ray enters
        // and leaves at one depth, rounding drops some rows as misses.
        if (yawS == 0.0) return boxDepthIntersect(isoRel, halfSize, hollow);
        if (yawC == 0.0) return boxDepthIntersect(isoRel, halfSize.yxz, hollow);
        return boxDepthIntersectYaw(isoRel, halfSize, hollow, yawC, yawS);
    }
    if (shapeType == SHAPE_ELLIPSOID) {
        return yawZero
            ? ellipsoidDepthIntersect(isoRel, halfSize, hollow)
            : ellipsoidDepthIntersectYaw(isoRel, halfSize, hollow, yawC, yawS);
    }
    return yawZero
        ? generalDepthSearch(isoRel, shapeType, params, hollow, dExtent)
        : generalDepthSearchYaw(isoRel, shapeType, params, hollow, dExtent,
                                yawC, yawS);
}

// Depth slot of the box face a sample's view ray enters through, so all three
// diamonds of an analytic box sample carry the face AO and lighting read as
// its identity instead of whichever diamond won the atomicMin tie. The entry
// face comes from the same slab solve the depth does: the stored depth is
// ceil(dEntry), a point just inside the box, where the largest |offset| -
// halfSize names an edge-on face (its excess does not fall along the ray)
// over the visible one beside it. Slot k is the store canvas's cardinal-view
// axis k, so world X and Y trade slots at an odd cardinal
// (visibleFaceTripletCardinal). -1 on a slab miss keeps the per-diamond slots.
int shapeBoxFaceSlot(ivec2 isoRel, vec3 halfSize, float yawC, float yawS,
                     int cardinalIndex) {
    float dEntry, dExit;
    vec3 entryNormal;
    if (!boxSurfaceIntervalYaw(float(isoRel.x), float(isoRel.y),
                               halfSize + vec3(0.5), yawC, yawS,
                               dEntry, dExit, entryNormal)) {
        return -1;
    }
    if (entryNormal.z != 0.0) return 2;
    int axis = (entryNormal.x != 0.0) ? 0 : 1;
    return ((cardinalIndex & 1) != 0) ? 1 - axis : axis;
}

void main() {
    int tileIdx = int(gl_WorkGroupID.x) + int(gl_WorkGroupID.y) * tileGridX;
    ShapeTileDescriptor tile = tiles[tileIdx];
    int shapeIndex = tile.shapeIndex;
    if (shapeIndex < 0) return;
    ivec2 isoOrigin = tile.tileIsoOrigin;
    ShapeDescriptor shape = shapes[shapeIndex];
#if IR_SHAPE_PASS == 2
    if (shape.shapeType == SHAPE_BOX ||
        shapeUsesSunRay(shape, voxelRenderOptions, smoothYawEnabled, latticeShapes)) return;
#endif

    // Cardinal-snap Z-yaw. The cardinal path rasterizes at rasterYaw (the
    // multiple of pi/2 nearest visualYaw) so its output lines up
    // trixel-for-trixel with the voxel pool's cardinal-snap raster; continuous
    // yaw is recovered geometrically via faceDeform[]. The cos/sin table is
    // bit-exact at cardinal yaws, unlike cos(rasterYaw), which drifts by ULP
    // from an exact pi/2 multiple after the UBO upload. At cardinalIndex==0 the
    // rotation is identity and the whole raster path collapses to the
    // integer-only yaw=0 path. Model: docs/design/iso-basis-baked-assumptions.md.
    int cardinalIndex = rasterYawCardinalIndex(rasterYaw);
    vec2 cardinalCosSin = cardinalYawCosSin(cardinalIndex);
    // Smooth camera Z-yaw: the SDF rotates by the full continuous visualYaw
    // (cardinal snap + residual) instead of snapping to rasterYaw + faceDeform.
    // The shape center repositions continuously (pos3DtoPos2DIsoYawed) and the
    // surface query rotates by the continuous yaw, so shapes glide between
    // cardinals alongside the per-axis voxel canvases. Gated per canvas by
    // smoothYawEnabled (the main world canvas and entity canvases; other
    // canvases keep the faceDeform path).
    bool smoothYaw = (smoothYawEnabled != 0);
    float yawC = smoothYaw ? cos(visualYaw) : cardinalCosSin.x;
    float yawS = smoothYaw ? sin(visualYaw) : cardinalCosSin.y;
    bool yawZero = (!smoothYaw) && (cardinalIndex == 0);

    vec3 worldPos = shape.worldPosition.xyz;
    // viewPos = R_z(-yaw) · worldPos. Camera yaws by +yaw, so world coords
    // appear rotated by -yaw from the view's POV.
    vec3 viewPos = spatialViewEnabled(cameraViewRotation) ? rotateByInverseQuat(worldPos, cameraViewRotation) : yawZero
        ? worldPos
        : vec3( yawC * worldPos.x + yawS * worldPos.y,
               -yawS * worldPos.x + yawC * worldPos.y,
                worldPos.z);
    ivec3 origin = roundHalfUp(viewPos);

    int renderMode = voxelRenderOptions.x;
    int subdivisions = max(voxelRenderOptions.y, 1);
    // Smooth mode degenerates to snap when there is nothing to smooth.  At
    // sub == 1 the analytical path would paint a 2x3 diamond at every iso
    // pixel (both parities), producing overlapping diamonds that alias into
    // the voxel-pool tiling.  Route sub==1 through the exact lattice walk
    // used by snap mode so shapes at minimum zoom match C_VoxelSetNew output
    // trixel-for-trixel.
    bool smoothMode = (renderMode != 0) && (subdivisions > 1);
    int sub = smoothMode ? subdivisions : 1;
    // A lattice shape under smooth yaw keeps the cardinal-style cell origin,
    // depth and emit; only its SDF query turns with the camera.
    bool latticeWalk = smoothYaw && !smoothMode && (latticeShapes != 0);

    // For BOX shapes, params.xyz is the voxel count per axis.  Convert to
    // continuous extent (voxelCount - 1) so the SDF surface lands exactly on
    // the outermost integer voxel positions, matching C_VoxelSetNew semantics.
    ivec3 originScaled = origin * sub;
    vec3 effectiveSize = (shape.shapeType == SHAPE_BOX)
        ? shape.params.xyz - 1.0
        : shape.params.xyz;
    vec4 paramsScaled = vec4(effectiveSize * float(sub), shape.params.w);

    // Compute shape-specific bounding half-extent so that both the iso
    // early-exit and the generalDepthSearch range cover the full shape.
    vec3 boundingHalf;
    uint st = shape.shapeType;
    if (st == SHAPE_SPHERE) {
        boundingHalf = vec3(paramsScaled.x);
    } else if (st == SHAPE_CYLINDER || st == SHAPE_CONE) {
        boundingHalf = vec3(paramsScaled.x, paramsScaled.x,
                            paramsScaled.z * 0.5);
    } else if (st == SHAPE_TORUS) {
        float xyR = paramsScaled.x + paramsScaled.y;
        boundingHalf = vec3(xyR, xyR, paramsScaled.y);
    } else if (st == SHAPE_CURVED_PANEL) {
        vec3 hs = paramsScaled.xyz * 0.5;
        hs.z += abs(paramsScaled.w) * hs.x;
        boundingHalf = hs;
    } else {
        boundingHalf = paramsScaled.xyz * 0.5;
    }
    // Per-entity rotation expands the shape-local AABB before the camera-yaw
    // expansion. Spheres are rotation-invariant and skip this.
    bool hasEntityRotation = shapeHasEntityRotation(shape.rotation);
    if (hasEntityRotation && st != SHAPE_SPHERE) {
        vec3 ax = abs(rotateByQuat(vec3(boundingHalf.x, 0.0, 0.0), shape.rotation));
        vec3 ay = abs(rotateByQuat(vec3(0.0, boundingHalf.y, 0.0), shape.rotation));
        vec3 az = abs(rotateByQuat(vec3(0.0, 0.0, boundingHalf.z), shape.rotation));
        boundingHalf = ax + ay + az;
    }
    // After Z-yaw the shape's view-space AABB grows in XY by |c|·hX + |s|·hY
    // (and symmetrically for Y).  Use this expanded half-extent for the iso
    // footprint check and the generalDepthSearch range so the full rotated
    // shape stays inside the search window.
    vec3 boundingHalfView = spatialViewEnabled(cameraViewRotation)
        ? abs(rotateByInverseQuat(vec3(boundingHalf.x, 0, 0), cameraViewRotation)) +
          abs(rotateByInverseQuat(vec3(0, boundingHalf.y, 0), cameraViewRotation)) +
          abs(rotateByInverseQuat(vec3(0, 0, boundingHalf.z), cameraViewRotation))
        : yawZero
        ? boundingHalf
        : yawGrownIsoHalfExtent(boundingHalf, yawC, yawS);
    ivec3 extentScaled = ivec3(ceil(boundingHalfView)) + ivec3(1);

    // Smooth path repositions the center continuously: round the continuous-yaw
    // iso projection (matches the voxel pool's per-voxel roundHalfUp(
    // pos3DtoPos2DIsoYawed) reposition so SDF and voxels share the same screen
    // placement). Cardinal path keeps the integer cardinal-snap origin.
    ivec2 originIsoScaled = (smoothYaw && !latticeWalk)
        ? roundHalfUp(spatialViewEnabled(cameraViewRotation) ? spatialViewIso(worldPos * float(sub), cameraViewRotation)
            : pos3DtoPos2DIsoYawed(worldPos * float(sub), visualYaw))
        : pos3DtoPos2DIso(originScaled);
    ivec2 isoExtentScaled = ivec2(
        extentScaled.x + extentScaled.y,
        extentScaled.x + extentScaled.y + 2 * extentScaled.z);

    float dExtent = float(pos3DtoDistance(extentScaled));

    ivec2 pixelCoord = isoOrigin + ivec2(gl_LocalInvocationID.xy);

    ivec2 frameOffset =
        trixelFrameOffset(trixelCanvasOffsetZ1, frameCanvasOffset, voxelRenderOptions);

    ivec2 baseCanvasPixel = frameOffset + pixelCoord;
    if (baseCanvasPixel.x < -3 || baseCanvasPixel.x >= canvasSize.x + 3 ||
        baseCanvasPixel.y < -3 || baseCanvasPixel.y >= canvasSize.y + 3) {
        return;
    }

    ivec2 isoPixelRel = pixelCoord - originIsoScaled;

    if (abs(isoPixelRel.x) > isoExtentScaled.x + 2 ||
        abs(isoPixelRel.y) > isoExtentScaled.y + 2) {
        return;
    }

    // Entity rotation bypasses the analytical fast paths and the snap lattice
    // walk (the integer lattice does not align with shape-local axes under
    // arbitrary rotation). Spheres are rotation-invariant so they still take
    // the analytical path.
    int surfaceD;
    bool hollow = (shape.flags & FLAG_HOLLOW) != 0u;
    if (spatialViewEnabled(cameraViewRotation)) {
        surfaceD = spatialSurfaceDepth(isoPixelRel, shape.shapeType, paramsScaled, hollow,
                                       dExtent, cameraViewRotation, shape.rotation);
    } else if (hasEntityRotation && shape.shapeType != SHAPE_SPHERE) {
        surfaceD = generalDepthSearchEntityRot(
            isoPixelRel, shape.shapeType, paramsScaled, hollow, dExtent,
            yawC, yawS, shape.rotation);
    } else if (latticeWalk) {
        surfaceD = snapLatticeWalkYawed(isoPixelRel, shape.shapeType, paramsScaled,
                                        dExtent, yawC, yawS, hollow);
    } else if (!smoothMode && !smoothYaw) {
        surfaceD = snapLatticeWalk(isoPixelRel, shape.shapeType, paramsScaled,
                                   dExtent, cardinalIndex);
    } else {
        // Smooth-yaw routes sub==1 shapes through the analytical solver too:
        // the snap lattice walk is integer-cardinal-only, but while rotating
        // the voxel pool is off its cardinal lattice (per-axis scatter), so the
        // analytical continuous-yaw surface is the matching path. yawC/yawS are
        // the continuous cos/sin here, so the yaw-aware box/ellipsoid solvers
        // (slabFromLinear handles the non-cardinal slopes) and the general
        // search rotate the query by the full visualYaw.
        surfaceD = findSurfaceDepth(isoPixelRel, shape.shapeType, paramsScaled,
                                    shape.flags, dExtent, yawC, yawS);
    }
    if (surfaceD == kInvalidDepth) return;

#if IR_SHAPE_PASS == 2
    const vec3 fogViewOffset = isoToLocal3D(isoPixelRel, float(surfaceD));
    const vec3 fogWorldOffset = viewToWorldVector(fogViewOffset, cameraViewRotation, yawC, yawS);
    const vec3 fogWorldSample = worldPos + fogWorldOffset / float(sub);
    if (!((shape.flags & FLAG_FOG_BODY) != 0u) && 1 != 0 && fogShadowVisionCircleCount > 0 &&
        !fogFieldCastsSunShadow(fogWorldSample, false, 1,
            fogShadowCell(fogWorldSample))) return;
#endif

    // Depth metric. Cardinal path: view-space x+y+z relative to the cardinal-
    // snapped integer origin (surfaceD is the local iso depth). Smooth path:
    // yawedIsoDistance of the subdivided world surface point.
    int baseDepth;
    // -1: each diamond keeps its own face index as its depth slot.
    int boxFaceSlot = -1;
    if (smoothYaw && !latticeWalk) {
        vec3 viewOffset = isoToLocal3D(isoPixelRel, float(surfaceD));
        // worldOffset = R_z(+visualYaw) * viewOffset (view -> world).
        vec3 worldOffset = viewToWorldVector(viewOffset, cameraViewRotation, yawC, yawS);
        if (shape.shapeType == SHAPE_BOX && !hollow && !hasEntityRotation && !spatialViewEnabled(cameraViewRotation)) {
            boxFaceSlot = shapeBoxFaceSlot(isoPixelRel, paramsScaled.xyz * 0.5,
                                           yawC, yawS, cardinalIndex);
        }
        vec3 worldSurface = worldPos * float(sub) + worldOffset;
        // The framebuffer depth test must order by the depth that matches the
        // YAWED iso projection (pos3DtoPos2DIsoYawed = iso of R_z(-visualYaw)*world),
        // NOT the un-yawed world x+y+z — the un-yawed metric diverges from the
        // on-screen projection as residual yaw grows, so a low/back surface (a
        // ground platform) would win the depth test against geometry above it
        // near the +/-45 deg bracket. yawedIsoDistance is the same continuous-yaw
        // metric the per-axis voxel scatter key and the detached composite
        // (IRMath::pos3DtoDistanceYawed) use, so SDF, voxels, and detached solids
        // co-sort at every yaw. This sets only the stored composite depth, not
        // on-screen placement. At a cardinal pose yawedIsoDistance equals the
        // un-yawed x+y+z. The depth is SUBDIVIDED (worldSurface = worldPos*sub) to
        // keep the sub-pixel depth gradient at high zoom; the per-axis voxel
        // scatter (v_peraxis_scatter) scales to the same subdivided magnitude, so
        // SDF + voxels co-sort at every zoom — a base-resolution scatter key
        // against this ×sub depth lets the SDF floor out-scale and clip the voxels.
        baseDepth = roundHalfUp(spatialViewEnabled(cameraViewRotation) ? spatialViewDepth(worldSurface, cameraViewRotation)
            : yawedIsoDistance(worldSurface, visualYaw));
    } else {
        int originDistance = pos3DtoDistance(originScaled);
        baseDepth = cardinalShapeStoredDepth(
            surfaceD + originDistance,
            smoothMode && !smoothYaw,
            IR_SHAPE_PASS == 2,
            finiteCoverage != 0,
            sub
        );
        // Store selection is per canvas, not per camera pose. Main/entity
        // canvases reach this arm at cardinals; other canvases use the
        // cardinal-snap + faceDeform raster store at every yaw.
    }
#if IR_SHAPE_PASS == 1
    vec4 baseColor = unpackColor(shape.color);

    if ((shape.flags & FLAG_DEPTH_COLOR) != 0u) {
        // Normalize local iso-depth over the shape's *visible* iso-depth
        // range so each shape gets a full near/far gradient independent of
        // world position.  In this iso convention the camera looks from the
        // −x−y−z direction, so smaller d = x+y+z is *closer* to camera.
        // For a box of half h the front corner is d=-3h, and the visible
        // back edges sit at d=+h — a visible window [-3h, +h] of width 4h.
        // Map front → t=0 (red) and back → t=1 (blue).
        //
        // dExtent includes a +1 per-axis safety margin for the
        // lattice walk; use the unpadded view-space half-extent sum
        // (boundingHalfView) so the hue range matches the rotated
        // shape's actual iso-depth extent at any yaw.  Identical to
        // the unrotated boundingHalf sum at yaw=0.
        float dColor = pos3DtoDistance(boundingHalfView);
        float denomC = max((4.0 / 3.0) * dColor, 1.0);
        float t = clamp(
            (float(surfaceD) + dColor) / denomC, 0.0, 1.0);
        baseColor.rgb = hsvToRgb(vec3(0.66 * t, 1.0, 1.0));
    } else if ((shape.flags & FLAG_CHECKERBOARD) != 0u) {
        // Checker at EFFECTIVE-voxel (scaled-integer) granularity. As sub
        // increases (zoom or subdivision), the cube gets more cells and
        // the pattern refines — there's no collapse back to physical-voxel
        // size. Pure integer math from the iso-projection inverse so the
        // output is bit-exact across frames (no FMA flicker).
        //
        // Derivation: given scaled iso (iX, iY) and scaled depth d,
        //   6·x_scaled = 2d − 3·iX − iY
        //   6·y_scaled = 2d + 3·iX − iY
        //   6·z_scaled = 2d + 2·iY
        // Round each numerator by 6 half-away-from-zero so adjacent
        // pixels straddling 0 get symmetric cell phase.
        int iX = isoPixelRel.x;
        int iY = isoPixelRel.y;
        int d  = surfaceD;
        int nx6 = 2 * d - 3 * iX - iY;
        int ny6 = 2 * d + 3 * iX - iY;
        int nz6 = 2 * d + 2 * iY;
        int sx = (nx6 >= 0) ? (nx6 + 3) / 6 : -((-nx6 + 3) / 6);
        int sy = (ny6 >= 0) ? (ny6 + 3) / 6 : -((-ny6 + 3) / 6);
        int sz = (nz6 >= 0) ? (nz6 + 3) / 6 : -((-nz6 + 3) / 6);
        // (sx, sy, sz) is the recovered cell index in VIEW coords. Under
        // camera yaw the shape's checker pattern is in world coords (it lives
        // on the SDF, which is evaluated at the rotated point), so rotate
        // (sx, sy) by +rasterYaw to recover the world-coord cell before the
        // parity test. At cardinal rasterYaw the cos/sin table entries are
        // exactly ±1/0, so wx/wy are integer and the floor(... + 0.5) recovery
        // is bit-exact.
        int parity;
        if (yawZero || smoothYaw) {
            // Smooth-yaw keeps the view-space integer parity (the continuous
            // yaw would make the world-cell recovery non-integer / flickery);
            // the checker is cosmetic during rotation.
            parity = (sx + sy + sz) & 1;
        } else {
            float wx = yawC * float(sx) - yawS * float(sy);
            float wy = yawS * float(sx) + yawC * float(sy);
            int wxi = int(floor(wx + 0.5));
            int wyi = int(floor(wy + 0.5));
            parity = (wxi + wyi + sz) & 1;
        }
        if (parity != 0) {
            baseColor.rgb *= 0.55;
        }
    }

    // Shape ids are 32-bit; descriptor bits 23:16 carry the BODY factor.
    const uvec2 packedEntityId = encodeEntityIdAnalyticSurface(encodeEntityIdFogBody(
        uvec2(shape.entityId, 0u),
        (shape.flags & FLAG_FOG_BODY) != 0u,
        (shape.flags >> 16u) & 0xFFu
    ));

#endif
#if IR_SHAPE_PASS == 1 || IR_SHAPE_PASS == 3
    bool xrayOccluded = (shape.flags & FLAG_XRAY_OCCLUDED) != 0u;
#endif

    for (int face = 0; face < 3; face++) {
        int depthEncoded = encodeDepthWithFace(
            baseDepth, boxFaceSlot >= 0 ? boxFaceSlot : face);
        // mat2 D = faceDeformationMatrix(face, residualYaw) applied to the
        // un-yawed iso-pixel offset. Identity at residualYaw==0; otherwise
        // deforms the trixel pair geometrically. Smooth-yaw emits the
        // un-deformed 2x3 diamond: the continuous center reposition + continuous
        // surface query already place the silhouette, and the analytical surface
        // fills both parities densely so the gather de-tiles it without seams.
        mat2 D = smoothYaw
            ? mat2(1.0, 0.0, 0.0, 1.0)
            : mat2(faceDeform[face].xy, faceDeform[face].zw);

        for (int subPixel = 0; subPixel < 2; subPixel++) {
            ivec2 offset = roundHalfUp(D * vec2(faceOffset_2x3(face, subPixel)));
            ivec2 canvasPixel = baseCanvasPixel + offset;

            if (!isInsideCanvas(canvasPixel, canvasSize)) continue;

            const uint linearIndex = uint(canvasPixel.y) * uint(canvasSize.x) + uint(canvasPixel.x);
            const uint sampleOwner = ((uint(tileIdx) * 64u + gl_LocalInvocationIndex) * 3u + uint(face)) * 2u + uint(subPixel);
#if IR_SHAPE_PASS == 3
            {
                int stored = imageLoad(triangleCanvasDistances, canvasPixel).r;
                if (depthEncoded == stored) {
                    atomicMin(sampleOwners[linearIndex], sampleOwner);
                } else if (xrayOccluded && depthEncoded > stored) {
                    atomicMin(sampleOwners[linearIndex], sampleOwner | kXrayCandidateBit);
                }
            }
#elif IR_SHAPE_PASS != 1
            {
                imageAtomicMin(triangleCanvasDistances, canvasPixel,
                               depthEncoded);
            }
#else
            {
                int stored = imageLoad(triangleCanvasDistances,
                                       canvasPixel).x;
                if (depthEncoded == stored && sampleOwner == sampleOwners[linearIndex]) {
                    imageStore(triangleCanvasColors, canvasPixel, baseColor);
                    imageStore(triangleCanvasEntityIds, canvasPixel,
                               uvec4(packedEntityId, 0u, 0u));
                } else if (xrayOccluded && depthEncoded > stored &&
                           (sampleOwner | kXrayCandidateBit) == sampleOwners[linearIndex]) {
                    // The elected candidate is this pixel's only writer: a
                    // candidate key is elected only where no sample owns the
                    // pixel, so its load reads content drawn before the
                    // shape stage and never races an owner's store.
                    vec4 existing = imageLoad(triangleCanvasColors,
                                              canvasPixel);
                    vec3 blended = mix(existing.rgb, baseColor.rgb,
                                       kXrayOccludedAlpha);
                    imageStore(triangleCanvasColors, canvasPixel,
                               vec4(blended, existing.a));
                    // Deliberately do not write entity id: picking should
                    // still resolve to the occluder, not the silhouette.
                }
            }
#endif
        }
    }
}
