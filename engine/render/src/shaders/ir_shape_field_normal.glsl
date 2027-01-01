#ifndef IR_SHAPE_FIELD_NORMAL
#define IR_SHAPE_FIELD_NORMAL

// The types evaluateSDF gives a field of their own. Every other type code
// evaluates as a box, whose surface is its three stored face slots.
bool shapeHasOwnField(uint shapeType) {
    return shapeType == SHAPE_SPHERE || shapeType == SHAPE_CYLINDER ||
           shapeType == SHAPE_ELLIPSOID || shapeType == SHAPE_CURVED_PANEL ||
           shapeType == SHAPE_WEDGE || shapeType == SHAPE_TAPERED_BOX ||
           shapeType == SHAPE_CONE || shapeType == SHAPE_TORUS;
}

// The cardinal store rounds in view space. A half-cell tie changes sides
// when a quarter turn reverses the axis.
vec3 cardinalFieldCenter(vec3 position, int quarter) {
    vec3 view = rotateCardinalZInv(position, (4 - quarter) & 3);
    return rotateCardinalZInv(vec3(roundHalfUp(view)), quarter);
}

// World-space unit normal of the shape's field at worldPosition, which may lie
// up to a cell off the drawn surface. viewDirection is the world direction of
// increasing canvas depth and needs no normalization. A hollow shape can show
// either wall, so its normal is turned to face the viewer. A box-field type and
// a vanishing gradient keep fallbackNormal.
vec3 shapeFieldNormal(ShapeDescriptor shape, vec3 worldPosition, vec3 viewDirection,
                      vec3 fallbackNormal) {
    if (!shapeHasOwnField(shape.shapeType)) return fallbackNormal;
    bool rotated = shapeHasEntityRotation(shape.rotation);
    vec3 local = worldPosition - shape.worldPosition.xyz;
    if (rotated) local = rotateByInverseQuat(local, shape.rotation);
    // Four taps on a tetrahedron are a symmetric difference, like six axis taps.
    const float kTapOffset = 0.03125;
    vec3 tapA = vec3(1.0, -1.0, -1.0);
    vec3 tapB = vec3(-1.0, -1.0, 1.0);
    vec3 tapC = vec3(-1.0, 1.0, -1.0);
    vec3 tapD = vec3(1.0, 1.0, 1.0);
    vec3 gradient =
        tapA * evaluateSDF(local + tapA * kTapOffset, shape.shapeType, shape.params) +
        tapB * evaluateSDF(local + tapB * kTapOffset, shape.shapeType, shape.params) +
        tapC * evaluateSDF(local + tapC * kTapOffset, shape.shapeType, shape.params) +
        tapD * evaluateSDF(local + tapD * kTapOffset, shape.shapeType, shape.params);
    if (dot(gradient, gradient) < 1e-12) return fallbackNormal;
    vec3 normal = normalize(gradient);
    if (rotated) normal = rotateByQuat(normal, shape.rotation);
    if ((shape.flags & 1u) != 0u && dot(normal, viewDirection) > 0.0) normal = -normal;
    return normal;
}

#endif
