#include "ir_iso_common.metal"
#include "ir_constants.metal"
#include "ir_sdf_common.metal"
#include "ir_shape_data.metal"
#include "ir_shape_sun_ray.metal"
#if IR_SHAPE_PASS == 2
#include "ir_fog_shadow_caster.metal"
#endif

// Mirrors shaders/c_shapes_to_trixel_body.glsl.

constant uint FLAG_HOLLOW       = 1u;
constant uint FLAG_VISIBLE      = 8u;
constant uint FLAG_FOG_BODY = 16u;
constant uint FLAG_XRAY_OCCLUDED = 128u;

// X-ray silhouette intensity. On a pixel no sample of this submission owns,
// pass 1 blends the elected occluded SHAPE_FLAG_XRAY_OCCLUDED sample over
// the canvas pixel at this alpha, so the shape reads as a faint silhouette
// through content drawn before the shape stage.
constant float kXrayOccludedAlpha = 0.25;

// An occluded x-ray sample contends for its pixel under its owner key with
// this bit set. Every owner key has the bit clear, so a sample at the stored
// depth outranks every candidate, and no candidate equals the cleared word
// 0xFFFFFFFF. The CPU side asserts the key range that keeps the bit free.
constant uint kXrayCandidateBit = 0x80000000u;

// FP→int snap guard for analytical depth solvers. dEntry/dIntExit are
// FMA-reordered across GPU scheduling, so a mathematically-integer entry
// of 5.0 can arrive as 4.9999999 or 5.0000001 on different frames, and
// ceil() flips between 5 and 6 → ±1 surfaceD jitter → static-scene flicker
// along shape silhouettes and checker cell boundaries. Biasing the ceil
// input by a small negative epsilon collapses both noise neighborhoods
// into the same integer output.
constant float kCeilBiasEpsilon = 1.0e-3;
inline int stableCeilToInt(float x) {
    return int(ceil(x - kCeilBiasEpsilon));
}
// SDF carve-threshold jitter guard. The "sdf <= 0.5" carve test flips
// in/out on FMA noise when the evaluated SDF lands exactly at ±0.5.
// Biasing thresholds outward makes borderline voxels consistently included
// across frames, eliminating parity flips on checker cells on a surface-d
// boundary.
constant float kSdfBiasEpsilon = 1.0e-3;

inline float3 hsvToRgb(float3 c) {
    const float4 K = float4(1.0, 2.0 / 3.0, 1.0 / 3.0, 3.0);
    const float3 p = abs(fract(c.xxx + K.xyz) * 6.0 - K.www);
    return c.z * mix(K.xxx, clamp(p - K.xxx, 0.0, 1.0), c.y);
}

inline bool boxSlabIntersect(
    float isoX,
    float isoY,
    float3 hExt,
    thread float& dEntry,
    thread float& dExit
) {
    const float dxLo = (-6.0 * hExt.x + 3.0 * isoX + isoY) * 0.5;
    const float dxHi = ( 6.0 * hExt.x + 3.0 * isoX + isoY) * 0.5;
    const float dyLo = (-6.0 * hExt.y - 3.0 * isoX + isoY) * 0.5;
    const float dyHi = ( 6.0 * hExt.y - 3.0 * isoX + isoY) * 0.5;
    const float dzLo = -3.0 * hExt.z - isoY;
    const float dzHi =  3.0 * hExt.z - isoY;

    dEntry = max(dxLo, max(dyLo, dzLo));
    dExit  = min(dxHi, min(dyHi, dzHi));
    return dEntry <= dExit;
}

inline void zSlabInterval(
    float isoY,
    float hZ,
    thread float& dLo,
    thread float& dHi
) {
    dLo = -3.0 * hZ - isoY;
    dHi =  3.0 * hZ - isoY;
}

inline bool circleDepthInterval(
    float isoX,
    float isoY,
    float R,
    thread float& dLo,
    thread float& dHi
) {
    const float disc = 18.0 * R * R - 9.0 * isoX * isoX;
    if (disc < 0.0) {
        return false;
    }
    const float halfRange = sqrt(disc);
    dLo = (isoY - halfRange) * 0.5;
    dHi = (isoY + halfRange) * 0.5;
    return true;
}

// Yaw-aware box slab. pLocal_i(d) = a_i*d + b_i in shape-local coords, with
// pLocal = R_z(+yaw) . pView. z-axis is rotation-invariant under z-yaw.
inline bool boxSlabIntersectYaw(
    int2 isoRel,
    float3 hExt,
    float yawC,
    float yawS,
    thread float& dEntry,
    thread float& dExit
) {
    float3 entryNormal;
    return boxSurfaceIntervalYaw(float(isoRel.x), float(isoRel.y), hExt,
                                 yawC, yawS, dEntry, dExit, entryNormal);
}

// Transform pView (view space) to pLocal (shape-local). Camera yaws by
// +yaw around +Z so world appears rotated by -yaw from view's POV; the
// inverse R_z(+yaw) rotates back to shape-local coords.
inline float3 viewToLocalYaw(float3 pView, float yawC, float yawS) {
    return float3(yawC * pView.x - yawS * pView.y,
                  yawS * pView.x + yawC * pView.y,
                  pView.z);
}

inline int boxDepthIntersect(int2 isoRel, float3 halfExtents, bool hollow) {
    const float isoX = float(isoRel.x);
    const float isoY = float(isoRel.y);

    float dEntry, dExit;
    if (!boxSlabIntersect(isoX, isoY, halfExtents + float3(0.5), dEntry, dExit)) {
        return kInvalidDepth;
    }

    if (!hollow) {
        int candidate = stableCeilToInt(dEntry);
        if (float(candidate) > dExit) {
            return kInvalidDepth;
        }
        const float3 p = isoToLocal3D(isoRel, float(candidate));
        if (sdfBox(p, halfExtents) <= 0.5 + kSdfBiasEpsilon) {
            return candidate;
        }
        if (float(candidate + 1) <= dExit) {
            return candidate + 1;
        }
        return kInvalidDepth;
    }

    const float3 hInt = halfExtents - float3(0.5);
    float dIntEntry = 1.0;
    float dIntExit = 0.0;
    if (hInt.x > 0.0 && hInt.y > 0.0 && hInt.z > 0.0) {
        boxSlabIntersect(isoX, isoY, hInt, dIntEntry, dIntExit);
    }

    int candidate = stableCeilToInt(dEntry);
    if (float(candidate) > dExit) {
        return kInvalidDepth;
    }
    if (dIntEntry > dIntExit || float(candidate) <= dIntEntry) {
        return candidate;
    }
    candidate = stableCeilToInt(dIntExit);
    if (float(candidate) <= dExit) {
        return candidate;
    }
    return kInvalidDepth;
}

