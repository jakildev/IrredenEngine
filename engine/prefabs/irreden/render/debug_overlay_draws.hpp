#ifndef IR_PREFAB_DEBUG_OVERLAY_DRAWS_H
#define IR_PREFAB_DEBUG_OVERLAY_DRAWS_H

// Immediate-mode debug-overlay draw surface (`namespace IRDebug`). Lives apart
// from the `System<DEBUG_OVERLAY>` flush that consumes it so non-render
// translation units — notably the Lua binding in
// `engine/script/include/irreden/script/lua_debug_overlay_bindings.hpp` — can
// issue debug draws without pulling in the flush's GPU headers (`buffer.hpp` /
// `shader.hpp` / `vao.hpp`).
//
// Every draw here is pure CPU buffering: it appends a record to the world's
// `C_DebugDrawQueue` singleton and performs no render work. The
// `System<DEBUG_OVERLAY>` flush creates that queue in its `create()`, owns all
// GPU work and owns clearing: it consumes and empties the queue each RENDER
// tick. In a world without that system there is no queue, and a draw is
// dropped without creating one, so a draw never creates an entity mid-tick.
//
// IMMEDIATE MODE: a draw survives exactly one flush. It persists on screen
// only if re-issued every frame by a system ordered BEFORE `DEBUG_OVERLAY` in
// the RENDER pipeline.
//
// Each `draw*` without a queue argument looks the queue up once. A caller
// issuing many draws resolves `queueOrNull()` once and passes the queue to the
// `C_DebugDrawQueue &` overloads.
//
// Math types are explicitly `IRMath::`-qualified here. The system header's
// file-scope `using namespace IRMath;` deliberately stays behind in that
// header, so including this one does not inject the namespace into a
// consumer's TU.

#include <irreden/ir_entity.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/render/components/component_debug_draw_queue.hpp>
#include <irreden/render/components/component_screen_space_marker.hpp>

#include <array>
#include <vector>

