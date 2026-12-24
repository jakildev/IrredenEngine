#include "scenes.hpp"

#include <irreden/render/fog_of_war.hpp>

#include <cstdint>
#include <cstdlib>

namespace FogDemo {
namespace {

constexpr float kSurfaceProbeColorTolerance = 3.0f;
constexpr float kFogRimFadeLevel = 0.75f;

} // namespace

void requireSurfaceProbe(bool condition, const char *message) {
    if (condition) {
        return;
    }
    IR_LOG_ERROR("FOG-SURFACE-PROBE FAIL: {}", message);
    std::exit(1);
}

bool colorNear(IRMath::Color color, IRMath::vec3 expected, float tolerance) {
    const auto near = [tolerance](std::uint8_t channel, float target) {
        return IRMath::abs(static_cast<float>(channel) - target * 255.0f) <= tolerance;
    };
    return near(color.red_, expected.x) && near(color.green_, expected.y) &&
           near(color.blue_, expected.z);
}

bool colorMatches(IRMath::Color color, IRMath::vec3 expected) {
    return colorNear(color, expected, kSurfaceProbeColorTolerance);
}

bool colorEquals(IRMath::Color a, IRMath::Color b) {
    return a.red_ == b.red_ && a.green_ == b.green_ && a.blue_ == b.blue_;
}

bool carrierIsEntity(IRMath::uvec2 carrier, IREntity::EntityId entity) {
    return IRRender::decodeCarrierEntityId(carrier) == entity;
}

int rasterScale(const IRRender::FrameDataVoxelToCanvas &frameData) {
    return frameData.voxelRenderOptions_.x != 0 ? IRMath::max(frameData.voxelRenderOptions_.y, 1)
                                                : 1;
}

IRMath::vec3 canvasTexelToWorld(
    IRMath::ivec2 texel, int encoded, const IRRender::FrameDataVoxelToCanvas &frameData
) {
    const int scale = rasterScale(frameData);
    const IRMath::ivec2 frameOffset =
        frameData.trixelCanvasOffsetZ1_ +
        IRMath::ivec2(IRMath::floor(frameData.cameraTrixelOffset_ * static_cast<float>(scale)));
    const IRMath::ivec2 isoRel = texel - frameOffset;
    const int rawDepth = encoded >> 3;
    return IRMath::isoPixelToPos3D(isoRel.x, isoRel.y, static_cast<float>(rawDepth)) /
           static_cast<float>(scale);
}

IRMath::vec3 predictFieldColor(
    float state, IRMath::vec3 source, IRMath::vec3 unexplored, float hardDistPastRim
) {
    IRMath::vec3 color = IRPrefab::Fog::detail::revealStateColor(state, source, unexplored);
    const float u = 1.0f - IRMath::smoothstep(0.0f, kFogRimFadeCells, hardDistPastRim);
    return IRMath::mix(color, source, kFogRimFadeLevel * u * u);
}

} // namespace FogDemo
