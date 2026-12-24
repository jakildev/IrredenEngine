#include "scenes.hpp"

#include <irreden/ir_profile.hpp>

#include <irreden/render/components/component_triangle_canvas_textures.hpp>
#include <irreden/render/fog_of_war.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>

namespace FogDemo {
namespace {

constexpr int kFogPaintProbeTolerance = 2;
constexpr float kSurfaceProbeColorTolerance = 3.0f;
constexpr float kFogRimFadeLevel = 0.75f;

} // namespace

void requireFogProbe(const char *tag, bool condition, const char *message) {
    if (condition) {
        return;
    }
    IR_LOG_ERROR("{} FAIL: {}", tag, message);
    std::exit(1);
}

void requireSurfaceProbe(bool condition, const char *message) {
    requireFogProbe("FOG-SURFACE-PROBE", condition, message);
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

bool matchesFogDebugColor(IRMath::Color color) {
    return colorNear(
        color,
        IRMath::vec3(IRMath::colorToVec4(kFogDebugUnexploredColor)),
        static_cast<float>(kFogPaintProbeTolerance)
    );
}

// Adds the texels of one canvas plane whose decoded id is any entity in
// @p entities to @p texels, and those of them carrying the debug unexplored
// colour to @p unexplored. @p ids and @p colors are that canvas's row-major
// readbacks.
void tallyEntityTexels(
    const std::vector<IREntity::EntityId> &ids,
    const std::vector<IRMath::Color> &colors,
    std::span<const IREntity::EntityId> entities,
    int &texels,
    int &unexplored
) {
    for (std::size_t i = 0; i < ids.size(); ++i) {
        if (std::find(entities.begin(), entities.end(), ids[i]) == entities.end()) {
            continue;
        }
        ++texels;
        if (matchesFogDebugColor(colors[i])) {
            ++unexplored;
        }
    }
}

// Counts the texels of any entity in @p entities on the active canvas and how
// many of them carry the debug unexplored colour.
void countEntityTexels(std::span<const IREntity::EntityId> entities, int &texels, int &unexplored) {
    const auto &textures = IREntity::getComponent<IRComponents::C_TriangleCanvasTextures>(
        IRRender::getActiveCanvasEntity()
    );
    std::vector<IREntity::EntityId> ids;
    std::vector<IRMath::Color> colors;
    textures.readEntityIds(ids);
    textures.readColors(colors);
    texels = 0;
    unexplored = 0;
    tallyEntityTexels(ids, colors, entities, texels, unexplored);
}

float luminanceOf(IRMath::Color color) {
    return 0.299f * static_cast<float>(color.red_) + 0.587f * static_cast<float>(color.green_) +
           0.114f * static_cast<float>(color.blue_);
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