namespace IRDebug {

struct DebugVertex {
    float x, y;
    float r, g, b, a;
};

// The world's queue, or null when no `System<DEBUG_OVERLAY>` created one. No
// lookup here registers a component type or creates an entity.
inline IRComponents::C_DebugDrawQueue *queueOrNull() {
    IREntity::EntityManager &manager = IREntity::getEntityManager();
    const IREntity::ComponentId type =
        manager.findComponentType<IRComponents::C_DebugDrawQueue>();
    if (type == IREntity::kNullComponent)
        return nullptr;
    const IREntity::EntityId entity = manager.getSingletonByComponentIdOrNull(type);
    if (entity == IREntity::kNullEntity)
        return nullptr;
    return IREntity::getComponentOptional<IRComponents::C_DebugDrawQueue>(entity).value_or(
        nullptr
    );
}

// The world's queue, created on first use: call it on the main thread outside
// a tick. `System<DEBUG_OVERLAY>::create()` is the owner that creates it; a
// queue nothing flushes grows every frame.
inline IRComponents::C_DebugDrawQueue &ensureQueue() {
    return IREntity::singleton<IRComponents::C_DebugDrawQueue>();
}

inline std::vector<DebugLine3D> &getLines() {
    return ensureQueue().lines_;
}

inline std::vector<DebugCircle3D> &getCircles() {
    return ensureQueue().circles_;
}

inline std::vector<DebugTriangle3D> &getTriangles() {
    return ensureQueue().triangles_;
}

inline std::vector<DebugLine2D> &getScreenLines() {
    return ensureQueue().screenLines_;
}

inline std::vector<DebugTriangle2D> &getScreenTriangles() {
    return ensureQueue().screenTriangles_;
}

inline void drawLine3D(
    IRComponents::C_DebugDrawQueue &queue,
    IRMath::vec3 from,
    IRMath::vec3 to,
    float r,
    float g,
    float b,
    float a = 1.0f
) {
    queue.lines_.push_back({from, to, r, g, b, a});
}

inline void
drawLine3D(IRMath::vec3 from, IRMath::vec3 to, float r, float g, float b, float a = 1.0f) {
    if (auto *queue = queueOrNull())
        drawLine3D(*queue, from, to, r, g, b, a);
}

inline void drawCircle3D(
    IRComponents::C_DebugDrawQueue &queue,
    IRMath::vec3 center,
    float radius,
    float r,
    float g,
    float b,
    float a = 1.0f,
    int segments = 32
) {
    queue.circles_.push_back({center, radius, r, g, b, a, segments});
}

inline void drawCircle3D(
    IRMath::vec3 center, float radius, float r, float g, float b, float a = 1.0f, int segments = 32
) {
    if (auto *queue = queueOrNull())
        drawCircle3D(*queue, center, radius, r, g, b, a, segments);
}

inline void drawTriangle3D(
    IRComponents::C_DebugDrawQueue &queue,
    IRMath::vec3 a,
    IRMath::vec3 b,
    IRMath::vec3 c,
    float r,
    float g,
    float bColor,
    float aColor = 1.0f
) {
    queue.triangles_.push_back({a, b, c, r, g, bColor, aColor});
}

inline void drawTriangle3D(
    IRMath::vec3 a,
    IRMath::vec3 b,
    IRMath::vec3 c,
    float r,
    float g,
    float bColor,
    float aColor = 1.0f
) {
    if (auto *queue = queueOrNull())
        drawTriangle3D(*queue, a, b, c, r, g, bColor, aColor);
}

inline void drawLineScreen(
    IRComponents::C_DebugDrawQueue &queue,
    IRMath::vec2 from,
    IRMath::vec2 to,
    float r,
    float g,
    float b,
    float a = 1.0f
) {
    queue.screenLines_.push_back({from, to, r, g, b, a});
}

inline void
drawLineScreen(IRMath::vec2 from, IRMath::vec2 to, float r, float g, float b, float a = 1.0f) {
    if (auto *queue = queueOrNull())
        drawLineScreen(*queue, from, to, r, g, b, a);
}

inline void drawTriangleScreen(
    IRComponents::C_DebugDrawQueue &queue,
    IRMath::vec2 a,
    IRMath::vec2 b,
    IRMath::vec2 c,
    float r,
    float g,
    float bColor,
    float aColor = 1.0f
) {
    queue.screenTriangles_.push_back({a, b, c, r, g, bColor, aColor});
}

inline void drawTriangleScreen(
    IRMath::vec2 a,
    IRMath::vec2 b,
    IRMath::vec2 c,
    float r,
    float g,
    float bColor,
    float aColor = 1.0f
) {
    if (auto *queue = queueOrNull())
        drawTriangleScreen(*queue, a, b, c, r, g, bColor, aColor);
}

inline void drawRectScreen(
    IRComponents::C_DebugDrawQueue &queue,
    const IRMath::vec2 min,
    const IRMath::vec2 max,
    const IRMath::vec4 fillColor,
    const IRMath::vec4 borderColor
) {
    const IRMath::vec2 topLeft(min.x, max.y);
    const IRMath::vec2 topRight(max.x, max.y);
    const IRMath::vec2 bottomLeft(min.x, min.y);
    const IRMath::vec2 bottomRight(max.x, min.y);

    drawTriangleScreen(
        queue,
        bottomLeft,
        bottomRight,
        topRight,
        fillColor.r,
        fillColor.g,
        fillColor.b,
        fillColor.a
    );
    drawTriangleScreen(
        queue,
        bottomLeft,
        topRight,
        topLeft,
        fillColor.r,
        fillColor.g,
        fillColor.b,
        fillColor.a
    );

    const auto border = [&](IRMath::vec2 from, IRMath::vec2 to) {
        drawLineScreen(queue, from, to, borderColor.r, borderColor.g, borderColor.b, borderColor.a);
    };
    border(bottomLeft, bottomRight);
    border(bottomRight, topRight);
    border(topRight, topLeft);
    border(topLeft, bottomLeft);
}

inline void drawRectScreen(
    const IRMath::vec2 min,
    const IRMath::vec2 max,
    const IRMath::vec4 fillColor,
    const IRMath::vec4 borderColor
) {
    if (auto *queue = queueOrNull())
        drawRectScreen(*queue, min, max, fillColor, borderColor);
}

// framebufferScale converts logical window points to physical framebuffer pixels.
// Screen primitives use bottom-up Y; marker coordinates use top-down Y.
inline void drawScreenMarker(
    IRComponents::C_DebugDrawQueue &queue,
    const IRComponents::C_ScreenSpaceMarker &marker,
    IRMath::vec2 framebufferSize,
    IRMath::vec2 framebufferScale
) {
    if (!marker.visible_)
        return;
    IRMath::vec2 center = marker.windowPoint_ * framebufferScale;
    center.y = framebufferSize.y - center.y;
    const IRMath::vec4 color = IRMath::vec4(
                                   marker.color_.red_,
                                   marker.color_.green_,
                                   marker.color_.blue_,
                                   marker.color_.alpha_
                               ) /
                               255.0f;
    const auto bar = [&](IRMath::vec2 halfExtent) {
        const auto extent = halfExtent * framebufferScale;
        drawRectScreen(queue, center - extent, center + extent, color, IRMath::vec4(0.0f));
    };
    bar(IRMath::vec2(marker.radiusPoints_, 1.0f));
    bar(IRMath::vec2(1.0f, marker.radiusPoints_));
}

inline void drawScreenMarker(
    const IRComponents::C_ScreenSpaceMarker &marker,
    IRMath::vec2 framebufferSize,
    IRMath::vec2 framebufferScale
) {
    if (auto *queue = queueOrNull())
        drawScreenMarker(*queue, marker, framebufferSize, framebufferScale);
}

inline void drawDotScreen(
    IRComponents::C_DebugDrawQueue &queue, IRMath::vec2 center, float radius, IRMath::vec4 color
) {
    drawTriangleScreen(
        queue,
        center + IRMath::vec2(-radius, 0),
        center + IRMath::vec2(radius, 0),
        center + IRMath::vec2(0, radius),
        color.r,
        color.g,
        color.b,
        color.a
    );
    drawTriangleScreen(
        queue,
        center + IRMath::vec2(-radius, 0),
        center + IRMath::vec2(0, -radius),
        center + IRMath::vec2(radius, 0),
        color.r,
        color.g,
        color.b,
        color.a
    );
}

inline void drawDotScreen(IRMath::vec2 center, float radius, IRMath::vec4 color) {
    if (auto *queue = queueOrNull())
        drawDotScreen(*queue, center, radius, color);
}

inline void drawDiamond3D(
    IRComponents::C_DebugDrawQueue &queue,
    IRMath::vec3 center,
    float radius,
    float r,
    float g,
    float b,
    float a = 1.0f
) {
    const IRMath::vec3 xPos = center + IRMath::vec3(radius, 0.0f, 0.0f);
    const IRMath::vec3 yPos = center + IRMath::vec3(0.0f, radius, 0.0f);
    const IRMath::vec3 xNeg = center + IRMath::vec3(-radius, 0.0f, 0.0f);
    const IRMath::vec3 yNeg = center + IRMath::vec3(0.0f, -radius, 0.0f);

    drawTriangle3D(queue, xPos, yPos, xNeg, r, g, b, a);
    drawTriangle3D(queue, xPos, xNeg, yNeg, r, g, b, a);
}

inline void
drawDiamond3D(IRMath::vec3 center, float radius, float r, float g, float b, float a = 1.0f) {
    if (auto *queue = queueOrNull())
        drawDiamond3D(*queue, center, radius, r, g, b, a);
}

inline void drawPath3D(
    IRComponents::C_DebugDrawQueue &queue,
    const std::vector<IRMath::vec3> &points,
    float r,
    float g,
    float b,
    float a = 1.0f
) {
    for (size_t i = 0; i + 1 < points.size(); i++) {
        drawLine3D(queue, points[i], points[i + 1], r, g, b, a);
    }
}

inline void
drawPath3D(const std::vector<IRMath::vec3> &points, float r, float g, float b, float a = 1.0f) {
    if (auto *queue = queueOrNull())
        drawPath3D(*queue, points, r, g, b, a);
}

inline void clear() {
    if (auto *queue = queueOrNull())
        queue->clear();
}

/// The window point @p worldPos projects to: @ref IRRender::worldPos3DToMouseScreenPx,
/// the cursor space (window points, top-left origin). Not the `draw*Screen`
/// space, which is viewport pixels with a bottom-up y.
inline IRMath::vec2 worldToScreen(IRMath::vec3 worldPos) {
    return IRMath::vec2(IRRender::worldPos3DToMouseScreenPx(worldPos));
}

constexpr std::size_t kDebugOverlayMaxVertices = 512 * 1024;
constexpr std::size_t kDebugOverlayTriangleVertexCount = 3;
constexpr std::size_t kDebugOverlayLineVertexCount = 2;
// When we overflow the fixed upload buffer, keep half the budget available for lines.
constexpr std::size_t kDebugOverlayTriangleVertexBudget = kDebugOverlayMaxVertices / 2;

constexpr int kCircleLutMaxSegments = 32;
// A closed polygon needs three sides. The floor also keeps `segments` off the
// divisor in `circleUnitPoint` — 0 was an integer division by zero (SIGFPE) for
// any caller that reached it.
constexpr int kMinCircleSegments = 3;

struct CircleLut {
    std::array<float, kCircleLutMaxSegments + 1> cosTable;
    std::array<float, kCircleLutMaxSegments + 1> sinTable;
};

inline const CircleLut &getCircleLut() {
    static const CircleLut lut = []() {
        CircleLut t{};
        for (int i = 0; i <= kCircleLutMaxSegments; ++i) {
            float angle = static_cast<float>(i) * (IRMath::kTwoPi / kCircleLutMaxSegments);
            t.cosTable[i] = IRMath::cos(angle);
            t.sinTable[i] = IRMath::sin(angle);
        }
        return t;
    }();
    return lut;
}

// Unit-circle point for vertex `i` of a `segs`-segment circle. `segs` must
// already be clamped to [kMinCircleSegments, kCircleLutMaxSegments].
//
// The table is addressable only at a whole-number stride, so it serves segment
// counts that divide it evenly (32 — the default — 16, 8, 4). Any other count
// stepped by `kCircleLutMaxSegments / segs` truncates and closes the ring short
// of a full turn: 12 segments ended at 270 degrees while documenting itself as
// a circle. Those counts evaluate the angle directly instead; the divisor cases
// keep reading the table.
//
// `lut` is caller-supplied so a per-vertex loop hoists `getCircleLut()`'s
// static-init guard load out of the inner path; the non-divisor arm ignores it.
inline IRMath::vec2 circleUnitPoint(int i, int segs, const CircleLut &lut) {
    if (kCircleLutMaxSegments % segs == 0) {
        const int index = (i * (kCircleLutMaxSegments / segs)) % kCircleLutMaxSegments;
        return IRMath::vec2{lut.cosTable[index], lut.sinTable[index]};
    }
    const float angle = static_cast<float>(i) * (IRMath::kTwoPi / static_cast<float>(segs));
    return IRMath::vec2{IRMath::cos(angle), IRMath::sin(angle)};
}

struct WorldToScreenCache {
    IRMath::vec2 stepSize;
    IRMath::vec2 screenCenter;
    IRMath::vec2 camIso;
    IRMath::vec2 stepSizeFlipped;

    void refresh() {
        stepSize = IRMath::vec2(IRRender::getTriangleStepSizeScreen());
        IRMath::vec2 viewport = IRMath::vec2(IRRender::getViewport());
        screenCenter = viewport * 0.5f;
        camIso = IRRender::getEffectiveCameraIso();
        stepSizeFlipped = IRMath::isoDeltaToScreenDelta(IRMath::vec2(1.0f), stepSize);
    }

    IRMath::vec2 project(IRMath::vec3 worldPos) const {
        IRMath::vec2 posIso = IRMath::pos3DtoPos2DIso(worldPos);
        IRMath::vec2 relIso = posIso + camIso;
        return screenCenter + relIso * stepSizeFlipped;
    }
};

} // namespace IRDebug

#endif /* IR_PREFAB_DEBUG_OVERLAY_DRAWS_H */
