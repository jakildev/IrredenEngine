#ifndef COMPONENT_DEBUG_DRAW_QUEUE_H
#define COMPONENT_DEBUG_DRAW_QUEUE_H

#include <irreden/ir_math.hpp>

#include <vector>

namespace IRDebug {

struct DebugLine3D {
    IRMath::vec3 from;
    IRMath::vec3 to;
    float r, g, b, a;
};

struct DebugCircle3D {
    IRMath::vec3 center;
    float radius;
    float r, g, b, a;
    int segments;
};

struct DebugTriangle3D {
    IRMath::vec3 a;
    IRMath::vec3 b;
    IRMath::vec3 c;
    float r, g, bColor, aColor;
};

struct DebugLine2D {
    IRMath::vec2 from;
    IRMath::vec2 to;
    float r, g, b, a;
};

struct DebugTriangle2D {
    IRMath::vec2 a;
    IRMath::vec2 b;
    IRMath::vec2 c;
    float r, g, bColor, aColor;
};

} // namespace IRDebug

namespace IRComponents {

// World-scoped singleton holding the frame's queued `IRDebug::draw*` records.
// `System<DEBUG_OVERLAY>` creates it, consumes it and empties it every RENDER
// tick, keeping the capacity for the next frame.
struct C_DebugDrawQueue {
    std::vector<IRDebug::DebugLine3D> lines_;
    std::vector<IRDebug::DebugCircle3D> circles_;
    std::vector<IRDebug::DebugTriangle3D> triangles_;
    std::vector<IRDebug::DebugLine2D> screenLines_;
    std::vector<IRDebug::DebugTriangle2D> screenTriangles_;

    bool empty() const {
        return lines_.empty() && circles_.empty() && triangles_.empty() && screenLines_.empty() &&
               screenTriangles_.empty();
    }

    void clear() {
        lines_.clear();
        circles_.clear();
        triangles_.clear();
        screenLines_.clear();
        screenTriangles_.clear();
    }
};

} // namespace IRComponents

#endif /* COMPONENT_DEBUG_DRAW_QUEUE_H */