// Yaw-aware box depth intersection. Same structure as boxDepthIntersect, but
// the slab and SDF eval are evaluated in shape-local coords (after rotating
// pView by R_z(+yaw)). At yaw=0 the formulas collapse to the unrotated path.
inline int boxDepthIntersectYaw(
    int2 isoRel,
    float3 halfExtents,
    bool hollow,
    float yawC,
    float yawS
) {
    float dEntry, dExit;
    if (!boxSlabIntersectYaw(isoRel, halfExtents + float3(0.5),
                             yawC, yawS, dEntry, dExit)) {
        return kInvalidDepth;
    }

    if (!hollow) {
        int candidate = stableCeilToInt(dEntry);
        if (float(candidate) > dExit) {
            return kInvalidDepth;
        }
        const float3 pLocal = viewToLocalYaw(
            isoToLocal3D(isoRel, float(candidate)), yawC, yawS);
        if (sdfBox(pLocal, halfExtents) <= 0.5 + kSdfBiasEpsilon) {
            return candidate;
        }
        if (float(candidate + 1) <= dExit) {
            return candidate + 1;
        }
        return kInvalidDepth;
    }

    const float3 hInt = halfExtents - float3(0.5);
    float dIntEntry = 1.0;
    float dIntExit = 0.0;
    if (hInt.x > 0.0 && hInt.y > 0.0 && hInt.z > 0.0) {
        boxSlabIntersectYaw(isoRel, hInt, yawC, yawS, dIntEntry, dIntExit);
    }

    int candidate = stableCeilToInt(dEntry);
    if (float(candidate) > dExit) {
        return kInvalidDepth;
    }
    if (dIntEntry > dIntExit || float(candidate) <= dIntEntry) {
        return candidate;
    }
    candidate = stableCeilToInt(dIntExit);
    if (float(candidate) <= dExit) {
        return candidate;
    }
    return kInvalidDepth;
}

inline int sphereDepthIntersect(int2 isoRel, float radius, bool hollow) {
    const float R = radius + 0.5;
    const float3 p0 = isoToLocal3D(isoRel, 0.0);
    const float tClosest = -pos3DtoDistance(p0);
    const float3 pClosest = isoToLocal3D(isoRel, tClosest);
    const float perpDistSq = dot(pClosest, pClosest);

    if (perpDistSq > R * R) {
        return kInvalidDepth;
    }

    const float halfChord = sqrt(3.0 * (R * R - perpDistSq));
    const float tEntry = tClosest - halfChord;
    const float tExit  = tClosest + halfChord;

    if (!hollow) {
        int candidate = stableCeilToInt(tEntry);
        if (float(candidate) > tExit) {
            return kInvalidDepth;
        }
        const float3 p = isoToLocal3D(isoRel, float(candidate));
        if (sdfSphere(p, radius) <= 0.5 + kSdfBiasEpsilon) {
            return candidate;
        }
        if (float(candidate + 1) <= tExit) {
            return candidate + 1;
        }
        return kInvalidDepth;
    }

    const float Rint = radius - 0.5;
    float tIntEntry = tExit + 1.0;
    float tIntExit = tEntry - 1.0;
    if (Rint > 0.0 && perpDistSq <= Rint * Rint) {
        const float intHalfChord = sqrt(3.0 * (Rint * Rint - perpDistSq));
        tIntEntry = tClosest - intHalfChord;
        tIntExit  = tClosest + intHalfChord;
    }

    const int entryBase = stableCeilToInt(tEntry);
    for (int i = 0; i < 2; ++i) {
        const int candidate = entryBase + i;
        if (float(candidate) > min(tIntEntry, tExit)) {
            break;
        }
        const float3 p = isoToLocal3D(isoRel, float(candidate));
        const float sdf = sdfSphere(p, radius);
        if (sdf <= 0.5 + kSdfBiasEpsilon && sdf >= -0.5 - kSdfBiasEpsilon) {
            return candidate;
        }
    }
    const int exitBase = stableCeilToInt(tIntExit);
    for (int i = 0; i < 2; ++i) {
        const int candidate = exitBase + i;
        if (float(candidate) > tExit) {
            break;
        }
        const float3 p = isoToLocal3D(isoRel, float(candidate));
        const float sdf = sdfSphere(p, radius);
        if (sdf <= 0.5 + kSdfBiasEpsilon && sdf >= -0.5 - kSdfBiasEpsilon) {
            return candidate;
        }
    }
    return kInvalidDepth;
}

inline int cylinderDepthIntersect(
    int2 isoRel,
    float radius,
    float halfHeight,
    bool hollow
) {
    const float isoX = float(isoRel.x);
    const float isoY = float(isoRel.y);

    float dCircLo, dCircHi;
    if (!circleDepthInterval(isoX, isoY, radius + 0.5, dCircLo, dCircHi)) {
        return kInvalidDepth;
    }
    float dZLo, dZHi;
    zSlabInterval(isoY, halfHeight + 0.5, dZLo, dZHi);

    const float dEntry = max(dCircLo, dZLo);
    const float dExit  = min(dCircHi, dZHi);
    if (dEntry > dExit) {
        return kInvalidDepth;
    }

    if (!hollow) {
        int candidate = stableCeilToInt(dEntry);
        if (float(candidate) > dExit) {
            return kInvalidDepth;
        }
        const float3 p = isoToLocal3D(isoRel, float(candidate));
        if (sdfCylinder(p, radius, halfHeight) <= 0.5 + kSdfBiasEpsilon) {
            return candidate;
        }
        if (float(candidate + 1) <= dExit) {
            return candidate + 1;
        }
        return kInvalidDepth;
    }

    const float Rint = radius - 0.5;
    const float Hint = halfHeight - 0.5;
    float dIntEntry = dExit + 1.0;
    float dIntExit = dEntry - 1.0;
    if (Rint > 0.0 && Hint > 0.0) {
        float diCircLo, diCircHi;
        if (circleDepthInterval(isoX, isoY, Rint, diCircLo, diCircHi)) {
            float diZLo, diZHi;
            zSlabInterval(isoY, Hint, diZLo, diZHi);
            dIntEntry = max(diCircLo, diZLo);
            dIntExit  = min(diCircHi, diZHi);
        }
    }

    const int entryBase = stableCeilToInt(dEntry);
    for (int i = 0; i < 2; ++i) {
        const int candidate = entryBase + i;
        if (float(candidate) > min(dIntEntry, dExit)) {
            break;
        }
        const float3 p = isoToLocal3D(isoRel, float(candidate));
        const float sdf = sdfCylinder(p, radius, halfHeight);
        if (sdf <= 0.5 + kSdfBiasEpsilon && sdf >= -0.5 - kSdfBiasEpsilon) {
            return candidate;
        }
    }
    const int exitBase = stableCeilToInt(dIntExit);
    for (int i = 0; i < 2; ++i) {
        const int candidate = exitBase + i;
        if (float(candidate) > dExit) {
            break;
        }
        const float3 p = isoToLocal3D(isoRel, float(candidate));
        const float sdf = sdfCylinder(p, radius, halfHeight);
        if (sdf <= 0.5 + kSdfBiasEpsilon && sdf >= -0.5 - kSdfBiasEpsilon) {
            return candidate;
        }
    }
    return kInvalidDepth;
}

