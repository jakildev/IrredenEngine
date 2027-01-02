// The --ceiling-treatment scene and its probes.

#include "ceiling.hpp"
#include "scenes.hpp"

#include <irreden/ir_entity.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_profile.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/ir_system.hpp>

#include <irreden/entity/components/component_local_transform.hpp>
#include <irreden/render/camera.hpp>
#include <irreden/render/components/component_canvas_fog_of_war.hpp>
#include <irreden/render/components/component_fog_field.hpp>
#include <irreden/render/components/component_per_axis_trixel_canvases.hpp>
#include <irreden/render/components/component_triangle_canvas_textures.hpp>
#include <irreden/render/fog_of_war.hpp>
#include <irreden/render/systems/system_voxel_to_trixel.hpp>
#include <irreden/voxel/components/component_shape_descriptor.hpp>
#include <irreden/voxel/components/component_voxel_set.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <utility>
#include <vector>

using namespace IRComponents;
using IRMath::Color;
using IRMath::vec2;
using IRMath::vec3;
using IRMath::vec4;

namespace FogDemo {

// Runs at the render front, so it reads the previous frame's completed colour
// (post-FOG_TO_TRIXEL) and entity-id planes.
void probeCeilingPillarPaint(State &demo) {
    if (++demo.misc_.fogPaintProbeFrame_ != demo.capture_.warmupFrames_) {
        return;
    }
    const std::array pillar{demo.ceiling_.pillar_};
    int texels = 0;
    int painted = 0;
    countEntityTexels(pillar, texels, painted);
    IR_LOG_INFO(
        "FOG-PAINT-PROBE pillar={} texels={} painted={}",
        demo.ceiling_.pillar_,
        texels,
        painted
    );
}

void probePerAxisPaint(State &demo) {
    if (demo.misc_.fogPerAxisProbeDone_ ||
        IRMath::abs(IRPrefab::Camera::getYaw() - kEdgeZCostCeilingPaintYaw) > 0.001f) {
        return;
    }
    auto perAxis =
        IREntity::getComponentOptional<C_PerAxisTrixelCanvases>(IRRender::getCanvas("main"));
    if (!perAxis.has_value() || !perAxis.value()->isAllocated()) {
        return;
    }

    demo.misc_.fogPerAxisProbeDone_ = true;
    const std::array pillar{demo.ceiling_.pillar_};
    int pillarCells = 0;
    int pillarPainted = 0;
    int painted = 0;
    const C_PerAxisTrixelCanvases &axes = *perAxis.value();
    std::vector<IREntity::EntityId> ids;
    std::vector<Color> colors;
    for (const auto &axis : axes.axes_) {
        axis.readEntityIds(axes.size_, ids);
        axis.readColors(axes.size_, colors);
        tallyEntityTexels(ids, colors, pillar, pillarCells, pillarPainted);
        painted +=
            static_cast<int>(std::count_if(colors.begin(), colors.end(), matchesFogDebugColor));
    }
    IR_LOG_INFO(
        "FOG-PERAXIS-PROBE pillar={} pillarCells={} pillarPainted={} painted={}",
        demo.ceiling_.pillar_,
        pillarCells,
        pillarPainted,
        painted
    );
}

namespace {

// A short solid control supplies the exact occupied vertical-face carrier
// footprint on each axis. Every such cell must remain in the full cut solid;
// its top cap is excluded because a taller solid hides that face.
void probeCeilingYawSurface(State &demo) {
    const auto *stage1 =
        IRSystem::getSystemParams<IRSystem::System<IRSystem::VOXEL_TO_TRIXEL_STAGE_1>>(
            IRSystem::findSystem(IRSystem::VOXEL_TO_TRIXEL_STAGE_1)
        );
    if (stage1->frameData_.residualYaw_ == 0.0f || demo.ceiling_.yawProbeFrame_ >= 4)
        return;
    const auto &axes =
        IREntity::getComponent<C_PerAxisTrixelCanvases>(IRRender::getActiveCanvasEntity());
    if (!axes.isAllocated())
        return;
    ++demo.ceiling_.yawProbeFrame_;
    if (demo.ceiling_.yawProbeFrame_ == 1) {
        IRPrefab::Fog::clearRevealSurfaceTreatment();
        IRPrefab::Fog::setRevealSurfacePhase(0);
        IRPrefab::Fog::setVisionCircleCeiling(0, 2, 0);
        return;
    }
    if (demo.ceiling_.yawProbeFrame_ == 2) {
        for (int axis = 0; axis < 3; ++axis)
            axes.axes_[axis].readEntityIdCarriers(axes.size_, demo.ceiling_.yawCore_[axis]);
        IRPrefab::Fog::setVisionCircleCeiling(
            0,
            kCeilingHeight,
            demo.ceiling_.hard_ ? 0 : kCeilingFade
        );
        if (demo.ceiling_.revealTreatment_)
            IRPrefab::Fog::setRevealSurfaceTreatment(kRevealTreatmentDensity, kRevealTreatmentTone);
        IRPrefab::Fog::setRevealSurfacePhase(demo.ceiling_.phase_);
        return;
    }
    if (demo.ceiling_.yawProbeFrame_ != 4)
        return;
    std::array<std::vector<IRMath::uvec2>, 3> carriers;
    for (int axis = 0; axis < 3; ++axis)
        axes.axes_[axis].readEntityIdCarriers(axes.size_, carriers[axis]);
    for (const auto &[label, entity] :
         {std::pair{"centre", demo.ceiling_.centreColumn_},
          std::pair{"rim", demo.ceiling_.rimColumn_}}) {
        int core = 0, hollow = 0, caps = 0, topCaps = 0;
        for (int axis = 0; axis < 3; ++axis) {
            for (std::size_t i = 0; i < carriers[axis].size(); ++i) {
                const auto now = carriers[axis][i], control = demo.ceiling_.yawCore_[axis][i];
                const auto capBit = IRRender::kEntityIdCutFaceMaskInHighWord;
                if (carrierIsEntity(now, entity) && (now.y & capBit)) {
                    ++caps;
                    topCaps += axis == 2;
                }
                if (carrierIsEntity(control, entity) && !(control.y & capBit) && axis != 2) {
                    ++core;
                    hollow += !carrierIsEntity(now, entity);
                }
            }
        }
        IR_LOG_INFO(
            "FOG-SURFACE-PROBE route=per-axis column={} capFaces={} topCaps={} core={} hollow={}",
            label,
            caps,
            topCaps,
            core,
            hollow
        );
        requireSurfaceProbe(
            core > 0 && caps > 0 && topCaps > 0 && hollow == 0,
            "the per-axis ceiling cut is not a closed solid"
        );
    }
}

} // namespace

// Two controls precede the measured frame: uncut geometry witnesses the
// solid core, then phase zero witnesses the animated band's pixel delta.
void probeCeilingSurface(State &demo) {
    probeCeilingYawSurface(demo);
    ++demo.surfaceProbe_.frame_;
    const auto canvas = IRRender::getActiveCanvasEntity();
    const auto &textures = IREntity::getComponent<C_TriangleCanvasTextures>(canvas);
    const auto &fog = IREntity::getComponent<C_CanvasFogOfWar>(canvas);
    if (demo.surfaceProbe_.frame_ == demo.capture_.warmupFrames_ - 4) {
        IRPrefab::Fog::setVisionCircleCeiling(0, -1.0f);
        IRPrefab::Fog::setRevealSurfacePhase(0.0f);
        return;
    }
    if (demo.surfaceProbe_.frame_ == demo.capture_.warmupFrames_ - 3) {
        textures.readEntityIdCarriers(demo.ceiling_.uncutCarriers_);
        textures.readDistances(demo.ceiling_.uncutDistances_);
        IRPrefab::Fog::setVisionCircleCeiling(
            0,
            kCeilingHeight,
            demo.ceiling_.hard_ ? 0.0f : kCeilingFade
        );
        return;
    }
    if (demo.surfaceProbe_.frame_ == demo.capture_.warmupFrames_ - 2) {
        textures.readColors(demo.surfaceProbe_.controlColors_);
        textures.readEntityIdCarriers(demo.ceiling_.staticCarriers_);
        textures.readDistances(demo.ceiling_.staticDistances_);
        IRPrefab::Fog::setRevealSurfacePhase(demo.ceiling_.phase_);
        return;
    }
    if (demo.surfaceProbe_.frame_ != demo.capture_.warmupFrames_ ||
        demo.bodyProbe_.beforeColors_.empty())
        return;
    std::vector<IRMath::uvec2> carriers;
    std::vector<Color> colors;
    std::vector<int> distances;
    textures.readEntityIdCarriers(carriers);
    textures.readColors(colors);
    textures.readDistances(distances);
    const auto *stage1 =
        IRSystem::getSystemParams<IRSystem::System<IRSystem::VOXEL_TO_TRIXEL_STAGE_1>>(
            IRSystem::findSystem(IRSystem::VOXEL_TO_TRIXEL_STAGE_1)
        );
    const auto &frame = stage1->frameData_;
    const vec3 unexplored(IRMath::colorToVec4(kFogDebugUnexploredColor));
    requireSurfaceProbe(
        demo.ceiling_.uncutCarriers_.size() == carriers.size() &&
            demo.surfaceProbe_.controlColors_.size() == colors.size(),
        "ceiling controls were not captured"
    );
    const float span =
        demo.ceiling_.revealTreatment_ ? IRPrefab::Fog::detail::kFogCeilingFlickerSpan : 0.0f;
    const float bandEnd = kCeilingHeight + (demo.ceiling_.hard_ ? 0.0f : kCeilingFade) + span;
    const auto ownerAt = [&](std::size_t i, const std::vector<int> &depths) {
        const int slot = depths[i] & 3;
        const auto face =
            static_cast<IRMath::FaceId>(frame.visibleFaceIds_[slot] ^ ((depths[i] >> 2) & 1));
        const IRMath::ivec2 pixel(i % textures.size_.x, i / textures.size_.x);
        const auto iso = pixel - frame.trixelCanvasOffsetZ1_ -
                         IRMath::ivec2(IRMath::floor(frame.cameraTrixelOffset_));
        const int half = ((iso.x + iso.y) & 1) ^ (slot == IRMath::kYFace ? 1 : 0);
        const auto originIso = iso - IRMath::deformedTrixelIsoPixel(slot, half, 0.0f);
        const vec3 origin =
            IRMath::isoPixelToPos3D(originIso.x, originIso.y, float(depths[i] >> 3));
        vec3 axis(0);
        axis[slot] = 1;
        const float scale = float(IRMath::max(frame.voxelRenderOptions_.y, 1));
        const vec3 surface = (origin + 0.5f * (vec3(1) - axis)) / scale - vec3(0.5f);
        return IRMath::roundVec3HalfUp(surface - 0.5f * IRMath::faceOutwardNormal(face));
    };
    for (const auto &[label, entity] :
         {std::pair{"centre", demo.ceiling_.centreColumn_},
          std::pair{"rim", demo.ceiling_.rimColumn_}}) {
        int texels = 0, above = 0, caps = 0, hollow = 0, core = 0, highest = -1, expectedTop = -1;
        const auto &set = IREntity::getComponent<C_VoxelSetNew>(entity);
        for (const auto &position : set.globalPositions()) {
            const auto voxel = IRMath::roundVec3HalfUp(position.pos_);
            const IRPrefab::Fog::FogWindowTexel cell{
                fog.field_->getCell(IRMath::ivec2(voxel)),
                fog.field_->getCellChannels(IRMath::ivec2(voxel))
            };
            if (IRPrefab::Fog::detail::ceilingRetained(
                    fog.observers_,
                    voxel,
                    cell,
                    demo.ceiling_.phase_
                ))
                expectedTop = IRMath::max(expectedTop, int(kCeilingObserverZ) - voxel.z);
        }
        for (std::size_t i = 0; i < carriers.size(); ++i) {
            if (carrierIsEntity(carriers[i], entity)) {
                ++texels;
                const auto owner = ownerAt(i, distances);
                const int rise = int(kCeilingObserverZ) - owner.z;
                highest = IRMath::max(highest, rise);
                above += rise > expectedTop ? 1 : 0;
                caps += (carriers[i].y & IRRender::kEntityIdCutFaceMaskInHighWord) != 0u ? 1 : 0;
            }
            if (carrierIsEntity(demo.ceiling_.uncutCarriers_[i], entity)) {
                const auto owner = ownerAt(i, demo.ceiling_.uncutDistances_);
                const float rise = kCeilingObserverZ - static_cast<float>(owner.z);
                if (rise > 0.0f && rise < kCeilingHeight - span - 1.0f) {
                    ++core;
                    hollow += carrierIsEntity(carriers[i], entity) ? 0 : 1;
                }
            }
        }
        IR_LOG_INFO(
            "FOG-SURFACE-PROBE column={} texels={} top={}/{} aboveCut={} capFaces={} core={} "
            "hollow={}",
            label,
            texels,
            highest,
            expectedTop,
            above,
            caps,
            core,
            hollow
        );
        requireSurfaceProbe(highest == expectedTop, "the carrier top differs from CPU retention");
        requireSurfaceProbe(texels > 0 && core > 0, "ceiling fixture has no retained core");
        requireSurfaceProbe(above == 0, "a FIELD voxel above the ceiling envelope was rasterized");
        requireSurfaceProbe(caps > 0 && hollow == 0, "ceiling cut is not closed");
    }
    int changed = 0, outsideBand = 0;
    for (std::size_t i = 0; i < colors.size(); ++i) {
        if (colorEquals(colors[i], demo.surfaceProbe_.controlColors_[i]) &&
            carriers[i] == demo.ceiling_.staticCarriers_[i])
            continue;
        ++changed;
        bool inBand = false;
        for (int control = 0; control < 2; ++control) {
            const auto &owners = control == 0 ? carriers : demo.ceiling_.staticCarriers_;
            const auto &depths = control == 0 ? distances : demo.ceiling_.staticDistances_;
            if (!carrierIsEntity(owners[i], demo.ceiling_.centreColumn_) &&
                !carrierIsEntity(owners[i], demo.ceiling_.rimColumn_))
                continue;
            const float rise = kCeilingObserverZ - static_cast<float>(ownerAt(i, depths).z);
            inBand |= rise >= kCeilingHeight - span && rise <= bandEnd;
        }
        outsideBand += inBand ? 0 : 1;
    }
    IR_LOG_INFO(
        "FOG-SURFACE-PROBE roi=band phase={} changed={} outsideBand={}",
        demo.ceiling_.phase_,
        changed,
        outsideBand
    );
    requireSurfaceProbe(outsideBand == 0, "phase moved pixels outside the ceiling band");
    requireSurfaceProbe(
        demo.ceiling_.phase_ == 0.0f ? changed == 0 : changed > 0,
        "phase control did not match the requested animation"
    );

    const IREntity::EntityId twin = demo.ceiling_.bodyTwin_;
    int texels = 0;
    int aboveCeiling = 0;
    int painted = 0;
    int partial = 0;
    int rated = 0;
    float ratioMin = 0.0f;
    float ratioMax = 0.0f;
    for (int y = 0; y < textures.size_.y; ++y) {
        for (int x = 0; x < textures.size_.x; ++x) {
            const std::size_t i = static_cast<std::size_t>(y) * textures.size_.x + x;
            if (!carrierIsEntity(carriers[i], twin)) {
                continue;
            }
            ++texels;
            const vec3 world =
                canvasTexelToWorld(IRMath::ivec2(x, y), distances[i], stage1->frameData_);
            aboveCeiling += kCeilingObserverZ - world.z > kCeilingHeight ? 1 : 0;
            painted += colorMatches(colors[i], unexplored) ? 1 : 0;
            partial += colorEquals(colors[i], demo.bodyProbe_.beforeColors_[i]) ? 0 : 1;
            const float before = luminanceOf(demo.bodyProbe_.beforeColors_[i]);
            if (before < kBodyProbeMinLuminance) {
                continue;
            }
            const float ratio = luminanceOf(colors[i]) / before;
            ratioMin = rated == 0 ? ratio : IRMath::min(ratioMin, ratio);
            ratioMax = rated == 0 ? ratio : IRMath::max(ratioMax, ratio);
            ++rated;
        }
    }
    IR_LOG_INFO(
        "FOG-SURFACE-PROBE body=twin texels={} aboveCeiling={} painted={} partial={} "
        "ratioMin={:.3f} ratioMax={:.3f}",
        texels,
        aboveCeiling,
        painted,
        partial,
        ratioMin,
        ratioMax
    );
    requireSurfaceProbe(
        texels > 0 && aboveCeiling > 0,
        "the BODY twin does not rise above the ceiling"
    );
    requireSurfaceProbe(painted == 0 && partial == 0, "the BODY twin is sliced or treated");
    requireSurfaceProbe(rated > 0 && ratioMax - ratioMin <= 0.02f, "the BODY twin is not uniform");
}

// The --ceiling-treatment scene: one soft disc capped by a soft ceiling,
// equal-height FIELD columns at its centre and near its rim, and a governed
// BODY twin anchored on the ground under the ceiling.
void initCeilingTreatmentScene(State &demo) {
    // The offset BODY lane needs receiver cells beyond the full-height shadow;
    // clipping it at the slab edge can conceal a missing FIELD ceiling cut.
    demo.occlusion_.slab_ = createEdgeGroundSlab(
        demo.ceiling_.shadowCurved_ ? IRMath::ivec2{60, 96} : IRMath::ivec2{60, 60}
    );
    const int slot = IRPrefab::Fog::setVisionCircle(
        0.0f,
        0.0f,
        demo.ceiling_.shadow_ ? 30.0f : kCeilingVisionRadius,
        kCeilingVisionEdge,
        kCeilingObserverZ
    );
    IR_ASSERT(slot == 0, "the ceiling scene's vision circle was rejected");
    IRPrefab::Fog::setVisionCircleCeiling(
        slot,
        kCeilingHeight,
        demo.ceiling_.hard_ ? 0.0f : kCeilingFade
    );
    IRPrefab::Fog::setRevealSurfacePhase(demo.ceiling_.phase_);
    if (demo.ceiling_.shadowGrid_) {
        IRPrefab::Fog::revealRadius(0.0f, 0.0f, 4.0f);
    }
    if (demo.ceiling_.revealTreatment_) {
        IRPrefab::Fog::setRevealSurfaceTreatment(kRevealTreatmentDensity, kRevealTreatmentTone);
    }
    const auto createColumn = [](vec3 position, Color color, auto... tags) {
        return IREntity::createEntity(
            C_LocalTransform{position},
            C_VoxelSetNew{
                IRMath::ivec3{
                    kCeilingColumnFootprint,
                    kCeilingColumnFootprint,
                    kCeilingColumnHeight
                },
                color,
                IRComponents::EntityAnchor::GROUND
            },
            tags...
        );
    };
    const vec3 centrePosition = demo.ceiling_.shadow_ ? kCeilingShadowCentre : kCeilingCentreColumn;
    const vec3 rimPosition = demo.ceiling_.shadow_ ? kCeilingShadowRim : kCeilingRimColumn;
    const vec3 bodyPosition = demo.ceiling_.shadow_ ? kCeilingShadowBody : kCeilingBodyTwin;
    // Centred on the column's voxel-centre span so both stand on the slab alike.
    const vec3 cylinderLift{0.0f, 0.0f, -0.5f * (kCeilingShadowCylinder.z - 1.0f)};
    const Color centreColor{245, 155, 75, 255};
    const Color bodyColor{80, 210, 245, 255};
    if (demo.ceiling_.shadowCurved_) {
        demo.ceiling_.centreColumn_ = createFieldShape(
            centrePosition + cylinderLift,
            IRRender::ShapeType::CYLINDER,
            kCeilingShadowCylinder,
            centreColor
        );
    } else {
        demo.ceiling_.centreColumn_ = createColumn(centrePosition, centreColor, C_FogField{});
    }
    demo.ceiling_.rimColumn_ = createColumn(rimPosition, Color{120, 235, 140, 255}, C_FogField{});
    if (demo.ceiling_.shadowCurved_) {
        demo.ceiling_.bodyTwin_ = createShape(
            bodyPosition + cylinderLift,
            IRRender::ShapeType::CYLINDER,
            kCeilingShadowCylinder,
            bodyColor
        );
    } else {
        demo.ceiling_.bodyTwin_ = createColumn(bodyPosition, bodyColor);
    }
    IRPrefab::Fog::setEntityRevealGoverned(demo.ceiling_.bodyTwin_);
    if (demo.ceiling_.shadow_) {
        demo.ceiling_.shadowControl_ = IREntity::createEntity(
            C_LocalTransform{kCeilingShadowControlPosition},
            C_VoxelSetNew{
                IRMath::ivec3{
                    kCeilingColumnFootprint,
                    kCeilingColumnFootprint,
                    kCeilingShadowControlHeight
                },
                Color{245, 220, 80, 255},
                IRComponents::EntityAnchor::GROUND
            },
            C_FogField{}
        );
    }
}

} // namespace FogDemo
