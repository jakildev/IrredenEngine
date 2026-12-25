#include "scenes.hpp"

#include <irreden/ir_engine.hpp>
#include <irreden/ir_profile.hpp>
#include <irreden/ir_window.hpp>

#include <irreden/entity/components/component_local_transform.hpp>
#include <irreden/render/buffer.hpp>
#include <irreden/render/camera.hpp>
#include <irreden/render/components/component_fog_field.hpp>
#include <irreden/render/components/component_fog_revealed.hpp>
#include <irreden/render/components/component_per_axis_trixel_canvases.hpp>
#include <irreden/render/components/component_triangle_canvas_textures.hpp>
#include <irreden/render/per_axis_canvas.hpp>
#include <irreden/voxel/components/component_voxel_set.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <string>
#include <vector>

using namespace IRComponents;
using IRMath::Color;
using IRMath::vec2;
using IRMath::vec3;
using IRMath::vec4;

namespace FogDemo {

const IRVideo::AutoScreenshotShot kLightingDensityShots[] = {
    {4.0f, vec2(0, 0), 0.35f, "fog_lighting_density_rotated"},
    {4.0f, vec2(0, 0), 0.0f, "fog_lighting_density_cardinal"},
    {4.0f, vec2(0, 0), 0.35f, "fog_lighting_density_resumed"},
};

// --world-pan: the camera-anchored fog window over a persisted field. An SDF
// floor strip runs from x = -300 to x = 3000; a disc is revealed at the
// origin and another at (2400, 0), far enough that each disc's regions leave
// the other pose's keep rectangle. The four shots jump origin → far → origin
// → far, so each jump is one window move and one eviction pass: the disc left
// behind is saved and evicted, and reloaded on return. Unexplored matter is
// painted the debug colour so the probe can count it. Per shot, the probe
// logs the window origin, the field statistics since the previous shot, the
// resident state of the far disc's centre (read without touching the access
// bit) and the floor's texel counts.
constexpr float kWorldPanFloorZ = 5.0f;
// The strip is several boxes, not one: the shape rasterizer tiles a shape's
// whole iso footprint every frame, so one 3300-cell box would cost thousands
// of tiles per frame and run into the tile-descriptor cap from its far end.
constexpr int kWorldPanFloorMinX = -300;
constexpr int kWorldPanFloorSegmentLength = 300;
constexpr float kWorldPanFloorWidth = 96.0f;
constexpr int kWorldPanRevealRadius = 40;
constexpr IRMath::ivec2 kWorldPanFarCell{2400, 0};
constexpr const char *kWorldPanSaveRoot = "save_files/fog_world_pan";
// The pan that centres world point P is -iso(P); iso(2400, 0, 0) = (-2400, -2400).
constexpr vec2 kWorldPanFarIso{2400.0f, 2400.0f};
const IRVideo::AutoScreenshotShot kWorldPanShots[] = {
    {2.0f, vec2(0, 0), 0.0f, "fog_world_pan_origin"},
    {2.0f, kWorldPanFarIso, 0.0f, "fog_world_pan_far"},
    {2.0f, vec2(0, 0), 0.0f, "fog_world_pan_origin_return"},
    {2.0f, kWorldPanFarIso, 0.0f, "fog_world_pan_far_return"},
};

// --depth-slab: the window's coverage contract. Two 8×8×1 voxel platforms are
// placed per frame from the world point under the viewport centre and the
// live yaw: `inSlab` at z = -120 (inside the camera depth slab) projected near
// a canvas corner at zoom 1, the worst case the window edge is sized for, with
// its columns revealed; `outSlab` at z = -(W/2 + 64) projected at the canvas
// centre, whose columns are outside the window and stay unexplored. The
// out-of-window tap reads unexplored, so the far platform is culled and paints
// no texel; a tap that read visible there would render it. Shot 2 parks yaw
// π/4, where the depth shift is axis-aligned and longest in Chebyshev terms.
constexpr int kDepthSlabInZ = -120;
constexpr int kDepthSlabOutZPastHalfEdge = 64;
constexpr int kDepthSlabRevealRadius = 8;
constexpr IRMath::ivec3 kDepthSlabSize{8, 8, 1};
constexpr vec2 kDepthSlabCornerIsoOffset{-300.0f, -340.0f};
// The platforms are hue-coded (green in, red out) so the probe can count
// their texels on the rotated shot too.
constexpr Color kDepthSlabInColor{120, 210, 140, 255};
constexpr Color kDepthSlabOutColor{230, 120, 120, 255};
constexpr int kDepthSlabInHueChannel = 1;
constexpr int kDepthSlabOutHueChannel = 0;
const IRVideo::AutoScreenshotShot kDepthSlabShots[] = {
    {1.0f, vec2(0, 0), 0.0f, "fog_depth_slab_yaw0"},
    {1.0f, vec2(0, 0), IRMath::kPi / 4.0f, "fog_depth_slab_yaw45"},
};

// --many-sources: sixteen static vision sources in a ring over the plain
// floor, the grid all unexplored. Sources are added in ring order at angles
// k × 45° first, then 22.5° + k × 45°, so the first eight are analytic and the
// last eight are field-tier, each covering floor no analytic disc reaches
// (neighbouring discs on the ring never touch). The tier discs read as
// cell-quantized circles beside the smooth analytic ones.
constexpr int kManySources = 16;
constexpr float kManySourcesRingRadius = 30.0f;
constexpr float kManySourcesRadius = 5.0f;
static_assert(
    2.0f * kManySourcesRadius + 1.0f <
        kManySourcesRingRadius * 2.0f * IRMath::kPi / static_cast<float>(kManySources),
    "neighbouring ring discs must stay disjoint, or a tier disc overlaps an analytic one"
);
static_assert(kManySources == 2 * kMaxFogVisionCircles, "half the ring must be field-tier");
const IRVideo::AutoScreenshotShot kManySourcesShots[] = {
    {2.0f, vec2(0, 0), 0.0f, "fog_many_sources"},
};

// --channel-probe: one non-default source (bit 1), two BODY subjects with
// matching/default masks, and a FIELD slab. BODY evaluation filters by the
// subject mask; FIELD rendering only consumes the default channel and must
// therefore leave the slab unexplored.
constexpr std::uint32_t kChannelProbeMask = 1u << 1u;
const IRVideo::AutoScreenshotShot kChannelProbeShots[] = {
    {6.0f, vec2(0, 0), 0.0f, "fog_channel_probe"},
};

// --los-query-bench: on one warm frame of the --occlusion ground scene, time
// the public point-query paths from the ground observer's eye to a grid of
// targets spanning the ridge, over kLosBenchRounds interleaved rounds of four
// arms: K `lineOfSight` calls; one `captureLineOfSight` plus K
// `LineOfSightView::visible`; then fog_los_bench.lua's K `IRFog.lineOfSight`
// calls and one capture plus one batched `IRFog.lineOfSightCaptured`. Logs one
// FOG-LOS-BENCH row of per-query means per round, then PASS and exits 0; exits
// 1 when any arm's verdict differs or the verdicts are not mixed.
constexpr int kLosBenchFrame = 30;
constexpr int kLosBenchRounds = 6;
constexpr float kLosBenchTargetSpan = 24.0f;
constexpr float kLosBenchTargetZ = 4.0f;

namespace {

void requireLuaFogSelftest(bool condition, const char *message) {
    requireFogProbe("LUA-FOG-PROBE", condition, message);
}

// Counts the composited framebuffer's pixels whose colour is dominated by
// @p channel (0 = red, 1 = green, 2 = blue) by at least kHueDominance over
// both others. The per-axis rotation route composites straight to the
// framebuffer and carries no entity-id plane, so a probe that must read a
// rotated shot keys on the framebuffer's hue: fogged matter paints black and
// the background is black, so only lit matter of that hue counts.
constexpr int kHueDominance = 40;
int countHuePixels(int channel) {
    const IRMath::ivec2 size = IRRender::getViewport();
    std::vector<std::uint8_t> rgba(
        static_cast<std::size_t>(size.x) * static_cast<std::size_t>(size.y) * 4u
    );
    if (!IRRender::readDefaultFramebuffer(0, 0, size.x, size.y, rgba.data())) {
        return -1;
    }
    int pixels = 0;
    for (std::size_t i = 0; i + 3 < rgba.size(); i += 4) {
        const int channels[3] = {rgba[i], rgba[i + 1], rgba[i + 2]};
        const int own = channels[channel];
        const int otherA = channels[(channel + 1) % 3];
        const int otherB = channels[(channel + 2) % 3];
        if (own >= otherA + kHueDominance && own >= otherB + kHueDominance) {
            ++pixels;
        }
    }
    return pixels;
}

// The world point at height @p z under the viewport centre offset by
// @p isoOffset canvas pixels, for the live camera and yaw: the same
// derivation the fog gather centres its window on.
IRMath::ivec3 depthSlabPlacement(vec2 isoOffset, int z) {
    const IRMath::ivec2 canvasSize =
        IREntity::getComponent<C_TriangleCanvasTextures>(IRRender::getActiveCanvasEntity()).size_;
    const IRMath::IsoBounds2D viewport = IRMath::visibleIsoViewport(
        IRRender::getEffectiveCameraIso(),
        IRMath::trixelOriginOffsetZ1(canvasSize),
        canvasSize
    );
    const vec2 centreIso = (viewport.min_ + viewport.max_) * 0.5f;
    return IRMath::roundVec3HalfUp(
        IRMath::pos2DIsoToPos3DAtZLevelYawed(
            centreIso + isoOffset,
            static_cast<float>(z),
            IRPrefab::Camera::getYaw()
        )
    );
}

// Every column of an 8×8 platform centred at @p centre lies inside the window.
bool depthSlabCovered(IRMath::ivec3 centre) {
    const std::optional<IRMath::ivec2> origin = IRPrefab::Fog::windowOrigin();
    if (!origin.has_value()) {
        return false;
    }
    const int edge = IRPrefab::Fog::windowEdge();
    const int half = kDepthSlabSize.x / 2;
    return centre.x - half >= origin->x && centre.x + half < origin->x + edge &&
           centre.y - half >= origin->y && centre.y + half < origin->y + edge;
}

vec2 manySourceCentre(int index) {
    const int ringStep =
        index < kMaxFogVisionCircles ? 2 * index : 2 * (index - kMaxFogVisionCircles) + 1;
    const float angle = static_cast<float>(ringStep) * IRMath::kTwoPi / kManySources;
    return vec2(IRMath::cos(angle), IRMath::sin(angle)) * kManySourcesRingRadius;
}

} // namespace

void probeLuaFogUpload(State &demo) {
    if (demo.luaProbe_.probePhase_ > 1) {
        return;
    }
    IRRender::Buffer *buffer = IRRender::getNamedResource<IRRender::Buffer>("FogObserverData");
    FrameDataFogObservers observers{};
    buffer->getSubData(0, sizeof(observers), &observers);

    if (demo.luaProbe_.probePhase_ == 0) {
        requireLuaFogSelftest(
            demo.luaProbe_.capSelftestDone_,
            "cap script did not complete all Lua assertions"
        );
        requireLuaFogSelftest(
            observers.visionCircleCount_ == kMaxFogVisionCircles,
            "IRFog Lua cap probe must upload exactly eight sources"
        );
        requireLuaFogSelftest(
            observers.visionCircles_[7].x == 160.0f,
            "IRFog Lua cap probe must retain the eighth source"
        );
        requireLuaFogSelftest(
            IRPrefab::Fog::getCell(180, 0) == kFogStateVisible,
            "IRFog Lua cap probe's ninth source must reveal through the field tier"
        );
        IREngine::getWorld().runScript(
            IREngine::resolveScriptPath("fog_binding_selftest.lua").c_str()
        );
        demo.luaProbe_.probePhase_ = 1;
        return;
    }
    requireLuaFogSelftest(
        demo.luaProbe_.setupSelftestDone_,
        "setup script did not complete all Lua assertions"
    );
    requireLuaFogSelftest(
        observers.visionCircleCount_ == 2,
        "IRFog Lua two-source probe must upload exactly two sources"
    );
    requireLuaFogSelftest(
        observers.visionCircles_[0] == vec4(-10.0f, 0.0f, 4.0f, 0.0f) &&
            observers.visionCircles_[1] == vec4(10.0f, 0.0f, 4.0f, 0.0f),
        "IRFog Lua two-source probe uploaded unexpected circle records"
    );
    requireLuaFogSelftest(
        observers.visionCircleHeights_[0] == vec4(3.0f, 0.5f, 0.5f, 1.0f) &&
            observers.visionCircleHeights_[1] == vec4(3.0f, 0.5f, 0.5f, 1.0f),
        "IRFog Lua two-source probe uploaded unexpected height records"
    );
    requireLuaFogSelftest(
        observers.losSourceMask_ == (1 << 1) && observers.losEyeHeight(1) == 1.5f &&
            observers.losSoftness(1) == 0.75f && !observers.losGated(0),
        "IRFog Lua line-of-sight entry uploaded an unexpected gate"
    );
    requireLuaFogSelftest(
        observers.visionCircleCeilings_[0] == vec4(2.5f, 1.5f, 0.0f, 0.0f) &&
            !observers.ceilingEnabled(1),
        "IRFog Lua ceiling entry uploaded an unexpected ceiling"
    );
    requireLuaFogSelftest(
        observers.revealSurfaceTreatment_ == vec4(1.0f, 0.25f, kFogCutTone, 0.0f),
        "IRFog Lua treatment entry uploaded an unexpected treatment"
    );
    IR_LOG_INFO(
        "LUA-FOG-PROBE sources={} centers={},{};{},{} observerZ={} zCostUp={} "
        "zCostDown={} freeBand={} ceiling={},{} treatment={},{},{} PASS",
        observers.visionCircleCount_,
        observers.visionCircles_[0].x,
        observers.visionCircles_[0].y,
        observers.visionCircles_[1].x,
        observers.visionCircles_[1].y,
        observers.visionCircleHeights_[0].x,
        observers.visionCircleHeights_[0].y,
        observers.visionCircleHeights_[0].z,
        observers.visionCircleHeights_[0].w,
        observers.ceilingHeight(0),
        observers.fadeHeight(0),
        observers.revealSurfaceTreatmentEnabled(),
        observers.dissolveDensity(),
        observers.capTone()
    );
    demo.luaProbe_.probePhase_ = 2;
}

void probeLightingDensity(const State &demo, int shotIndex) {
    const auto &shot = kLightingDensityShots[shotIndex];
    const bool rotated = shot.yawRadians_ != 0.0f;
    const int effective = IRRender::getVoxelRenderEffectiveSubdivisions();
    const int capped = IRPrefab::PerAxisCanvas::subdivisionDensity();
    const auto perAxis =
        IREntity::getComponentOptional<C_PerAxisTrixelCanvases>(IRRender::getCanvas("main"));
    const bool live = perAxis.has_value() && perAxis.value()->isAllocated();
    const bool parked = perAxis.has_value() && perAxis.value()->hasParked();
    std::uint32_t overflow = 0;
    if (live) {
        overflow = IRPrefab::PerAxisCanvas::readOverflowInstanceCount(*perAxis.value());
    }
    const vec2 zoom = IRRender::getCameraZoom();
    const bool poseMatches = IRMath::abs(IRPrefab::Camera::getYaw() - shot.yawRadians_) < 0.001f &&
                             IRMath::abs(zoom.x - shot.zoom_) < 0.001f &&
                             IRMath::abs(zoom.y - shot.zoom_) < 0.001f;
    // A cardinal hold parks the live set; resumed rotation requires live axes.
    const bool valid = poseMatches && (rotated ? live && capped < effective &&
                                                     (!demo.misc_.perAxisOverflow_ || overflow > 0)
                                               : !live && parked);
    std::printf(
        "LIGHTING-DENSITY-CHECK shot=%d effective=%d capped=%d live=%d parked=%d "
        "overflowAvailable=%d overflow=%u %s\n",
        shotIndex,
        effective,
        capped,
        live,
        parked,
        live,
        overflow,
        valid ? "PASS" : "FAIL"
    );
    if (!valid) {
        std::exit(EXIT_FAILURE);
    }
}

void probeWorldPan(const State &demo, int shotIndex) {
    const auto &fog = IREntity::getComponent<C_CanvasFogOfWar>(IRRender::getActiveCanvasEntity());
    const IRPrefab::Fog::WorldFieldStats stats = IRPrefab::Fog::fieldStats();
    const IRMath::ivec2 origin = IRPrefab::Fog::windowOrigin().value_or(IRMath::ivec2(0));
    const std::optional<std::uint8_t> farCell = fog.field_->peekCell(kWorldPanFarCell);
    int floorTexels = 0;
    int unexploredTexels = 0;
    countEntityTexels(demo.worldPan_.floor_, floorTexels, unexploredTexels);
    IR_LOG_INFO(
        "FOG-WORLD-PAN shot={} origin={},{} edge={} resident={} probes={} loads={} evictions={} "
        "farCell={} floorTexels={} unexploredTexels={}",
        kWorldPanShots[shotIndex].label_,
        origin.x,
        origin.y,
        IRPrefab::Fog::windowEdge(),
        stats.residentRegions_,
        stats.probes_,
        stats.loads_,
        stats.evictions_,
        farCell.has_value() ? std::to_string(*farCell) : std::string("-"),
        floorTexels,
        unexploredTexels
    );
}

// The --world-pan scene: persistence first (the root refuses a populated
// field), a cleared root, then the two discs.
void initWorldPanScene(State &demo) {
    // Adjacent segments overlap by two cells so their touching faces leave
    // no seam on the floor.
    constexpr float kSegmentOverlap = 2.0f;
    for (int segment = 0; segment < kWorldPanFloorSegments; ++segment) {
        const float centreX = static_cast<float>(kWorldPanFloorMinX) +
                              (static_cast<float>(segment) + 0.5f) * kWorldPanFloorSegmentLength;
        demo.worldPan_.floor_[static_cast<std::size_t>(segment)] = IREntity::createEntity(
            C_LocalTransform{vec3(centreX, 0.0f, kWorldPanFloorZ)},
            C_ShapeDescriptor{
                IRRender::ShapeType::BOX,
                vec4(
                    static_cast<float>(kWorldPanFloorSegmentLength) + kSegmentOverlap,
                    kWorldPanFloorWidth,
                    2.0f,
                    0.0f
                ),
                Color{150, 150, 160, 255}
            },
            C_FogField{}
        );
    }
    IR_ASSERT(
        IRPrefab::Fog::setPersistenceRoot(kWorldPanSaveRoot),
        "the --world-pan persistence root was refused"
    );
    IRPrefab::Fog::clear();
    IRPrefab::Fog::revealRadius(0, 0, kWorldPanRevealRadius);
    IRPrefab::Fog::revealRadius(kWorldPanFarCell.x, kWorldPanFarCell.y, kWorldPanRevealRadius);
}

// Runs at the render front so both platforms sit at this frame's placement
// before the raster; the transform propagates on the next UPDATE tick, well
// inside the shot's settle frames.
void driveDepthSlab(State &demo) {
    const IRMath::ivec3 inSlab = depthSlabPlacement(kDepthSlabCornerIsoOffset, kDepthSlabInZ);
    const IRMath::ivec3 outSlab = depthSlabPlacement(
        vec2(0.0f),
        -(IRPrefab::Fog::windowEdge() / 2 + kDepthSlabOutZPastHalfEdge)
    );
    IREntity::getComponent<C_LocalTransform>(demo.depthSlab_.in_).translation_ = vec3(inSlab);
    IREntity::getComponent<C_LocalTransform>(demo.depthSlab_.out_).translation_ = vec3(outSlab);
    IRPrefab::Fog::revealRadius(inSlab.x, inSlab.y, kDepthSlabRevealRadius);
}

void probeDepthSlab(const State &demo, int shotIndex) {
    const IRMath::ivec3 inSlab = IRMath::roundVec3HalfUp(
        IREntity::getComponent<C_LocalTransform>(demo.depthSlab_.in_).translation_
    );
    const IRMath::ivec3 outSlab = IRMath::roundVec3HalfUp(
        IREntity::getComponent<C_LocalTransform>(demo.depthSlab_.out_).translation_
    );
    const int inTexels = countHuePixels(kDepthSlabInHueChannel);
    const int outTexels = countHuePixels(kDepthSlabOutHueChannel);
    IR_LOG_INFO(
        "FOG-DEPTH-SLAB shot={} edge={} inSlabCovered={} inSlabTexels={} outSlabCovered={} "
        "outSlabTexels={}",
        kDepthSlabShots[shotIndex].label_,
        IRPrefab::Fog::windowEdge(),
        depthSlabCovered(inSlab) ? 1 : 0,
        inTexels,
        depthSlabCovered(outSlab) ? 1 : 0,
        outTexels
    );
}

// The --depth-slab scene: the two platforms at their yaw-0 placement (the
// render-front hook re-places them per shot).
void initDepthSlabScene(State &demo) {
    demo.depthSlab_.in_ = IREntity::createEntity(
        C_LocalTransform{vec3(depthSlabPlacement(kDepthSlabCornerIsoOffset, kDepthSlabInZ))},
        C_VoxelSetNew{kDepthSlabSize, kDepthSlabInColor, true},
        C_FogField{}
    );
    demo.depthSlab_.out_ = IREntity::createEntity(
        C_LocalTransform{vec3(depthSlabPlacement(
            vec2(0.0f),
            -(IRPrefab::Fog::windowEdge() / 2 + kDepthSlabOutZPastHalfEdge)
        ))},
        C_VoxelSetNew{kDepthSlabSize, kDepthSlabOutColor, true},
        C_FogField{}
    );
}

void initManySourcesScene(State &demo) {
    IRPrefab::Fog::clearVisionCircles();
    for (int i = 0; i < kManySources; ++i) {
        const vec2 centre = manySourceCentre(i);
        if (IRPrefab::Fog::addVisionCircle(centre.x, centre.y, kManySourcesRadius) < 0) {
            ++demo.manySources_.fieldTier_;
        }
    }
}

void probeManySources(const State &demo) {
    const auto &fog = IREntity::getComponent<C_CanvasFogOfWar>(IRRender::getActiveCanvasEntity());
    constexpr int kExtent = static_cast<int>(kManySourcesRingRadius + kManySourcesRadius) + 2;
    int fieldCells = 0;
    for (int y = -kExtent; y <= kExtent; ++y) {
        for (int x = -kExtent; x <= kExtent; ++x) {
            fieldCells += IRPrefab::Fog::getCell(x, y) == kFogStateVisible ? 1 : 0;
        }
    }
    std::string centreCells;
    for (int i = kMaxFogVisionCircles; i < kManySources; ++i) {
        const vec2 centre = manySourceCentre(i);
        const int state =
            IRPrefab::Fog::getCell(IRMath::roundHalfUp(centre.x), IRMath::roundHalfUp(centre.y));
        centreCells += (i == kMaxFogVisionCircles ? "" : ",") + std::to_string(state);
    }
    IR_LOG_INFO(
        "FOG-TIER analytic={} field={} fieldCells={} centreCells={}",
        fog.observers_.visionCircleCount_,
        demo.manySources_.fieldTier_,
        fieldCells,
        centreCells
    );
}

void initChannelProbeScene(State &demo) {
    IRPrefab::Fog::clearVisionCircles();
    IRPrefab::Fog::setVisionCircle(
        0.0f,
        0.0f,
        14.0f,
        kFogVisionEdgeDefault,
        0.0f,
        0.0f,
        kFogVisionZCostMirrorUp,
        0.0f,
        kChannelProbeMask
    );
    IRPrefab::Fog::addVisionCircle(32.0f, 0.0f, 6.0f);
    demo.channel_.field_ = IREntity::createEntity(
        C_LocalTransform{vec3(0.0f, 0.0f, 4.0f)},
        C_VoxelSetNew{IRMath::ivec3{20, 20, 2}, Color{150, 150, 160, 255}, true},
        C_FogField{}
    );
    demo.channel_.matchedBody_ = IREntity::createEntity(
        C_LocalTransform{vec3(-4.0f, 2.0f, 0.0f)},
        C_ShapeDescriptor{IRRender::ShapeType::BOX, vec4(4, 4, 8, 0), Color{80, 220, 100, 255}},
        C_FogRevealed{0.0f, false, FogOverride::NONE, false, kChannelProbeMask}
    );
    demo.channel_.defaultBody_ = IREntity::createEntity(
        C_LocalTransform{vec3(4.0f, -2.0f, 0.0f)},
        C_ShapeDescriptor{IRRender::ShapeType::BOX, vec4(4, 4, 8, 0), Color{220, 90, 90, 255}},
        C_FogRevealed{}
    );
}

void probeChannel(const State &demo) {
    int matchedTexels = 0;
    int matchedUnexplored = 0;
    int defaultTexels = 0;
    int defaultUnexplored = 0;
    int fieldTexels = 0;
    int fieldUnexplored = 0;
    const std::array matched{demo.channel_.matchedBody_};
    const std::array defaults{demo.channel_.defaultBody_};
    const std::array field{demo.channel_.field_};
    countEntityTexels(matched, matchedTexels, matchedUnexplored);
    countEntityTexels(defaults, defaultTexels, defaultUnexplored);
    countEntityTexels(field, fieldTexels, fieldUnexplored);
    const auto &matchedFog = IREntity::getComponent<C_FogRevealed>(demo.channel_.matchedBody_);
    const auto &defaultFog = IREntity::getComponent<C_FogRevealed>(demo.channel_.defaultBody_);
    IR_LOG_INFO(
        "FOG-CHANNEL-PROBE matchedShown={} defaultShown={} matchedTexels={} "
        "matchedUnexplored={} defaultTexels={} defaultUnexplored={} fieldTexels={} "
        "fieldUnexplored={}",
        matchedFog.shown_ ? 1 : 0,
        defaultFog.shown_ ? 1 : 0,
        matchedTexels,
        matchedUnexplored,
        defaultTexels,
        defaultUnexplored,
        fieldTexels,
        fieldUnexplored
    );
}

double losBenchMicros() {
    return std::chrono::duration<double, std::micro>(
               std::chrono::steady_clock::now().time_since_epoch()
    )
        .count();
}

void runLosQueryBench(State &demo) {
    if (++demo.losBench_.frameCount_ != kLosBenchFrame) {
        return;
    }
    for (int y = 0; y < kLosBenchTargetsPerAxis; ++y) {
        for (int x = 0; x < kLosBenchTargetsPerAxis; ++x) {
            const vec2 t = vec2(static_cast<float>(x), static_cast<float>(y)) /
                           static_cast<float>(kLosBenchTargetsPerAxis - 1);
            demo.losBench_.targets_[static_cast<std::size_t>(y * kLosBenchTargetsPerAxis + x)] =
                vec3((t - vec2(0.5f)) * kLosBenchTargetSpan, kLosBenchTargetZ);
        }
    }
    const vec3 eye = occlusionGroundEye();
    const int voxels =
        IREntity::getComponent<C_VoxelPool>(IRRender::getActiveCanvasEntity()).getLiveVoxelCount();
    constexpr double kTargets = static_cast<double>(kLosBenchTargetCount);
    std::array<bool, kLosBenchTargetCount> perCall{};
    std::array<bool, kLosBenchTargetCount> captured{};
    double sums[4] = {};
    int blocked = 0;
    for (int round = 0; round < kLosBenchRounds; ++round) {
        double start = losBenchMicros();
        for (int i = 0; i < kLosBenchTargetCount; ++i) {
            perCall[static_cast<std::size_t>(i)] = IRPrefab::Fog::lineOfSight(
                eye,
                demo.losBench_.targets_[static_cast<std::size_t>(i)]
            );
        }
        const double cppPerCall = (losBenchMicros() - start) / kTargets;

        start = losBenchMicros();
        IRPrefab::Fog::captureLineOfSight(demo.losBench_.view_);
        for (int i = 0; i < kLosBenchTargetCount; ++i) {
            captured[static_cast<std::size_t>(i)] = demo.losBench_.view_.visible(
                eye,
                demo.losBench_.targets_[static_cast<std::size_t>(i)]
            );
        }
        const double cppCaptured = (losBenchMicros() - start) / kTargets;

        demo.losBench_.luaReported_ = false;
        IREngine::runScript("fog_los_bench.lua");
        requireFogProbe(
            "FOG-LOS-BENCH",
            demo.losBench_.luaReported_,
            "fog_los_bench.lua did not report"
        );
        requireFogProbe(
            "FOG-LOS-BENCH",
            perCall == captured && perCall == demo.losBench_.luaPerCall_ &&
                perCall == demo.losBench_.luaCaptured_,
            "the four arms disagree on a target's verdict"
        );
        const double luaPerCall = demo.losBench_.luaPerCallMicros_ / kTargets;
        const double luaCaptured = demo.losBench_.luaCapturedMicros_ / kTargets;
        IR_LOG_INFO(
            "FOG-LOS-BENCH round={} voxels={} targets={} cppPerCallUs={:.3f} "
            "cppCapturedUs={:.3f} luaPerCallUs={:.3f} luaCapturedUs={:.3f}",
            round,
            voxels,
            kLosBenchTargetCount,
            cppPerCall,
            cppCaptured,
            luaPerCall,
            luaCaptured
        );
        sums[0] += cppPerCall;
        sums[1] += cppCaptured;
        sums[2] += luaPerCall;
        sums[3] += luaCaptured;
        blocked = kLosBenchTargetCount -
                  static_cast<int>(std::count(perCall.begin(), perCall.end(), true));
    }
    requireFogProbe(
        "FOG-LOS-BENCH",
        blocked > 0 && blocked < kLosBenchTargetCount,
        "the targets must include both an occluded and a visible verdict"
    );
    IR_LOG_INFO(
        "FOG-LOS-BENCH rounds={} voxels={} targets={} blocked={} meanCppPerCallUs={:.3f} "
        "meanCppCapturedUs={:.3f} meanLuaPerCallUs={:.3f} meanLuaCapturedUs={:.3f} PASS",
        kLosBenchRounds,
        voxels,
        kLosBenchTargetCount,
        blocked,
        sums[0] / kLosBenchRounds,
        sums[1] / kLosBenchRounds,
        sums[2] / kLosBenchRounds,
        sums[3] / kLosBenchRounds
    );
    IRWindow::closeWindow();
}

} // namespace FogDemo