inline int ellipsoidDepthIntersect(int2 isoRel, float3 radii, bool hollow) {
    const float isoX = float(isoRel.x);
    const float isoY = float(isoRel.y);

    const float3 R = radii + float3(0.5);
    const float ax = 1.0 / (3.0 * R.x);
    const float bx = (-3.0 * isoX - isoY) / (6.0 * R.x);
    const float ay = 1.0 / (3.0 * R.y);
    const float by = (3.0 * isoX - isoY) / (6.0 * R.y);
    const float az = 1.0 / (3.0 * R.z);
    const float bz = isoY / (3.0 * R.z);

    const float A = ax * ax + ay * ay + az * az;
    const float B = 2.0 * (ax * bx + ay * by + az * bz);
    const float C = bx * bx + by * by + bz * bz - 1.0;

    const float disc = B * B - 4.0 * A * C;
    if (disc < 0.0) {
        return kInvalidDepth;
    }

    const float sqrtDisc = sqrt(disc);
    const float inv2A = 0.5 / A;
    const float dEntry = (-B - sqrtDisc) * inv2A;
    const float dExit  = (-B + sqrtDisc) * inv2A;

    if (!hollow) {
        const int entryBase = stableCeilToInt(dEntry);
        for (int i = 0; i < 3; ++i) {
            const int candidate = entryBase + i;
            if (float(candidate) > dExit) {
                return kInvalidDepth;
            }
            const float3 p = isoToLocal3D(isoRel, float(candidate));
            if (sdfEllipsoid(p, radii) <= 0.5 + kSdfBiasEpsilon) {
                return candidate;
            }
        }
        return kInvalidDepth;
    }

    const float3 Rint = radii - float3(0.5);
    float dIntEntry = dExit + 1.0;
    float dIntExit = dEntry - 1.0;
    if (Rint.x > 0.0 && Rint.y > 0.0 && Rint.z > 0.0) {
        const float iax = 1.0 / (3.0 * Rint.x);
        const float ibx = (-3.0 * isoX - isoY) / (6.0 * Rint.x);
        const float iay = 1.0 / (3.0 * Rint.y);
        const float iby = (3.0 * isoX - isoY) / (6.0 * Rint.y);
        const float iaz = 1.0 / (3.0 * Rint.z);
        const float ibz = isoY / (3.0 * Rint.z);

        const float iA = iax * iax + iay * iay + iaz * iaz;
        const float iB = 2.0 * (iax * ibx + iay * iby + iaz * ibz);
        const float iC = ibx * ibx + iby * iby + ibz * ibz - 1.0;

        const float iDisc = iB * iB - 4.0 * iA * iC;
        if (iDisc >= 0.0) {
            const float iSqrt = sqrt(iDisc);
            const float iInv2A = 0.5 / iA;
            dIntEntry = (-iB - iSqrt) * iInv2A;
            dIntExit  = (-iB + iSqrt) * iInv2A;
        }
    }

    const int entryBase = stableCeilToInt(dEntry);
    for (int i = 0; i < 3; ++i) {
        const int candidate = entryBase + i;
        if (float(candidate) > min(dIntEntry, dExit)) {
            break;
        }
        const float3 p = isoToLocal3D(isoRel, float(candidate));
        const float sdf = sdfEllipsoid(p, radii);
        if (sdf <= 0.5 + kSdfBiasEpsilon && sdf >= -0.5 - kSdfBiasEpsilon) {
            return candidate;
        }
    }
    const int exitBase = stableCeilToInt(dIntExit);
    for (int i = 0; i < 3; ++i) {
        const int candidate = exitBase + i;
        if (float(candidate) > dExit) {
            break;
        }
        const float3 p = isoToLocal3D(isoRel, float(candidate));
        const float sdf = sdfEllipsoid(p, radii);
        if (sdf <= 0.5 + kSdfBiasEpsilon && sdf >= -0.5 - kSdfBiasEpsilon) {
            return candidate;
        }
    }
    return kInvalidDepth;
}

