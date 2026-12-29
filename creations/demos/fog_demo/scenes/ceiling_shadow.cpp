// The --ceiling-shadow probe: the sun-shadow footprints of the ceiling-cut
// columns against the cut-height control and the BODY twin.

#include "ceiling.hpp"
#include "scenes.hpp"

#include <irreden/ir_entity.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_profile.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/ir_system.hpp>

#include <irreden/render/components/component_canvas_fog_of_war.hpp>
#include <irreden/render/components/component_canvas_sun_shadow.hpp>
#include <irreden/render/components/component_triangle_canvas_textures.hpp>
#include <irreden/render/fog_of_war.hpp>
#include <irreden/render/shape_sample_probe.hpp>
#include <irreden/render/systems/system_bake_sun_shadow_map.hpp>
#include <irreden/render/systems/system_trixel_to_framebuffer.hpp>
#include <irreden/render/systems/system_voxel_to_trixel.hpp>
#include <irreden/voxel/components/component_voxel_set.hpp>

#include <algorithm>
#include <cstddef>
#include <vector>

using namespace IRComponents;
using IRMath::Color;
using IRMath::vec2;
using IRMath::vec3;

namespace FogDemo {
namespace {

struct ShadowFootprintReading {
    int texels_ = 0;
    float reach_ = -1.0f;
    float receiverReach_ = -1.0f;
    int capWitnesses_ = 0;
    int capWitnessesLit_ = 0;
    float expectedReach_ = -1.0f;
};

// The main framebuffer's colours as the last composite left them, in texture
// row order. Waits for the GPU.
IRMath::ivec2 readCompositedFrame(std::vector<Color> &colors) {
    const auto &framebuffer = IREntity::getComponent<C_TrixelCanvasFramebuffer>("mainFramebuffer");
    const IRMath::ivec2 size = framebuffer.getResolutionPlusBuffer();
    colors.resize(static_cast<std::size_t>(size.x) * static_cast<std::size_t>(size.y));
    IRRender::device()->finish();
    framebuffer.getTextureColor().getSubImage2D(
        0,
        0,
        size.x,
        size.y,
        IRRender::PixelDataFormat::RGBA,
        IRRender::PixelDataType::UNSIGNED_BYTE,
        colors.data()
    );
    return size;
}

} // namespace

// Runs at the render front, so each frame it reads is the previous one's.
// Without a surface route the receivers' sun shadow is the canvas's sampled
// factor. On a surface route that texture holds no query for a cardinal voxel
// surface and the shadow exists only in the composite, so the reading is the
// set of receiver pixels that sun shadows change: one frame is drawn with them
// off and compared with the next.
void probeCeilingShadow(State &demo) {
    const int probeFrame = ++demo.shadowProbe_.frame_;
    if (probeFrame == demo.capture_.warmupFrames_ - 2) {
        demo.shadowProbe_.composited_ =
            IRSystem::getSystemParams<IRSystem::System<IRSystem::TRIXEL_TO_FRAMEBUFFER>>(
                IRSystem::findSystem(IRSystem::TRIXEL_TO_FRAMEBUFFER)
            )
                ->cardinalLightingEnabled_;
        if (demo.shadowProbe_.composited_) {
            demo.shadowProbe_.sunShadows_ = IRRender::getSunShadowsEnabled();
            IRRender::setSunShadowsEnabled(false);
        }
        return;
    }
    if (probeFrame == demo.capture_.warmupFrames_ - 1 && demo.shadowProbe_.composited_) {
        readCompositedFrame(demo.shadowProbe_.unshadowedFrame_);
        IRRender::setSunShadowsEnabled(demo.shadowProbe_.sunShadows_);
        return;
    }
    if (probeFrame != demo.capture_.warmupFrames_) {
        return;
    }

    const IREntity::EntityId canvas = IRRender::getActiveCanvasEntity();
    const auto &textures = IREntity::getComponent<C_TriangleCanvasTextures>(canvas);
    const auto &shadow = IREntity::getComponent<C_CanvasSunShadow>(canvas);
    std::vector<IREntity::EntityId> ids;
    std::vector<int> distances;
    std::vector<Color> factors;
    std::vector<Color> shadowedFrame;
    IRMath::ivec2 frameSize(0);
    IRPrefab::ShapeSampleProbe::GatherMap gatherMap;
    const bool surfaceRoute =
        IRSystem::getSystemParams<IRSystem::System<IRSystem::TRIXEL_TO_FRAMEBUFFER>>(
            IRSystem::findSystem(IRSystem::TRIXEL_TO_FRAMEBUFFER)
        )
            ->cardinalLightingEnabled_;
    requireFogProbe(
        "FOG-SHADOW-PROBE",
        surfaceRoute == demo.shadowProbe_.composited_,
        "the surface route changed during the reading, or the warmup is under three frames"
    );
    if (demo.shadowProbe_.composited_) {
        frameSize = readCompositedFrame(shadowedFrame);
        requireFogProbe(
            "FOG-SHADOW-PROBE",
            shadowedFrame.size() == demo.shadowProbe_.unshadowedFrame_.size(),
            "the main framebuffer was resized during the reading"
        );
        gatherMap = IRPrefab::ShapeSampleProbe::gatherMap(canvas, textures.size_);
    } else {
        shadow.readFactorsSynced(factors);
    }
    IR_LOG_INFO(
        "FOG-SHADOW-PROBE reading={}",
        demo.shadowProbe_.composited_ ? "composited" : "sampled"
    );
    textures.readEntityIds(ids);
    textures.readDistances(distances);
    // 1 shadowed, 0 lit, -1 when the texel lies outside the composited frame.
    const auto sunShadowAt = [&](int x, int y, std::size_t texel) {
        if (!demo.shadowProbe_.composited_) {
            return factors[texel].red_ >= 250 ? 0 : 1;
        }
        const vec2 fragment = vec2(gatherMap.canvasFromPixel_) +
                              (vec2(x, y) + 0.5f - 0.5f * vec2(textures.size_)) /
                                  vec2(gatherMap.canvasFromPixel_.z, gatherMap.canvasFromPixel_.w) *
                                  vec2(1.0f, -1.0f);
        const IRMath::ivec2 pixel(
            static_cast<int>(IRMath::floor(fragment.x)),
            static_cast<int>(IRMath::floor(static_cast<float>(frameSize.y) - fragment.y))
        );
        if (pixel.x < 0 || pixel.y < 0 || pixel.x >= frameSize.x || pixel.y >= frameSize.y) {
            return -1;
        }
        const std::size_t framePixel =
            static_cast<std::size_t>(IRRender::compositeDepthTextureRow(pixel.y, frameSize.y)) *
                static_cast<std::size_t>(frameSize.x) +
            static_cast<std::size_t>(pixel.x);
        return colorEquals(
                   shadowedFrame[framePixel],
                   demo.shadowProbe_.unshadowedFrame_[framePixel]
               )
                   ? 0
                   : 1;
    };

    const auto *stage1 =
        IRSystem::getSystemParams<IRSystem::System<IRSystem::VOXEL_TO_TRIXEL_STAGE_1>>(
            IRSystem::findSystem(IRSystem::VOXEL_TO_TRIXEL_STAGE_1)
        );
    const auto &frame = stage1->frameData_;
    requireFogProbe(
        "FOG-SHADOW-PROBE",
        frame.voxelRenderOptions_.x != 0 && frame.voxelRenderOptions_.y == 1 &&
            frame.rasterYaw_ == 0.0f && frame.residualYaw_ == 0.0f,
        "the ceiling-shadow oracle requires the density-one cardinal fixture"
    );
    const auto &fog = IREntity::getComponent<C_CanvasFogOfWar>(canvas);
    const auto retainedCells = [&](IREntity::EntityId entity, vec3 origin, bool cut) {
        std::vector<IRMath::ivec3> cells;
        const auto &set = IREntity::getComponent<C_VoxelSetNew>(entity);
        for (const auto &position : set.globalPositions()) {
            const auto center = IRMath::roundVec3HalfUp(position.pos_);
            const IRPrefab::Fog::FogWindowTexel cell{
                fog.field_->getCell(IRMath::ivec2(center)),
                fog.field_->getCellChannels(IRMath::ivec2(center))
            };
            if (cut && !IRPrefab::Fog::detail::ceilingRetained(fog.observers_, center, cell, 0.0f))
                continue;
            cells.push_back(center - IRMath::ivec3(origin));
        }
        std::sort(cells.begin(), cells.end(), [](auto a, auto b) {
            if (a.x != b.x)
                return a.x < b.x;
            if (a.y != b.y)
                return a.y < b.y;
            return a.z < b.z;
        });
        return cells;
    };
    const auto controlCells =
        retainedCells(demo.ceiling_.shadowControl_, kCeilingShadowControlPosition, false);
    requireFogProbe(
        "FOG-SHADOW-PROBE",
        demo.ceiling_.revealTreatment_ ||
            (controlCells.size() ==
                 static_cast<std::size_t>(
                     kCeilingColumnFootprint * kCeilingColumnFootprint * kCeilingShadowControlHeight
                 ) &&
             retainedCells(demo.ceiling_.rimColumn_, kCeilingShadowRim, true) == controlCells &&
             (demo.ceiling_.shadowCurved_ || demo.ceiling_.shadowGrid_ ||
              retainedCells(demo.ceiling_.centreColumn_, kCeilingShadowCentre, true) ==
                  controlCells)),
        "the authored control differs from the translated ceiling-retained occupancy"
    );
    const auto floorSample = [&](IRMath::ivec2 pixel, int encoded) {
        const auto frameOffset =
            frame.trixelCanvasOffsetZ1_ + IRMath::ivec2(IRMath::floor(frame.cameraTrixelOffset_));
        const auto iso = pixel - frameOffset;
        const int half = (iso.x + iso.y) & 1;
        const auto originIso = iso - IRMath::deformedTrixelIsoPixel(IRMath::kZFace, half, 0.0f);
        // A density-one top microface has its center half a voxel above its
        // stored plane origin; both published halves name that one surface.
        return IRMath::isoPixelToPos3D(originIso.x, originIso.y, static_cast<float>(encoded >> 3)) -
               vec3(0.0f, 0.0f, 0.5f);
    };
    const float capZ =
        kCeilingObserverZ - static_cast<float>(kCeilingShadowControlHeight - 1) - 0.5f;
    // Inset by half a cell from the finite footprint to exclude edge ambiguity.
    const vec2 capInteriorMin = vec2(controlCells.front());
    const vec2 capInteriorMax = vec2(controlCells.back());
    const vec3 sun = IRRender::getSunDirection();
    vec2 shadowDirection = -vec2(sun);
    shadowDirection /= IRMath::length(shadowDirection);
    const vec2 lateral{-shadowDirection.y, shadowDirection.x};
    const IREntity::EntityId slab = demo.occlusion_.slab_;
    const auto read = [&](vec3 origin, const std::vector<IRMath::ivec3> &retained) {
        ShadowFootprintReading reading;
        for (int y = 0; y < textures.size_.y; ++y) {
            for (int x = 0; x < textures.size_.x; ++x) {
                const std::size_t i = static_cast<std::size_t>(y) * textures.size_.x + x;
                if (ids[i] != slab || (distances[i] & 7) != IRMath::kZFace) {
                    continue;
                }
                const vec3 world = floorSample(IRMath::ivec2(x, y), distances[i]);
                const vec2 delta = vec2(world) - vec2(origin);
                const float along = IRMath::dot(delta, shadowDirection);
                if (along < 0.0f || IRMath::abs(IRMath::dot(delta, lateral)) > 1.5f) {
                    continue;
                }
                const int sunShadow = sunShadowAt(x, y, i);
                if (sunShadow < 0) {
                    continue;
                }
                reading.receiverReach_ = IRMath::max(reading.receiverReach_, along);
                // Independent slab intersection over the CPU-retained solid,
                // evaluated on this lane's actual receiver samples. It includes
                // finite floor extent and treatment holes in the expected reach.
                for (const auto cell : retained) {
                    const vec3 delta = world - (vec3(cell) + origin);
                    float near = 0.0f, far = 1.0e20f;
                    for (int axis = 0; axis < 3; ++axis) {
                        const float a = (-0.5f - delta[axis]) / sun[axis];
                        const float b = (0.5f - delta[axis]) / sun[axis];
                        near = IRMath::max(near, IRMath::min(a, b));
                        far = IRMath::min(far, IRMath::max(a, b));
                    }
                    if (near <= far && far > 0.0f) {
                        reading.expectedReach_ = IRMath::max(reading.expectedReach_, along);
                        break;
                    }
                }
                // Interior cap hits cannot be supplied by the retained side
                // walls: the sun ray exits those walls above the cut plane.
                const vec2 capHit = vec2(world + sun * ((capZ - world.z) / sun.z) - origin);
                if (capHit.x > capInteriorMin.x && capHit.x < capInteriorMax.x &&
                    capHit.y > capInteriorMin.y && capHit.y < capInteriorMax.y) {
                    ++reading.capWitnesses_;
                    reading.capWitnessesLit_ += sunShadow == 0 ? 1 : 0;
                }
                if (sunShadow == 0)
                    continue;
                ++reading.texels_;
                reading.reach_ = IRMath::max(reading.reach_, along);
            }
        }
        return reading;
    };

    const ShadowFootprintReading centre = read(
        kCeilingShadowCentre,
        demo.ceiling_.shadowCurved_
            ? std::vector<IRMath::ivec3>{}
            : retainedCells(demo.ceiling_.centreColumn_, kCeilingShadowCentre, true)
    );
    const ShadowFootprintReading rim =
        read(kCeilingShadowRim, retainedCells(demo.ceiling_.rimColumn_, kCeilingShadowRim, true));
    const ShadowFootprintReading control = read(kCeilingShadowControlPosition, controlCells);
    const ShadowFootprintReading body = read(
        kCeilingShadowBody,
        demo.ceiling_.shadowCurved_
            ? std::vector<IRMath::ivec3>{}
            : retainedCells(demo.ceiling_.bodyTwin_, kCeilingShadowBody, false)
    );
    IR_LOG_INFO(
        "FOG-SHADOW-PROBE cap witnesses centre={}/{} rim={}/{} control={}/{}",
        centre.capWitnessesLit_,
        centre.capWitnesses_,
        rim.capWitnessesLit_,
        rim.capWitnesses_,
        control.capWitnessesLit_,
        control.capWitnesses_
    );
    for (const auto &reading : {rim, control}) {
        requireFogProbe(
            "FOG-SHADOW-PROBE",
            demo.ceiling_.revealTreatment_ ||
                (reading.capWitnesses_ > 0 && reading.capWitnessesLit_ == 0),
            "a voxel cut-cap interior is missing its geometrically required shadow"
        );
    }
    if (!demo.ceiling_.shadowCurved_ && !demo.ceiling_.shadowGrid_ &&
        !demo.ceiling_.revealTreatment_) {
        requireFogProbe(
            "FOG-SHADOW-PROBE",
            centre.capWitnesses_ > 0 && centre.capWitnessesLit_ == 0,
            "the centre cut cap is missing its geometrically required shadow"
        );
    }
    const auto *baker = IRSystem::getSystemParams<IRSystem::System<IRSystem::BAKE_SUN_SHADOW_MAP>>(
        IRSystem::findSystem(IRSystem::BAKE_SUN_SHADOW_MAP)
    );
    const float sunTexel = IRMath::max(
        baker->frameData_.cascadeTexelSize_0_.x,
        baker->frameData_.cascadeTexelSize_0_.y
    );
    IR_LOG_INFO(
        "FOG-SHADOW-PROBE casters={} centre={}:{:.3f} rim={}:{:.3f} control={}:{:.3f} "
        "body=twin {}:{:.3f} sunTexel={:.3f}",
        demo.ceiling_.shadowCurved_ ? "cylinder" : "voxel",
        centre.texels_,
        centre.reach_,
        rim.texels_,
        rim.reach_,
        control.texels_,
        control.reach_,
        body.texels_,
        body.reach_,
        sunTexel
    );
    requireFogProbe(
        "FOG-SHADOW-PROBE",
        centre.texels_ > 0 && rim.texels_ > 0 && control.texels_ > 0 && body.texels_ > 0,
        "a shadow footprint lane is empty"
    );
    if (demo.ceiling_.revealTreatment_ || demo.ceiling_.shadowGrid_) {
        IR_LOG_INFO(
            "FOG-SHADOW-PROBE retained-oracle centre={:.3f}/{:.3f} rim={:.3f}/{:.3f}",
            centre.reach_,
            centre.expectedReach_,
            rim.reach_,
            rim.expectedReach_
        );
        for (const auto &reading : {centre, rim})
            requireFogProbe(
                "FOG-SHADOW-PROBE",
                reading.expectedReach_ > 0.0f &&
                    IRMath::abs(reading.reach_ - reading.expectedReach_) <= sunTexel,
                "treated shadow differs from the CPU-retained solid"
            );
    }
    requireFogProbe(
        "FOG-SHADOW-PROBE",
        demo.ceiling_.revealTreatment_ || IRMath::abs(rim.reach_ - control.reach_) <= sunTexel,
        "the cut rim footprint differs from the cut-height control by more than one sun texel"
    );
    // A cylinder's footprint differs from the voxel control, so compare identical
    // curved casters. The BODY twin must keep at least half the throw of its
    // height above the static retained boundary.
    if (demo.ceiling_.shadowCurved_) {
        // Unlike the voxel oracle, this comparison needs both complete shadows.
        for (const auto &reading : {centre, body}) {
            requireFogProbe(
                "FOG-SHADOW-PROBE",
                reading.receiverReach_ > reading.reach_ + sunTexel,
                "the finite receiver clips a curved shadow footprint lane"
            );
        }
        const float throwPerHeight = IRMath::length(vec2(sun)) / IRMath::abs(sun.z);
        const float riseAboveCut =
            kCeilingShadowCylinderHeight - 1.0f - (float(kCeilingShadowControlHeight - 1));
        const float minGap = 0.5f * riseAboveCut * throwPerHeight;
        IR_LOG_INFO(
            "FOG-SHADOW-PROBE curved gap={:.3f} min={:.3f} receiver={:.3f}/{:.3f}",
            body.reach_ - centre.reach_,
            minGap,
            centre.receiverReach_,
            body.receiverReach_
        );
        requireFogProbe(
            "FOG-SHADOW-PROBE",
            body.reach_ - centre.reach_ > minGap,
            "the curved BODY caster did not outreach its cut FIELD twin"
        );
    } else {
        requireFogProbe(
            "FOG-SHADOW-PROBE",
            demo.ceiling_.revealTreatment_ || demo.ceiling_.shadowGrid_ ||
                IRMath::abs(centre.reach_ - control.reach_) <= sunTexel,
            "the cut centre footprint differs from the cut-height control by more than one "
            "sun texel"
        );
    }
    requireFogProbe(
        "FOG-SHADOW-PROBE",
        body.reach_ > control.reach_ + sunTexel,
        "the BODY twin did not retain its full-height shadow"
    );
}

} // namespace FogDemo
