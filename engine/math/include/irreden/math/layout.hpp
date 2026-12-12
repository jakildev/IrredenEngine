#ifndef IR_MATH_LAYOUT_H
#define IR_MATH_LAYOUT_H

#include <irreden/math/ir_math_types.hpp>

namespace IRMath {

/// Layout helpers for scriptable entity placement.
/// Each function returns the world position for entity @p index in a group of
/// @p count entities.  Call in a loop from 0 to count - 1.
///
/// @p plane controls which isometric plane the layout occupies:
///   - PlaneIso::XY — depth along Z
///   - PlaneIso::XZ — depth along Y
///   - PlaneIso::YZ — depth along X
/// @{

/// Rectangular grid layout, centred on the world origin.
vec3 layoutGridCentered(
    int index,
    int count,
    int columns,
    float spacingPrimary,
    float spacingSecondary,
    PlaneIso plane = PlaneIso::XY,
    float depth = 0.0f
);

/// Zig-zag layout centred on the world origin.
vec3 layoutZigZagCentered(
    int index,
    int count,
    int itemsPerZag,
    float spacingPrimary,
    float spacingSecondary,
    PlaneIso plane = PlaneIso::XY,
    float depth = 0.0f
);

/// Zig-zag path layout (entities follow a zig-zag trajectory).
vec3 layoutZigZagPath(
    int index,
    int count,
    int itemsPerSegment,
    float spacingPrimary,
    float spacingSecondary,
    PlaneIso plane = PlaneIso::XY,
    float depth = 0.0f
);

/// Outward square-spiral layout.
vec3 layoutSquareSpiral(
    int index, float spacing, PlaneIso plane = PlaneIso::XY, float depth = 0.0f
);

/// Circular ring layout.  @p startAngleRad is the angle of the first entity
/// (default: -π/2, placing entity 0 at the top).
vec3 layoutCircle(
    int index,
    int count,
    float radius,
    float startAngleRad = -1.57079633f,
    PlaneIso plane = PlaneIso::XY,
    float depth = 0.0f
);

/// Helical spiral layout.  @p turns is the total number of full rotations;
/// @p heightSpan is the total rise along @p axis.
vec3 layoutHelix(
    int index,
    int count,
    float radius,
    float turns,
    float heightSpan,
    CoordinateAxis axis = CoordinateAxis::ZAxis
);

/// Layout along a parametric arc path with tangent arcs between segments.
vec3 layoutPathTangentArcs(
    int index,
    int count,
    float radius,
    int blocksPerArc,
    float zStep,
    CoordinateAxis axis = CoordinateAxis::ZAxis,
    float startAngleRad = 0.785398163f,
    bool invert = false
);

/// @}

} // namespace IRMath

#endif /* IR_MATH_LAYOUT_H */