// Yaw-aware ellipsoid depth intersection. Each axis's pLocal_i(d) = a_i*d+b_i
// is scaled by 1/R_i to feed the same |q|^2 = 1 quadratic in d as the
// unrotated path. The per-axis numerators are independent of R, so the outer
// shell (R = radii + 0.5) and inner shell (R = radii - 0.5) reuse them. At
// yaw=0 the per-axis (a, b) collapse to the unrotated formulas exactly.
inline int ellipsoidDepthIntersectYaw(
    int2 isoRel,
    float3 radii,
    bool hollow,
    float yawC,
    float yawS
) {
    const float iX = float(isoRel.x);
    const float iY = float(isoRel.y);

    const float3 aNum = float3((yawC - yawS) / 3.0,
                               (yawC + yawS) / 3.0,
                               1.0 / 3.0);
    const float3 bNum = float3(-(yawC + yawS) * 0.5 * iX - (yawC - yawS) * iY / 6.0,
                                (yawC - yawS) * 0.5 * iX - (yawC + yawS) * iY / 6.0,
                                iY / 3.0);

    const float3 R = radii + float3(0.5);
    const float3 a = aNum / R;
    const float3 b = bNum / R;

    const float A = dot(a, a);
    const float B = 2.0 * dot(a, b);
    const float C = dot(b, b) - 1.0;

    const float disc = B * B - 4.0 * A * C;
    if (disc < 0.0) {
        return kInvalidDepth;
    }

    const float sqrtDisc = sqrt(disc);
    const float inv2A = 0.5 / A;
    const float dEntry = (-B - sqrtDisc) * inv2A;
    const float dExit  = (-B + sqrtDisc) * inv2A;

    if (!hollow) {
        const int entryBase = stableCeilToInt(dEntry);
        for (int i = 0; i < 3; ++i) {
            const int candidate = entryBase + i;
            if (float(candidate) > dExit) {
                return kInvalidDepth;
            }
            const float3 pLocal = viewToLocalYaw(
                isoToLocal3D(isoRel, float(candidate)), yawC, yawS);
            if (sdfEllipsoid(pLocal, radii) <= 0.5 + kSdfBiasEpsilon) {
                return candidate;
            }
        }
        return kInvalidDepth;
    }

    const float3 Rint = radii - float3(0.5);
    float dIntEntry = dExit + 1.0;
    float dIntExit = dEntry - 1.0;
    if (Rint.x > 0.0 && Rint.y > 0.0 && Rint.z > 0.0) {
        const float3 ia = aNum / Rint;
        const float3 ib = bNum / Rint;

        const float iA = dot(ia, ia);
        const float iB = 2.0 * dot(ia, ib);
        const float iC = dot(ib, ib) - 1.0;

        const float iDisc = iB * iB - 4.0 * iA * iC;
        if (iDisc >= 0.0) {
            const float iSqrt = sqrt(iDisc);
            const float iInv2A = 0.5 / iA;
            dIntEntry = (-iB - iSqrt) * iInv2A;
            dIntExit  = (-iB + iSqrt) * iInv2A;
        }
    }

    const int entryBase = stableCeilToInt(dEntry);
    for (int i = 0; i < 3; ++i) {
        const int candidate = entryBase + i;
        if (float(candidate) > min(dIntEntry, dExit)) {
            break;
        }
        const float3 pLocal = viewToLocalYaw(
            isoToLocal3D(isoRel, float(candidate)), yawC, yawS);
        const float sdf = sdfEllipsoid(pLocal, radii);
        if (sdf <= 0.5 + kSdfBiasEpsilon && sdf >= -0.5 - kSdfBiasEpsilon) {
            return candidate;
        }
    }
    const int exitBase = stableCeilToInt(dIntExit);
    for (int i = 0; i < 3; ++i) {
        const int candidate = exitBase + i;
        if (float(candidate) > dExit) {
            break;
        }
        const float3 pLocal = viewToLocalYaw(
            isoToLocal3D(isoRel, float(candidate)), yawC, yawS);
        const float sdf = sdfEllipsoid(pLocal, radii);
        if (sdf <= 0.5 + kSdfBiasEpsilon && sdf >= -0.5 - kSdfBiasEpsilon) {
            return candidate;
        }
    }
    return kInvalidDepth;
}

inline int generalDepthSearch(
    int2 isoRel,
    uint shapeType,
    float4 params,
    bool hollow,
    float dExtent
) {
    const int dMin = int(floor(-dExtent));
    const int dMax = int(ceil(dExtent));
    for (int d = dMin; d <= dMax; d += 1) {
        const float3 p = isoToLocal3D(isoRel, float(d));
        const float sdf = evaluateSDF(p, shapeType, params);
        if (sdf <= 0.5 + kSdfBiasEpsilon &&
            (!hollow || sdf >= -0.5 - kSdfBiasEpsilon)) {
            return d;
        }
    }
    return kInvalidDepth;
}

// Yaw-aware general SDF depth search for shape types without an O(1)
// analytical path (cone, torus, curved_panel). Mirrors the GLSL counterpart
// in c_shapes_to_trixel_body.glsl. The iso projection is fixed in view space, but
// the SDF's local frame is world-aligned. Camera yaw rotates the world by
// -yaw from the view's POV, so the world-local query point is the view-local
// point rotated by +yaw around Z.
inline int generalDepthSearchYaw(
    int2 isoRel,
    uint shapeType,
    float4 params,
    bool hollow,
    float dExtent,
    float yawC,
    float yawS
) {
    const int dMin = int(floor(-dExtent));
    const int dMax = int(ceil(dExtent));
    for (int d = dMin; d <= dMax; d += 1) {
        const float3 pView = isoToLocal3D(isoRel, float(d));
        const float3 p = float3(yawC * pView.x - yawS * pView.y,
                                yawS * pView.x + yawC * pView.y,
                                pView.z);
        const float sdf = evaluateSDF(p, shapeType, params);
        if (sdf <= 0.5 + kSdfBiasEpsilon &&
            (!hollow || sdf >= -0.5 - kSdfBiasEpsilon)) {
            return d;
        }
    }
    return kInvalidDepth;
}

// Entity-rotation-aware general SDF depth search. Composes camera Z-yaw with
// an arbitrary per-entity quaternion rotation.
inline int generalDepthSearchEntityRot(
    int2 isoRel,
    uint shapeType,
    float4 params,
    bool hollow,
    float dExtent,
    float yawC,
    float yawS,
    float4 entityRot
) {
    const int dMin = int(floor(-dExtent));
    const int dMax = int(ceil(dExtent));
    for (int d = dMin; d <= dMax; d += 1) {
        const float3 pView = isoToLocal3D(isoRel, float(d));
        const float3 pWorld = float3(yawC * pView.x - yawS * pView.y,
                                     yawS * pView.x + yawC * pView.y,
                                     pView.z);
        const float3 p = rotateByInverseQuat(pWorld, entityRot);
        const float sdf = evaluateSDF(p, shapeType, params);
        if (sdf <= 0.5 + kSdfBiasEpsilon &&
            (!hollow || sdf >= -0.5 - kSdfBiasEpsilon)) {
            return d;
        }
    }
    return kInvalidDepth;
}

inline int spatialSurfaceDepth(int2 isoRel, uint shapeType, float4 params, bool hollow,
                               float dExtent, float4 viewRotation, float4 entityRotation) {
    float3 origin = rotateByInverseQuat(rotateByQuat(isoToLocal3D(isoRel, 0.0), viewRotation), entityRotation);
    float3 direction = rotateByInverseQuat(rotateByQuat(normalize(float3(1.0)), viewRotation), entityRotation);
    float nearDepth = -dExtent / sqrt(3.0);
    float farDepth = dExtent / sqrt(3.0);
    if (!hollow && shapeType == SHAPE_BOX) {
        float3 extent = params.xyz * 0.5 + float3(0.5);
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
        float3 local = rotateByInverseQuat(rotateByQuat(isoToLocal3D(isoRel, float(depth)),
                                                    viewRotation), entityRotation);
        float distance = evaluateSDF(local, shapeType, params);
        if (distance <= 0.5 + kSdfBiasEpsilon &&
            (!hollow || distance >= -0.5 - kSdfBiasEpsilon)) return depth;
    }
    return kInvalidDepth;
}

