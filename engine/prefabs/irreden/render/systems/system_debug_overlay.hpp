#ifndef SYSTEM_DEBUG_OVERLAY_H
#define SYSTEM_DEBUG_OVERLAY_H

#include <irreden/ir_system.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/render/shader_names.hpp>

#include <irreden/common/components/component_name.hpp>
#include <irreden/render/buffer.hpp>
#include <irreden/render/shader.hpp>
#include <irreden/render/vao.hpp>
#include <irreden/render/vertex_attributes.hpp>

// The `namespace IRDebug` draw surface this system flushes. It sits in its own
// header so non-render TUs (the Lua binding) can issue draws without the GPU
// headers above.
#include <irreden/render/components/component_debug_draw_queue.hpp>
#include <irreden/render/debug_overlay_draws.hpp>

#include <vector>

using namespace IRMath;

namespace IRSystem {

template <> struct System<DEBUG_OVERLAY> {
    struct DebugOverlayUBO {
        mat4 mvp;
    };

    // Flush scratch: emptied at the top of every endTick, so only the heap
    // capacity carries from one flush to the next.
    std::vector<IRDebug::DebugVertex> triangleVertices_;
    std::vector<IRDebug::DebugVertex> lineVertices_;
    // The world's draw queue, resolved in beginTick for endTick.
    IRComponents::C_DebugDrawQueue *queue_ = nullptr;

    void beginTick() {
        queue_ = &IRDebug::ensureQueue();
    }

    void tick(const C_Name &) {}

    void endTick() {
        IRComponents::C_DebugDrawQueue &queue = *queue_;
        const auto viewport = IRMath::vec2(IRRender::getViewport());
        const auto framebufferScale = IRRender::windowPointsToFramebufferPx(vec2(1.0f));
        IREntity::forEachComponent<IRComponents::C_ScreenSpaceMarker>(
            [&](IREntity::EntityId, const IRComponents::C_ScreenSpaceMarker &marker) {
                IRDebug::drawScreenMarker(queue, marker, viewport, framebufferScale);
            }
        );
        if (queue.empty()) {
            return;
        }
        const auto &lines = queue.lines_;
        const auto &circles = queue.circles_;
        const auto &triangles = queue.triangles_;
        const auto &screenLines = queue.screenLines_;
        const auto &screenTriangles = queue.screenTriangles_;

        IRDebug::WorldToScreenCache w2s;
        w2s.refresh();

        triangleVertices_.clear();
        lineVertices_.clear();
        triangleVertices_.reserve((triangles.size() + screenTriangles.size()) * 3);
        lineVertices_.reserve((lines.size() + screenLines.size()) * 2 + circles.size() * 32);

        for (const auto &triangle : triangles) {
            vec2 a = w2s.project(triangle.a);
            vec2 b = w2s.project(triangle.b);
            vec2 c = w2s.project(triangle.c);
            triangleVertices_.push_back(
                {a.x, a.y, triangle.r, triangle.g, triangle.bColor, triangle.aColor}
            );
            triangleVertices_.push_back(
                {b.x, b.y, triangle.r, triangle.g, triangle.bColor, triangle.aColor}
            );
            triangleVertices_.push_back(
                {c.x, c.y, triangle.r, triangle.g, triangle.bColor, triangle.aColor}
            );
        }

        for (const auto &line : lines) {
            vec2 a = w2s.project(line.from);
            vec2 b = w2s.project(line.to);
            lineVertices_.push_back({a.x, a.y, line.r, line.g, line.b, line.a});
            lineVertices_.push_back({b.x, b.y, line.r, line.g, line.b, line.a});
        }

        for (const auto &triangle : screenTriangles) {
            triangleVertices_.push_back(
                {triangle.a.x,
                 triangle.a.y,
                 triangle.r,
                 triangle.g,
                 triangle.bColor,
                 triangle.aColor}
            );
            triangleVertices_.push_back(
                {triangle.b.x,
                 triangle.b.y,
                 triangle.r,
                 triangle.g,
                 triangle.bColor,
                 triangle.aColor}
            );
            triangleVertices_.push_back(
                {triangle.c.x,
                 triangle.c.y,
                 triangle.r,
                 triangle.g,
                 triangle.bColor,
                 triangle.aColor}
            );
        }

        for (const auto &line : screenLines) {
            lineVertices_.push_back({line.from.x, line.from.y, line.r, line.g, line.b, line.a});
            lineVertices_.push_back({line.to.x, line.to.y, line.r, line.g, line.b, line.a});
        }

        // Read once per flush: `getCircleLut()` carries a thread-safe-init
        // guard load the per-vertex path shouldn't pay.
        const IRDebug::CircleLut &circleLut = IRDebug::getCircleLut();
        for (const auto &circle : circles) {
            // Clamped at BOTH ends: the record carries whatever the
            // caller asked for, and `circleUnitPoint` divides by this.
            const int segs = IRMath::clamp(
                circle.segments,
                IRDebug::kMinCircleSegments,
                IRDebug::kCircleLutMaxSegments
            );
            // Carried forward: each vertex is shared by two segments, so
            // evaluating both ends per step would double the trig on the
            // non-divisor path.
            vec2 unit0 = IRDebug::circleUnitPoint(0, segs, circleLut);
            for (int i = 0; i < segs; i++) {
                const vec2 unit1 = IRDebug::circleUnitPoint(i + 1, segs, circleLut);
                vec3 p0 =
                    circle.center + vec3(unit0.x * circle.radius, unit0.y * circle.radius, 0.0f);
                vec3 p1 =
                    circle.center + vec3(unit1.x * circle.radius, unit1.y * circle.radius, 0.0f);
                unit0 = unit1;
                vec2 s0 = w2s.project(p0);
                vec2 s1 = w2s.project(p1);
                lineVertices_.push_back({s0.x, s0.y, circle.r, circle.g, circle.b, circle.a});
                lineVertices_.push_back({s1.x, s1.y, circle.r, circle.g, circle.b, circle.a});
            }
        }

        queue.clear();
        if (triangleVertices_.empty() && lineVertices_.empty())
            return;

        if (triangleVertices_.size() + lineVertices_.size() > IRDebug::kDebugOverlayMaxVertices) {
            const size_t triMax = (IRDebug::kDebugOverlayTriangleVertexBudget /
                                   IRDebug::kDebugOverlayTriangleVertexCount) *
                                  IRDebug::kDebugOverlayTriangleVertexCount;
            if (triangleVertices_.size() > triMax) {
                triangleVertices_.resize(triMax);
            }
            const size_t lineMax = ((IRDebug::kDebugOverlayMaxVertices - triangleVertices_.size()) /
                                    IRDebug::kDebugOverlayLineVertexCount) *
                                   IRDebug::kDebugOverlayLineVertexCount;
            if (lineVertices_.size() > lineMax) {
                lineVertices_.resize(lineMax);
            }
        }

        auto *vbuf = IRRender::getNamedResource<IRRender::Buffer>("DebugOverlayVB");

        const auto triBytes =
            static_cast<std::ptrdiff_t>(triangleVertices_.size() * sizeof(IRDebug::DebugVertex));
        const auto lineBytes =
            static_cast<std::ptrdiff_t>(lineVertices_.size() * sizeof(IRDebug::DebugVertex));

        if (!triangleVertices_.empty()) {
            vbuf->subData(0, static_cast<std::size_t>(triBytes), triangleVertices_.data());
        }
        if (!lineVertices_.empty()) {
            vbuf->subData(triBytes, static_cast<std::size_t>(lineBytes), lineVertices_.data());
        }

        ivec2 vp = IRRender::getViewport();
        mat4 projection = IRMath::ortho(
            0.0f,
            static_cast<float>(vp.x),
            0.0f,
            static_cast<float>(vp.y),
            -1.0f,
            1.0f
        );
        DebugOverlayUBO ubo{projection};
        IRRender::getNamedResource<IRRender::Buffer>("DebugOverlayUBO")
            ->subData(0, sizeof(DebugOverlayUBO), &ubo);

        IRRender::getNamedResource<IRRender::ShaderProgram>("DebugOverlayProgram")->use();
        IRRender::getNamedResource<IRRender::VAO>("DebugOverlayVAO")->bind();

        IRRender::device()->setDepthTest(false);
        IRRender::device()->setDepthWrite(false);
        IRRender::device()->enableBlending();

        if (!triangleVertices_.empty()) {
            IRRender::device()->drawArrays(
                IRRender::DrawMode::TRIANGLES,
                0,
                static_cast<int>(triangleVertices_.size())
            );
        }

        if (!lineVertices_.empty()) {
            IRRender::device()->drawArrays(
                IRRender::DrawMode::LINES,
                static_cast<int>(triangleVertices_.size()),
                static_cast<int>(lineVertices_.size())
            );
        }

        IRRender::device()->disableBlending();
        IRRender::device()->setDepthWrite(true);
        IRRender::device()->setDepthTest(true);
    }

    static SystemId create() {
        IRRender::createNamedResource<IRRender::ShaderProgram>(
            "DebugOverlayProgram",
            std::vector{
                IRRender::ShaderStage{
                    IRRender::kFileVertDebugOverlay,
                    IRRender::ShaderType::VERTEX
                },
                IRRender::ShaderStage{
                    IRRender::kFileFragDebugOverlay,
                    IRRender::ShaderType::FRAGMENT
                }
            }
        );
        IRRender::createNamedResource<IRRender::Buffer>(
            "DebugOverlayUBO",
            nullptr,
            sizeof(DebugOverlayUBO),
            IRRender::BUFFER_STORAGE_DYNAMIC,
            IRRender::BufferTarget::UNIFORM,
            IRRender::kBufferIndex_DebugOverlayData
        );

        auto [vbId, vb] = IRRender::createNamedResource<IRRender::Buffer>(
            "DebugOverlayVB",
            nullptr,
            IRDebug::kDebugOverlayMaxVertices * sizeof(IRDebug::DebugVertex),
            IRRender::BUFFER_STORAGE_DYNAMIC
        );

        IRRender::createNamedResource<IRRender::VAO>(
            "DebugOverlayVAO",
            vb,
            static_cast<const IRRender::Buffer *>(nullptr),
            2,
            IRRender::kAttrListDebugVertex
        );

        IRDebug::ensureQueue();
        return registerSystem<DEBUG_OVERLAY, C_Name>("DebugOverlay");
    }
};

} // namespace IRSystem

#endif /* SYSTEM_DEBUG_OVERLAY_H */
