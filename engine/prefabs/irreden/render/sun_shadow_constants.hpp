#ifndef IRREDEN_RENDER_SUN_SHADOW_CONSTANTS_H
#define IRREDEN_RENDER_SUN_SHADOW_CONSTANTS_H

#include <irreden/ir_math.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/ir_entity.hpp>

#include <irreden/render/components/component_light_source.hpp>
#include <irreden/render/cull_viewport_state.hpp>

#include <irreden/render/sun_shadow_cascade.hpp>

namespace IRPrefab::SunShadow {

// Maximum shadow throw distance in voxels. Drives both the sun-depth-map
// AABB sweep in BAKE_SUN_SHADOW_MAP and the cull-region widening in the
// iso rasterizers (VOXEL_TO_TRIXEL_*, SHAPES_TO_TRIXEL); they must agree
// or off-screen casters within shadow range either fail to write the
// shadow source (rasterizer too narrow) or fail to project it onto a
// visible pixel (bake too narrow).
constexpr float kSunShadowMaxDistance = 64.0f;

struct ResolvedSun {
    IRMath::vec3 direction_ = IRRender::getSunDirection();
    float intensity_ = IRRender::getSunIntensity();
    float ambient_ = IRRender::getSunAmbient();
    bool shadowsEnabled_ = IRRender::getSunShadowsEnabled();
    bool aoEnabled_ = IRRender::getAOEnabled();
};

// A single ECS entity carrying `C_LightSource{type=DIRECTIONAL}` overrides
// the global sun. The first three fields snapshot RenderManager state, so
// scenes without a directional light entity still get coherent values.
inline ResolvedSun resolveSun() {
    ResolvedSun sun{};
    const auto include = IREntity::getArchetype<IRComponents::C_LightSource>();
    auto nodes = IREntity::queryArchetypeNodesSimple(include);
    bool foundDirectional = false;
    for (auto *node : nodes) {
        auto &lights = IREntity::getComponentData<IRComponents::C_LightSource>(node);
        for (int i = 0; i < node->length_; ++i) {
            const IRComponents::C_LightSource &light = lights[i];
            if (light.type_ != IRComponents::LightType::DIRECTIONAL) {
                continue;
            }
            IR_ASSERT(!foundDirectional, "Only one DIRECTIONAL light may drive the global sun");
            foundDirectional = true;

            IR_ASSERT(
                light.direction_.z <= 0.0f,
                "Directional light points from the world toward the sun; +Z is down, so z must be "
                "<= 0"
            );
            const float length = IRMath::length(light.direction_);
            if (length > 0.0f) {
                sun.direction_ = light.direction_ / length;
            }
            sun.intensity_ = IRMath::max(0.0f, light.intensity_);
            sun.ambient_ = IRMath::clamp(light.ambient_, 0.0f, 1.0f);
        }
    }
    sun.shadowsEnabled_ = IRRender::getSunShadowsEnabled();
    sun.aoEnabled_ = IRRender::getAOEnabled();
    return sun;
}

// Resolves the active sun direction. Returned vectors are unit-length when
// the override is non-zero; the global path is unit-length by the
// setSunDirection invariant.
inline IRMath::vec3 resolveDirection() {
    return resolveSun().direction_;
}

// Per-frame shadow-feeder inputs: the active sun direction and the iso-AABB
// sweep length, each gated on whether sun shadows are enabled (disabled →
// zero, the no-widen case for IRMath::shadowFeederIsoBounds). The
// C_LightSource archetype scan behind resolveSun() runs only when shadows are
// on, so resolve this ONCE per frame (a system's beginTick) and reuse the
// result; don't re-resolve per iterating entity/canvas.
struct ShadowFeederParams {
    IRMath::vec3 sunDir_ = IRMath::vec3(0.0f);
    float sweepDistance_ = 0.0f;
    IRMath::vec3 viewSunDir_ = IRMath::vec3(0.0f);
    bool spatialView_ = false;
};

inline ShadowFeederParams frameShadowFeederParams() {
    if (!IRRender::getSunShadowsEnabled()) {
        return {};
    }
    const auto sun = resolveSun().direction_;
    const bool spatial = IRRender::isSpatialViewEnabled();
    const auto viewSun =
        spatial ? IRMath::rotateVectorByQuat(sun, IRMath::quatInverse(IRRender::getViewRotation()))
                : sun;
    return {sun, kSunShadowMaxDistance, viewSun, spatial};
}

// The feeder sweep the voxel raster widens its cull bounds by. Under finite
// face casting the sun bake reads pool faces and never the canvas depth an
// off-screen feeder deposits, so the raster admits no feeder ring at all; the
// shape raster and the GRID rebuild keep their own sweep.
inline ShadowFeederParams voxelRasterFeederParams(bool finiteFaceCasting) {
    return finiteFaceCasting ? ShadowFeederParams{} : frameShadowFeederParams();
}

// @p visible widened by the shadow-feeder sweep of @p params.
inline IRMath::IsoBounds2D
shadowFeederViewport(const IRMath::IsoBounds2D &visible, const ShadowFeederParams &params) {
    return IRMath::shadowFeederIsoBounds(
        visible,
        params.spatialView_ ? params.viewSunDir_ : params.sunDir_,
        params.sweepDistance_
    );
}

// The viewport the sun-face chunk mask tests against. A caster outside the
// raster viewport but inside the sun's throw still shades visible pixels, so
// the mask follows the sun-swept viewport. Chunk bounds and the sweep must use
// the same view frame: cardinal yaw keeps exact quarter-turn values, while
// continuous yaw and spatial view transform the sun into the projection frame.
inline IRMath::IsoBounds2D sunFaceMaskViewport(
    const IRMath::IsoBounds2D &visible,
    const ShadowFeederParams &params,
    IRMath::CardinalIndex cardinalIndex,
    bool useContinuousYaw,
    float visualYaw
) {
    IRMath::vec3 sunDir = params.sunDir_;
    if (params.spatialView_) {
        sunDir = params.viewSunDir_;
    } else if (useContinuousYaw) {
        sunDir = IRMath::rotateVectorByQuat(
            sunDir,
            IRMath::quatAxisAngle(IRMath::vec3(0.0f, 0.0f, 1.0f), -visualYaw)
        );
    } else {
        sunDir = IRMath::rotateCardinalZ(sunDir, cardinalIndex);
    }
    return IRMath::shadowFeederIsoBounds(visible, sunDir, params.sweepDistance_);
}

// The shared frozen-or-live cull viewport at @p margin, widened to the
// shadow-feeder AABB so off-screen casters within shadow range still feed the
// sun-depth bake (see IRMath::shadowFeederIsoBounds). Pass the once-per-frame
// @p params from frameShadowFeederParams(); a caller needing several margins
// (the voxel rasterizer's chunk + GPU bounds) reuses a single params resolve.
// Centralizes the cull-viewport → shadow-feeder derivation shared by
// VOXEL_TO_TRIXEL_STAGE_1, SHAPES_TO_TRIXEL, and REBUILD_GRID_VOXELS.
inline IRMath::IsoBounds2D shadowFeederCullViewport(int margin, const ShadowFeederParams &params) {
    return shadowFeederViewport(IRRender::getCullViewport().isoViewport(margin), params);
}

inline IRMath::IsoBounds2D shadowFeederCullViewport(
    int margin, const ShadowFeederParams &params, const IRRender::CullViewportState &cull
) {
    return shadowFeederViewport(cull.isoViewport(margin), params);
}

// True when the shadow-feeder sweep widens @p visible into a NON-EMPTY
// off-screen ring — i.e. when off-screen casters exist that stage 2's
// depth-only skip will strip the colour taps from.
//
// Quantized exactly as VOXEL_TO_TRIXEL_STAGE_1 uploads the two boxes
// (frameData_.cullIsoMin_/cullIsoMax_ vs visibleIsoBounds_): a sweep too small
// to cross a texel boundary yields no ring texels, so the integer compare — not
// the float one — is the honest predicate. Above that quantization floor it is
// empty in exactly TWO states, both structural rather than incidental:
//   - sun shadows off: frameShadowFeederParams() returns sweepDistance 0 and
//     shadowFeederIsoBounds returns `visible` unchanged;
//   - a detached canvas: both boxes are set to the full canvas span.
//
// Camera yaw is NOT a third one. Both boxes derive from the cull viewport and a
// yaw-free sun sweep, so this returns the same answer at every yaw — while the
// GPU's isShadowFeederIso (ir_iso_common.glsl) DOES short-circuit on
// residualYaw != 0 and classifies zero feeders mid-rotation. The predicate is
// therefore a superset of "a feeder was actually rastered", and the resolve it
// guards is what makes that safe, not the predicate: the per-frame
// clearTexImage mirrors the sentinel into the scratch unconditionally
// (VOXEL_TO_TRIXEL_STAGE_1's canvasClear → metal_render_impl.cpp), so resolving
// a ring nothing fed copies each texel's own clear value back onto itself.
// "Unconditionally" is load-bearing and literal: that mirror *ensures* the
// scratch rather than looking it up, so it holds on a canvas's first
// tick too — when the clear precedes any bind that would have paired one. The
// one caller reaches this only on the !skipSingleCanvasVoxels branch, which the
// per-axis path already owns for the main canvas while the camera rotates — so
// the superset costs at most one redundant blit on a SECOND (non-main,
// non-detached) voxel-pool canvas, whose residualYaw_ tracks the same camera.
//
// Exposed here rather than open-coded at the call site so the ring-empty claim
// is testable without a GPU (test/render/sun_shadow_feeder_ring_test.cpp).
inline bool
shadowFeederRingNonEmpty(const IRMath::IsoBounds2D &feeder, const IRMath::IsoBounds2D &visible) {
    return IRMath::ivec2(IRMath::floor(feeder.min_)) !=
               IRMath::ivec2(IRMath::floor(visible.min_)) ||
           IRMath::ivec2(IRMath::ceil(feeder.max_)) != IRMath::ivec2(IRMath::ceil(visible.max_));
}

// Bake coordinates use integer iso corners, truncated toward zero from the
// fitted viewport. The feeder density uses the same quantization.
inline IRMath::IsoBounds2D sunBakeFrustumUVBounds(
    const IRMath::IsoBounds2D &isoBounds,
    float depthMin,
    float depthMax,
    const IRMath::vec3 &uHat,
    const IRMath::vec3 &vHat,
    const IRMath::vec3 &sunDir,
    IRMath::CardinalIndex cardinalIndex,
    const IRMath::vec3 &sweep,
    const IRMath::vec4 *viewRotation = nullptr
) {
    return IRMath::sunFrustumUVBounds(
        IRMath::ivec2(isoBounds.min_),
        IRMath::ivec2(isoBounds.max_),
        depthMin,
        depthMax,
        uHat,
        vHat,
        sunDir,
        cardinalIndex,
        sweep,
        viewRotation
    );
}

constexpr float kSunShadowCascadeFitPad = 1.0f;

struct SunShadowCascadeFit {
    IRMath::IsoBounds2D paddedBounds_{};
    IRMath::vec2 origin_{};
    IRMath::vec2 texelSize_{};
    IRMath::vec2 mapMax_{};
};

namespace detail {

inline float sunShadowTexelLadderCeil(float size) {
    constexpr float kStepsPerOctave = 4.0f;
    return IRMath::pow(2.0f, IRMath::ceil(IRMath::log2(size) * kStepsPerOctave) / kStepsPerOctave);
}

} // namespace detail

inline SunShadowCascadeFit fitSunShadowCascade(
    const IRMath::IsoBounds2D &isoBounds,
    float depthMin,
    float depthMax,
    const IRMath::vec3 &uHat,
    const IRMath::vec3 &vHat,
    const IRMath::vec3 &sunDir,
    IRMath::CardinalIndex cardinalIndex,
    const IRMath::vec3 &sweep,
    const IRMath::vec4 *viewRotation = nullptr
) {
    const IRMath::IsoBounds2D positioned = sunBakeFrustumUVBounds(
        isoBounds,
        depthMin,
        depthMax,
        uHat,
        vHat,
        sunDir,
        cardinalIndex,
        sweep,
        viewRotation
    );
    const IRMath::IsoBounds2D padded{
        positioned.min_ - IRMath::vec2(kSunShadowCascadeFitPad),
        positioned.max_ + IRMath::vec2(kSunShadowCascadeFitPad),
    };

    const IRMath::vec2 stableIsoExtent = IRMath::ceil(isoBounds.max_ - isoBounds.min_);
    const IRMath::IsoBounds2D stable = sunBakeFrustumUVBounds(
        {IRMath::vec2(0.0f), stableIsoExtent},
        depthMin,
        depthMax,
        uHat,
        vHat,
        sunDir,
        cardinalIndex,
        sweep,
        viewRotation
    );
    const IRMath::vec2 requiredExtent =
        stable.max_ - stable.min_ + IRMath::vec2(2.0f * kSunShadowCascadeFitPad);
    const float usableTexels = static_cast<float>(kSunShadowMapDim - 1);
    const IRMath::vec2 texelSize{
        detail::sunShadowTexelLadderCeil(requiredExtent.x / usableTexels),
        detail::sunShadowTexelLadderCeil(requiredExtent.y / usableTexels),
    };
    const IRMath::vec2 origin{
        IRMath::floor(padded.min_.x / texelSize.x) * texelSize.x,
        IRMath::floor(padded.min_.y / texelSize.y) * texelSize.y,
    };
    const IRMath::vec2 mapMax = origin + texelSize * static_cast<float>(kSunShadowMapDim);
    return {padded, origin, texelSize, mapMax};
}

constexpr int kFeederSunShadowMapDim = kSunShadowMapDim;
constexpr int kFeederSunShadowCascadeCount = kSunShadowCascadeCount;
constexpr float kFeederCascadeSplitRatio = kCascadeSplitRatio;
constexpr float kFeederIsoDepthMin = kIsoDepthMin;
constexpr float kFeederIsoDepthMax = kIsoDepthMax;
// Render-debug-loop knob: the per-face-edge
// feeder sample count as a multiple of the bake's texel density. Widen above
// 1.0 only if validation shows shadow holes at an off-screen-caster boundary.
constexpr float kFeederSubSafetyFactor = 1.0f;

namespace detail {

inline int feederSubCapForTexelSize(float texelSize, int cappedEffSub) {
    return IRMath::clamp(
        static_cast<int>(IRMath::ceil(kFeederSubSafetyFactor / texelSize)),
        1,
        cappedEffSub
    );
}

} // namespace detail

// Per-face-edge micro-grid cap for the shadow-feeder dispatch. An
// off-screen shadow caster only feeds the sun-shadow bake, so its stage-1
// trixel depth can raster a coarser strided micro-grid than the on-screen
// effSub² — as long as it still lands ≥ 1 sample per sun-map texel it covers
// (else the bake sees gaps ⇒ shadow holes). The cap reproduces the bake's
// per-cascade sun-space UV extent (sunBakeFrustumUVBounds) and returns the
// FINEST cascade's texels-per-world-unit, clamped to [1, effSub]. Because the
// bake frustum is dominated by the fixed ±256 iso-depth range + sweep (not the
// zoom-dependent viewport), the cap is ~zoom-independent: at high zoom
// effSub ≫ cap; at low zoom cap == effSub
// (byte-identical). @p sunDir is the cached frame sun direction (zero when
// shadows are off ⇒ no feeders are appended, so the returned effSub is moot but
// safe). Call once per canvas in VOXEL_TO_TRIXEL_STAGE_1's per-canvas tick.
inline int
feederSubCap(const IRMath::vec3 &sunDir, IRMath::CardinalIndex cardinalIndex, int effSub) {
    const int cappedEffSub = IRMath::max(effSub, 1);
    const float sunLen = IRMath::length(sunDir);
    if (sunLen <= 0.0f) {
        return cappedEffSub; // shadows off — feeder pass is empty, cap is moot
    }
    const IRMath::vec3 dir = sunDir / sunLen;
    IRMath::vec3 uHat, vHat;
    IRMath::buildOrthonormalBasis(dir, uHat, vHat);

    // Same iso viewport + sweep the bake fits its depth map to (margin 0).
    const auto &cull = IRRender::getCullViewport();
    const IRMath::IsoBounds2D isoBounds = cull.isoViewportForCanvas(cull.canvasSize_, 0);
    const IRMath::vec3 sweep = -dir * kSunShadowMaxDistance;
    const auto viewRotation = IRRender::getViewRotation();
    const auto *spatialRotation = IRRender::isSpatialViewEnabled() ? &viewRotation : nullptr;

    int cap = 1;
    for (const auto &range : kSunCascadeDepthRanges) {
        const SunShadowCascadeFit fit = fitSunShadowCascade(
            isoBounds,
            range.min_,
            range.max_,
            uHat,
            vHat,
            dir,
            cardinalIndex,
            sweep,
            spatialRotation
        );
        const float texelSize = IRMath::max(fit.texelSize_.x, fit.texelSize_.y);
        cap = IRMath::max(cap, detail::feederSubCapForTexelSize(texelSize, cappedEffSub));
    }
    return IRMath::clamp(cap, 1, cappedEffSub);
}

} // namespace IRPrefab::SunShadow

#endif /* IRREDEN_RENDER_SUN_SHADOW_CONSTANTS_H */