// Snap-mode lattice walk. At sub=1 the analytical SDF entry point isn't on
// the integer lattice, which can miss the true front-most voxel; the walk
// over the (isoX + isoY) even sublattice in steps of 3 along the iso column
// matches CPU voxel-pool carving exactly.
//
// rasterYaw is always an exact multiple of pi/2, and R_z(+rasterYaw)
// maps integer voxels to integer voxels — so the iso lattice still
// aligns with world voxels at any cardinal yaw, and the recovered view-space
// integer voxel rotated into shape-local (= world) coords is still a lattice
// voxel. At cardinalIndex==0 the rotation is identity and the body collapses
// to the bit-exact integer-only yaw=0 walk.
inline int snapLatticeWalk(
    int2 isoPixelRel,
    uint shapeType,
    float4 paramsScaled,
    float dExtent,
    int cardinalIndex
) {
    if (((isoPixelRel.x + isoPixelRel.y) & 1) != 0) {
        return kInvalidDepth;
    }
    const int isoY = isoPixelRel.y;
    const int dMin = int(floor(-dExtent)) - 3;
    const int dMax = int(ceil(dExtent)) + 3;
    const int rem = ((dMin + isoY) % 3 + 3) % 3;
    const int dStart = dMin + ((3 - rem) % 3);
    for (int d = dStart; d <= dMax; d += 3) {
        const float3 p = isoToLocal3D(isoPixelRel, float(d));
        const int3 voxelPos = roundHalfUp(p);
        const int2 projected = pos3DtoPos2DIso(voxelPos);
        if (projected.x != isoPixelRel.x || projected.y != isoPixelRel.y) {
            continue;
        }
        // voxelPos lives in VIEW frame; the SDF is parametric in shape-local
        // (= world) coords. R_z(+rasterYaw) is integer-valued at cardinal
        // yaws, so the rotated point is still a lattice voxel.
        const int3 voxelLocal = rotateCardinalZInvI(voxelPos, cardinalIndex);
        if (evaluateSDF(float3(voxelLocal), shapeType, paramsScaled) <= 0.5) {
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
inline int snapLatticeWalkYawed(
    int2 isoPixelRel,
    uint shapeType,
    float4 paramsScaled,
    float dExtent,
    float yawC,
    float yawS,
    bool hollow
) {
    if (((isoPixelRel.x + isoPixelRel.y) & 1) != 0) {
        return kInvalidDepth;
    }
    const int isoY = isoPixelRel.y;
    const int dMin = int(floor(-dExtent)) - 3;
    const int dMax = int(ceil(dExtent)) + 3;
    const int rem = ((dMin + isoY) % 3 + 3) % 3;
    const int dStart = dMin + ((3 - rem) % 3);
    for (int d = dStart; d <= dMax; d += 3) {
        const float3 p = isoToLocal3D(isoPixelRel, float(d));
        const int3 voxelPos = roundHalfUp(p);
        const int2 projected = pos3DtoPos2DIso(voxelPos);
        if (projected.x != isoPixelRel.x || projected.y != isoPixelRel.y) {
            continue;
        }
        const float3 v = float3(voxelPos);
        const float3 voxelLocal = float3(yawC * v.x - yawS * v.y, yawS * v.x + yawC * v.y, v.z);
        const float sdf = evaluateSDF(voxelLocal, shapeType, paramsScaled);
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
inline int findSurfaceDepth(
    int2 isoRel,
    uint shapeType,
    float4 params,
    uint flags,
    float dExtent,
    float yawC,
    float yawS
) {
    const bool hollow = (flags & FLAG_HOLLOW) != 0u;
    const float3 halfSize = params.xyz * 0.5;
    const bool yawZero = (yawC == 1.0 && yawS == 0.0);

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

// Mirrors shapeBoxFaceSlot in c_shapes_to_trixel_body.glsl: the slot of the
// box face the sample's view ray enters through, mapped to the store canvas's
// cardinal slot order; -1 on a slab miss keeps the per-diamond slots.
inline int shapeBoxFaceSlot(
    int2 isoRel,
    float3 halfSize,
    float yawC,
    float yawS,
    int cardinalIndex
) {
    float dEntry;
    float dExit;
    float3 entryNormal;
    if (!boxSurfaceIntervalYaw(float(isoRel.x), float(isoRel.y),
                               halfSize + float3(0.5), yawC, yawS,
                               dEntry, dExit, entryNormal)) {
        return -1;
    }
    if (entryNormal.z != 0.0) return 2;
    const int axis = (entryNormal.x != 0.0) ? 0 : 1;
    return ((cardinalIndex & 1) != 0) ? 1 - axis : axis;
}

kernel void IR_SHAPE_KERNEL_NAME(
    constant ShapeProjectionData& frameData [[buffer(23)]],
#if IR_SHAPE_PASS == 2
    constant FogShadowObserverData& fogObservers [[buffer(27)]],
    texture2d<uint, access::read> fogShadowWindow [[texture(4)]],
#endif
    device const ShapeDescriptor* shapes [[buffer(20)]],
    device const ShapeTileDescriptor* tiles [[buffer(30)]],
    device atomic_int* distanceScratch [[buffer(16)]],
    device atomic_uint* sampleOwners [[buffer(22)]],
    // `triangleCanvasColors` is read+write (not write-only) so the
    // SHAPE_FLAG_XRAY_OCCLUDED branch in pass 1 can load the existing
    // pixel and blend the elected occluded sample's color on top at reduced
    // alpha.
    texture2d<float, access::read_write> triangleCanvasColors [[texture(0)]],
    texture2d<int, access::write> triangleCanvasDistances [[texture(1)]],
    texture2d<uint, access::write> triangleCanvasEntityIds [[texture(2)]],
    uint3 groupId [[threadgroup_position_in_grid]],
    uint3 localId [[thread_position_in_threadgroup]]
) {
    const uint tileIdx = groupId.x + groupId.y * uint(frameData.tileGridX);
    const ShapeTileDescriptor tile = tiles[tileIdx];
    const int shapeIndex = tile.shapeIndex;
    if (shapeIndex < 0) return;
    const int2 isoOrigin = tile.tileIsoOrigin;
    const ShapeDescriptor shape = shapes[shapeIndex];
#if IR_SHAPE_PASS == 2
    if (shape.shapeType == SHAPE_BOX ||
        shapeUsesSunRay(shape, frameData.voxelRenderOptions, frameData.smoothYawEnabled, frameData.latticeShapes)) return;
#endif

    // Cardinal-snap Z-yaw. Mirrors the GLSL shader in c_shapes_to_trixel_body.glsl.
    // The cardinal path rasterizes at rasterYaw (the multiple of pi/2 nearest
    // visualYaw) so its output lines up trixel-for-trixel with the voxel pool's
    // cardinal-snap raster; continuous yaw is recovered geometrically via
    // faceDeform[]. The cos/sin table is bit-exact at cardinal yaws, unlike
    // cos(rasterYaw), which drifts by ULP from an exact pi/2 multiple after the
    // UBO upload. At cardinalIndex==0 the rotation is identity and every line
    // below collapses to the integer-only yaw=0 path.
    const int cardinalIndex = rasterYawCardinalIndex(frameData.rasterYaw);
    const float2 cardinalCosSin = cardinalYawCosSin(cardinalIndex);
    // Smooth camera Z-yaw: the SDF rotates by the full continuous visualYaw
    // (cardinal snap + residual) instead of snapping to rasterYaw + faceDeform.
    // The shape center repositions continuously (pos3DtoPos2DIsoYawed) and the
    // surface query rotates by the continuous yaw, so shapes glide between
    // cardinals alongside the per-axis voxel canvases.
    const bool smoothYaw = (frameData.smoothYawEnabled != 0);
    const float yawC = smoothYaw ? cos(frameData.visualYaw) : cardinalCosSin.x;
    const float yawS = smoothYaw ? sin(frameData.visualYaw) : cardinalCosSin.y;
    const bool yawZero = (!smoothYaw) && (cardinalIndex == 0);

    const float3 worldPos = shape.worldPosition.xyz;
    // viewPos = R_z(-yaw) · worldPos. Camera yaws by +yaw, so world coords
    // appear rotated by -yaw from the view's POV.
    const float3 viewPos = spatialViewEnabled(frameData.cameraViewRotation) ? rotateByInverseQuat(worldPos, frameData.cameraViewRotation) : yawZero
        ? worldPos
        : float3( yawC * worldPos.x + yawS * worldPos.y,
                 -yawS * worldPos.x + yawC * worldPos.y,
                  worldPos.z);
    const int3 origin = roundHalfUp(viewPos);

    const int renderMode = frameData.voxelRenderOptions.x;
    const int subdivisions = max(frameData.voxelRenderOptions.y, 1);
    // Smooth mode degenerates to snap when there is nothing to smooth.  At
    // sub == 1 the analytical path would paint a 2x3 diamond at every iso
    // pixel (both parities), producing overlapping diamonds that alias into
    // the voxel-pool tiling.  Route sub==1 through the exact lattice walk
    // used by snap mode so shapes at minimum zoom match C_VoxelSetNew output
    // trixel-for-trixel.
    const bool smoothMode = (renderMode != 0) && (subdivisions > 1);
    const int sub = smoothMode ? subdivisions : 1;
    // A lattice shape under smooth yaw keeps the cardinal-style cell origin,
    // depth and emit; only its SDF query turns with the camera.
    const bool latticeWalk = smoothYaw && !smoothMode && (frameData.latticeShapes != 0);

    const int3 originScaled = origin * sub;
    const float3 effectiveSize = (shape.shapeType == SHAPE_BOX)
        ? shape.params.xyz - 1.0
        : shape.params.xyz;
    const float4 paramsScaled =
        float4(effectiveSize * float(sub), shape.params.w);

    float3 boundingHalf;
    const uint st = shape.shapeType;
    if (st == SHAPE_SPHERE) {
        boundingHalf = float3(paramsScaled.x);
    } else if (st == SHAPE_CYLINDER || st == SHAPE_CONE) {
        boundingHalf = float3(paramsScaled.x, paramsScaled.x, paramsScaled.z * 0.5);
    } else if (st == SHAPE_TORUS) {
        const float xyR = paramsScaled.x + paramsScaled.y;
        boundingHalf = float3(xyR, xyR, paramsScaled.y);
    } else if (st == SHAPE_CURVED_PANEL) {
        float3 hs = paramsScaled.xyz * 0.5;
        hs.z += abs(paramsScaled.w) * hs.x;
        boundingHalf = hs;
    } else {
        boundingHalf = paramsScaled.xyz * 0.5;
    }
    // Per-entity rotation expands the shape-local AABB before the camera-yaw
    // expansion. Spheres are rotation-invariant and skip this.
    const bool hasEntityRotation = shapeHasEntityRotation(shape.rotation);
    if (hasEntityRotation && st != SHAPE_SPHERE) {
        const float3 ax = abs(rotateByQuat(float3(boundingHalf.x, 0.0, 0.0), shape.rotation));
        const float3 ay = abs(rotateByQuat(float3(0.0, boundingHalf.y, 0.0), shape.rotation));
        const float3 az = abs(rotateByQuat(float3(0.0, 0.0, boundingHalf.z), shape.rotation));
        boundingHalf = ax + ay + az;
    }
    // After Z-yaw the shape's view-space AABB grows in XY by |c|·hX + |s|·hY
    // (and symmetrically for Y). Use this expanded half-extent for the iso
    // footprint check and the generalDepthSearch range so the full rotated
    // shape stays inside the search window.
    const float3 boundingHalfView = spatialViewEnabled(frameData.cameraViewRotation)
        ? abs(rotateByInverseQuat(float3(boundingHalf.x, 0, 0), frameData.cameraViewRotation)) +
          abs(rotateByInverseQuat(float3(0, boundingHalf.y, 0), frameData.cameraViewRotation)) +
          abs(rotateByInverseQuat(float3(0, 0, boundingHalf.z), frameData.cameraViewRotation))
        : yawZero
        ? boundingHalf
        : yawGrownIsoHalfExtent(boundingHalf, yawC, yawS);
    const int3 extentScaled = int3(ceil(boundingHalfView)) + int3(1);

    // Smooth path repositions the center continuously (round the continuous-yaw
    // iso projection, matching the voxel pool's per-voxel roundHalfUp(
    // pos3DtoPos2DIsoYawed) reposition); cardinal path keeps the integer
    // cardinal-snap origin.
    const int2 originIsoScaled = (smoothYaw && !latticeWalk)
        ? roundHalfUp(spatialViewEnabled(frameData.cameraViewRotation) ? spatialViewIso(worldPos * float(sub), frameData.cameraViewRotation)
            : pos3DtoPos2DIsoYawed(worldPos * float(sub), frameData.visualYaw))
        : pos3DtoPos2DIso(originScaled);
    const int2 isoExtentScaled = int2(
        extentScaled.x + extentScaled.y,
        extentScaled.x + extentScaled.y + 2 * extentScaled.z
    );

    const float dExtent = float(pos3DtoDistance(extentScaled));

    const int2 pixelCoord = isoOrigin + int2(localId.xy);

    const int2 frameOffset = trixelFrameOffset(
        frameData.trixelCanvasOffsetZ1,
        frameData.frameCanvasOffset,
        frameData.voxelRenderOptions
    );

    const int2 baseCanvasPixel = frameOffset + pixelCoord;
    if (baseCanvasPixel.x < -3 || baseCanvasPixel.x >= frameData.canvasSize.x + 3 ||
        baseCanvasPixel.y < -3 || baseCanvasPixel.y >= frameData.canvasSize.y + 3) {
        return;
    }

    const int2 isoPixelRel = pixelCoord - originIsoScaled;

    if (abs(isoPixelRel.x) > isoExtentScaled.x + 2 ||
        abs(isoPixelRel.y) > isoExtentScaled.y + 2) {
        return;
    }

    // Entity rotation bypasses the analytical fast paths and the snap lattice
    // walk (the integer lattice does not align with shape-local axes under
    // arbitrary rotation). Spheres are rotation-invariant so they still take
    // the analytical path.
    int surfaceD;
    const bool hollow = (shape.flags & FLAG_HOLLOW) != 0u;
    if (spatialViewEnabled(frameData.cameraViewRotation)) {
        surfaceD = spatialSurfaceDepth(isoPixelRel, shape.shapeType, paramsScaled, hollow,
                                       dExtent, frameData.cameraViewRotation, shape.rotation);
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
        // Smooth-yaw routes sub==1 shapes through the analytical solver too: the
        // snap lattice walk is integer-cardinal-only, but while rotating the
        // voxel pool is off its cardinal lattice (per-axis scatter), so the
        // analytical continuous-yaw surface is the matching path.
        surfaceD = findSurfaceDepth(isoPixelRel, shape.shapeType, paramsScaled,
                                    shape.flags, dExtent, yawC, yawS);
    }
    if (surfaceD == kInvalidDepth) {
        return;
    }

#if IR_SHAPE_PASS == 2
    const float3 fogViewOffset = isoToLocal3D(isoPixelRel, float(surfaceD));
    const float3 fogWorldOffset = viewToWorldVector(fogViewOffset, frameData.cameraViewRotation, yawC, yawS);
    const float3 fogWorldSample = worldPos + fogWorldOffset / float(sub);
    if (!((shape.flags & FLAG_FOG_BODY) != 0u) && 1 != 0 && fogObservers.visionCircleCount > 0 &&
        !fogFieldCastsSunShadow(fogWorldSample, false, 1,
            fogShadowCell(fogWorldSample, fogObservers, fogShadowWindow), fogObservers)) return;
#endif

    // Depth metric. Cardinal path: view-space x+y+z relative to the cardinal-
    // snapped integer origin. Smooth path: yawedIsoDistance of the subdivided
    // world surface point.
    int baseDepth;
    // -1: each diamond keeps its own face index as its depth slot.
    int boxFaceSlot = -1;
    if (smoothYaw && !latticeWalk) {
        const float3 viewOffset = isoToLocal3D(isoPixelRel, float(surfaceD));
        // worldOffset = R_z(+visualYaw) * viewOffset (view -> world).
        const float3 worldOffset = viewToWorldVector(viewOffset, frameData.cameraViewRotation, yawC, yawS);
        if (shape.shapeType == SHAPE_BOX && !hollow && !hasEntityRotation && !spatialViewEnabled(frameData.cameraViewRotation)) {
            boxFaceSlot = shapeBoxFaceSlot(isoPixelRel, paramsScaled.xyz * 0.5,
                                           yawC, yawS, cardinalIndex);
        }
        const float3 worldSurface = worldPos * float(sub) + worldOffset;
        // Continuous-yaw composite depth — mirror of the GLSL. Order by
        // yawedIsoDistance, the continuous-yaw metric the per-axis voxel scatter
        // key and the detached composite (IRMath::pos3DtoDistanceYawed) use, so
        // SDF, voxels, and detached solids co-sort at every yaw and the depth
        // tracks the on-screen projection (the un-yawed x+y+z would let a
        // low/back surface win against geometry above it near the +/-45 deg
        // bracket). This sets only the stored depth, not placement. At a cardinal
        // pose yawedIsoDistance equals the un-yawed x+y+z. The depth is
        // SUBDIVIDED to keep the sub-pixel depth gradient at high zoom; the
        // per-axis voxel scatter (peraxis_scatter) scales to the same subdivided
        // magnitude so SDF + voxels co-sort at every zoom.
        baseDepth = roundHalfUp(spatialViewEnabled(frameData.cameraViewRotation) ? spatialViewDepth(worldSurface, frameData.cameraViewRotation)
            : yawedIsoDistance(worldSurface, frameData.visualYaw));
    } else {
        const int originDistance = pos3DtoDistance(originScaled);
        baseDepth = cardinalShapeStoredDepth(
            surfaceD + originDistance,
            smoothMode && !smoothYaw,
            IR_SHAPE_PASS == 2,
            frameData.finiteCoverage != 0,
            sub
        );
        // Store selection is per canvas, not per camera pose. Main/entity
        // canvases reach this arm at cardinals; other canvases use the
        // cardinal-snap + faceDeform raster store at every yaw.
    }
#if IR_SHAPE_PASS == 1
    float4 baseColor = unpackColor(shape.color);

    if ((shape.flags & FLAG_DEPTH_COLOR) != 0u) {
        // dExtent includes a +1 per-axis safety margin for the
        // lattice walk; use the unpadded view-space half-extent sum
        // (boundingHalfView) so the hue range matches the rotated
        // shape's actual iso-depth extent at any yaw.  Identical to
        // the unrotated boundingHalf sum at yaw=0.
        const float dColor = pos3DtoDistance(boundingHalfView);
        const float denomC = max((4.0 / 3.0) * dColor, 1.0);
        const float t = clamp((float(surfaceD) + dColor) / denomC, 0.0, 1.0);
        baseColor.rgb = hsvToRgb(float3(0.66 * t, 1.0, 1.0));
    } else if ((shape.flags & FLAG_CHECKERBOARD) != 0u) {
        // Checker at EFFECTIVE-voxel (scaled-integer) granularity — as
        // sub grows (zoom/subdivision), the cube gets more cells, no
        // collapse to physical voxels. Integer ops are bit-exact across
        // frames (no FMA flicker).
        const int iX = isoPixelRel.x;
        const int iY = isoPixelRel.y;
        const int d  = surfaceD;
        const int nx6 = 2 * d - 3 * iX - iY;
        const int ny6 = 2 * d + 3 * iX - iY;
        const int nz6 = 2 * d + 2 * iY;
        const int sx = (nx6 >= 0) ? (nx6 + 3) / 6 : -((-nx6 + 3) / 6);
        const int sy = (ny6 >= 0) ? (ny6 + 3) / 6 : -((-ny6 + 3) / 6);
        const int sz = (nz6 >= 0) ? (nz6 + 3) / 6 : -((-nz6 + 3) / 6);
        // (sx, sy, sz) is the recovered cell index in VIEW coords. Under
        // camera yaw the shape's checker pattern is in world coords (it lives
        // on the SDF, which is evaluated at the rotated point), so rotate
        // (sx, sy) by +rasterYaw to recover the world-coord cell before the
        // parity test. At cardinal rasterYaw the cos/sin table entries are
        // exactly ±1/0, so wx/wy are integer and the floor(... + 0.5) recovery
        // is bit-exact.
        int parity;
        if (yawZero || smoothYaw) {
            // Smooth-yaw keeps the view-space integer parity (continuous yaw
            // would make the world-cell recovery non-integer / flickery); the
            // checker is cosmetic during rotation.
            parity = (sx + sy + sz) & 1;
        } else {
            const float wx = yawC * float(sx) - yawS * float(sy);
            const float wy = yawS * float(sx) + yawC * float(sy);
            const int wxi = int(floor(wx + 0.5));
            const int wyi = int(floor(wy + 0.5));
            parity = (wxi + wyi + sz) & 1;
        }
        if (parity != 0) {
            baseColor.rgb *= 0.55;
        }
    }

    // Shape ids are 32-bit; descriptor bits 23:16 carry the BODY factor.
    const uint2 packedEntityId = encodeEntityIdAnalyticSurface(encodeEntityIdFogBody(
        uint2(shape.entityId, 0u),
        (shape.flags & FLAG_FOG_BODY) != 0u,
        (shape.flags >> 16u) & 0xFFu
    ));

#endif
#if IR_SHAPE_PASS == 1 || IR_SHAPE_PASS == 3
    const bool xrayOccluded = (shape.flags & FLAG_XRAY_OCCLUDED) != 0u;
#endif

    for (int face = 0; face < 3; ++face) {
        const int depthEncoded = encodeDepthWithFace(
            baseDepth, boxFaceSlot >= 0 ? boxFaceSlot : face);
        // mat2 D = faceDeformationMatrix(face, residualYaw) applied to the
        // un-yawed iso-pixel offset. Identity at residualYaw==0; otherwise
        // deforms the trixel pair geometrically. Smooth-yaw emits the
        // un-deformed 2x3 diamond: the continuous center reposition + continuous
        // surface query already place the silhouette, and the analytical surface
        // fills both parities densely so the gather de-tiles it without seams.
        const float2x2 D = smoothYaw
            ? float2x2(1.0, 0.0, 0.0, 1.0)
            : float2x2(frameData.faceDeform[face].xy,
                       frameData.faceDeform[face].zw);

        for (int subPixel = 0; subPixel < 2; ++subPixel) {
            const int2 offset = roundHalfUp(
                D * float2(faceOffset_2x3(face, subPixel))
            );
            const int2 canvasPixel = baseCanvasPixel + offset;

            if (!isInsideCanvas(canvasPixel, frameData.canvasSize)) {
                continue;
            }

            const uint linearIndex =
                uint(canvasPixel.y) * triangleCanvasDistances.get_width() +
                uint(canvasPixel.x);

            const uint sampleOwner = ((tileIdx * 64u + localId.y * 8u + localId.x) * 3u + uint(face)) * 2u + uint(subPixel);
#if IR_SHAPE_PASS == 3
            {
                const int stored = atomic_load_explicit(&distanceScratch[linearIndex], memory_order_relaxed);
                if (depthEncoded == stored) {
                    atomic_fetch_min_explicit(&sampleOwners[linearIndex], sampleOwner, memory_order_relaxed);
                } else if (xrayOccluded && depthEncoded > stored) {
                    atomic_fetch_min_explicit(&sampleOwners[linearIndex], sampleOwner | kXrayCandidateBit, memory_order_relaxed);
                }
            }
#elif IR_SHAPE_PASS != 1
            {
                atomic_fetch_min_explicit(
                    &distanceScratch[linearIndex],
                    depthEncoded,
                    memory_order_relaxed
                );
            }
#else
            {
                const int stored = atomic_load_explicit(
                    &distanceScratch[linearIndex],
                    memory_order_relaxed
                );
                const uint2 pix = uint2(canvasPixel);
                if (depthEncoded == stored &&
                    sampleOwner == atomic_load_explicit(&sampleOwners[linearIndex], memory_order_relaxed)) {
                    triangleCanvasColors.write(baseColor, pix);
                    triangleCanvasDistances.write(
                        int4(depthEncoded, 0, 0, 0), pix);
                    triangleCanvasEntityIds.write(
                        uint4(packedEntityId, 0u, 0u), pix);
                } else if (xrayOccluded && depthEncoded > stored &&
                           (sampleOwner | kXrayCandidateBit) ==
                               atomic_load_explicit(&sampleOwners[linearIndex], memory_order_relaxed)) {
                    // The elected candidate is this pixel's only writer: a
                    // candidate key is elected only where no sample owns the
                    // pixel, so its read sees content drawn before the
                    // shape stage and never races an owner's store.
                    const float4 existing = triangleCanvasColors.read(pix);
                    const float3 blended = mix(existing.rgb, baseColor.rgb,
                                               kXrayOccludedAlpha);
                    triangleCanvasColors.write(
                        float4(blended, existing.a), pix);
                    // Deliberately do not write entity id: picking should
                    // still resolve to the occluder, not the silhouette.
                }
            }
#endif
        }
    }
}
