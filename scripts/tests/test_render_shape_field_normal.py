"""Execute the SDF field-normal helper in both shader dialects against a
double-precision oracle, then check the lighting kernel's receiver inputs.

The helper is one shared file; what differs per backend is everything it calls
(`evaluateSDF`, the quaternion helpers, the entity-rotation test), so each
backend's closure is compiled and run.
"""

import itertools
import math
import random
import re
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

from shader_contract_helpers import extract_block, extract_function, read_include, replace_once

COMPILER = shutil.which("c++")

BOX, SPHERE, CYLINDER, ELLIPSOID, CURVED_PANEL, WEDGE, TAPERED_BOX, CUSTOM_SDF, CONE, TORUS = (
    range(10))
# One descriptor per type whose field is its own, sized like the fixtures.
OWN_FIELD = {
    SPHERE: (4.0, 4.0, 4.0, 0.0),
    CYLINDER: (3.0, 3.0, 7.0, 0.0),
    ELLIPSOID: (8.0, 6.0, 4.0, 0.0),
    CURVED_PANEL: (8.0, 8.0, 2.0, 0.5),
    WEDGE: (7.0, 7.0, 7.0, 0.0),
    TAPERED_BOX: (6.0, 6.0, 8.0, 0.5),
    CONE: (4.0, 4.0, 8.0, 0.0),
    TORUS: (4.0, 2.0, 0.0, 0.0),
}
FALLBACK = (0.25, -0.5, 0.75)
IDENTITY = (0.0, 0.0, 0.0, 1.0)

HARNESS = r"""
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <iostream>
using uint = unsigned;
using std::abs; using std::max; using std::min; using std::sqrt;
struct vec2 {
    float x, y;
    vec2() = default;
    explicit vec2(float a): x(a), y(a) {}
    vec2(float a, float b): x(a), y(b) {}
};
struct vec3 {
    float x, y, z;
    vec3() = default;
    explicit vec3(float a): x(a), y(a), z(a) {}
    vec3(float a, float b, float c): x(a), y(b), z(c) {}
    vec3(vec2 a, float b): x(a.x), y(a.y), z(b) {}
    vec2 xy() const { return {x, y}; }
};
struct vec4 {
    float x, y, z, w;
    vec4() = default;
    vec4(float a, float b, float c, float d): x(a), y(b), z(c), w(d) {}
    vec4(vec3 a, float b): x(a.x), y(a.y), z(a.z), w(b) {}
    vec3 xyz() const { return {x, y, z}; }
};
vec2 operator-(vec2 a, vec2 b) { return {a.x - b.x, a.y - b.y}; }
vec2 operator/(vec2 a, float b) { return {a.x / b, a.y / b}; }
vec3 operator+(vec3 a, vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
vec3 operator-(vec3 a, vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
vec3 operator-(vec3 a) { return {-a.x, -a.y, -a.z}; }
vec3 operator*(vec3 a, vec3 b) { return {a.x * b.x, a.y * b.y, a.z * b.z}; }
vec3 operator/(vec3 a, vec3 b) { return {a.x / b.x, a.y / b.y, a.z / b.z}; }
vec3 operator*(vec3 a, float b) { return {a.x * b, a.y * b, a.z * b}; }
vec3 operator*(float a, vec3 b) { return b * a; }
vec3 operator/(vec3 a, float b) { return {a.x / b, a.y / b, a.z / b}; }
vec2 abs(vec2 a) { return {abs(a.x), abs(a.y)}; }
vec3 floor(vec3 a) { return {std::floor(a.x), std::floor(a.y), std::floor(a.z)}; }
vec3 abs(vec3 a) { return {abs(a.x), abs(a.y), abs(a.z)}; }
vec2 max(vec2 a, vec2 b) { return {max(a.x, b.x), max(a.y, b.y)}; }
vec2 max(vec2 a, float b) { return max(a, vec2(b)); }
vec3 max(vec3 a, vec3 b) { return {max(a.x, b.x), max(a.y, b.y), max(a.z, b.z)}; }
vec3 max(vec3 a, float b) { return max(a, vec3(b)); }
float dot(vec2 a, vec2 b) { return a.x * b.x + a.y * b.y; }
float dot(vec3 a, vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
float length(vec2 a) { return sqrt(dot(a, a)); }
float length(vec3 a) { return sqrt(dot(a, a)); }
vec3 normalize(vec3 a) { return a / length(a); }
vec3 cross(vec3 a, vec3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
float mix(float a, float b, float t) { return a + (b - a) * t; }
float clamp(float v, float lo, float hi) { return min(max(v, lo), hi); }
struct ShapeDescriptor {
    vec4 worldPosition, params, rotation;
    uint shapeType, color, entityId, jointIndex, flags, lodLevel, pad0, pad1;
};
"""

NORMAL_DRIVER = r"""
int main() {
    ShapeDescriptor shape{};
    vec3 position, view, fallback;
    while (std::cin >> shape.shapeType >> shape.flags
           >> shape.params.x >> shape.params.y >> shape.params.z >> shape.params.w
           >> shape.worldPosition.x >> shape.worldPosition.y >> shape.worldPosition.z
           >> shape.rotation.x >> shape.rotation.y >> shape.rotation.z >> shape.rotation.w
           >> position.x >> position.y >> position.z >> view.x >> view.y >> view.z
           >> fallback.x >> fallback.y >> fallback.z) {
        const vec3 normal = shapeFieldNormal(shape, position, view, fallback);
        std::cout << std::setprecision(9) << normal.x << ' ' << normal.y << ' '
                  << normal.z << '\n';
    }
}
"""

SDF_FUNCTIONS = ("sdfBox", "sdfSphere", "sdfCylinder", "sdfEllipsoid", "sdfTaperedBox",
                 "sdfCone", "sdfTorus", "sdfWedge", "sdfCurvedPanel", "evaluateSDF")


def as_cpp(shader):
    shader = shader.replace("constant ", "const ")
    shader = re.sub(r"\bfloat([234])\b", r"vec\1", shader)
    shader = re.sub(r"\.(xyz|xy)\b", r".\1()", shader)
    # GLSL and Metal scalar arithmetic is float even for unsuffixed literals.
    return re.sub(r"(?<![\w.])(\d+\.\d+(?:e[+-]?\d+)?)(?![\w.])", r"\1f", shader)


def helper_closure(backend, helper):
    """Everything `helper` calls, read from the files `backend` compiles."""
    sdf = read_include("ir_sdf_common", backend)
    iso = read_include("ir_iso_common", backend)
    shapes = read_include("ir_shape_data", backend)
    kinds = re.findall(r"^(?:const|constant) uint SHAPE_\w+\s*= \d+u;", sdf, re.MULTILINE)
    if len(kinds) != 10:
        raise ValueError(f"expected ten shape type codes, found {len(kinds)}")
    parts = kinds + [extract_function(sdf, name) for name in SDF_FUNCTIONS]
    parts += [extract_function(iso, name) for name in ("rotateByQuat", "rotateByInverseQuat")]
    parts.append(extract_function(shapes, "shapeHasEntityRotation"))
    parts.append(helper)
    return as_cpp("\n".join(parts))


def production_helper():
    text = read_include("ir_shape_field_normal", "glsl")
    return "\n".join(extract_function(text, name)
                     for name in ("shapeHasOwnField", "shapeFieldNormal"))


HELPER_MUTATIONS = {
    "inverse_rotation_removed": lambda s: replace_once(
        s, "if (rotated) local = rotateByInverseQuat(local, shape.rotation);", ""),
    "rotation_not_inverted": lambda s: replace_once(
        s, "local = rotateByInverseQuat(local, shape.rotation)",
        "local = rotateByQuat(local, shape.rotation)"),
    "normal_left_in_shape_frame": lambda s: replace_once(
        s, "if (rotated) normal = rotateByQuat(normal, shape.rotation);", ""),
    "shape_centre_ignored": lambda s: replace_once(
        s, "worldPosition - shape.worldPosition.xyz", "worldPosition"),
    "every_non_box_type": lambda s: s.replace(
        extract_block(s, "bool shapeHasOwnField"),
        "bool shapeHasOwnField(uint shapeType) {\n    return shapeType != SHAPE_BOX;\n}"),
    "hollow_wall_not_turned": lambda s: replace_once(
        s, "normal = -normal;", "normal = normal;"),
    "solid_wall_turned": lambda s: replace_once(s, "(shape.flags & 1u) != 0u && ", ""),
    "one_sided_taps": lambda s: replace_once(
        s, "vec3 tapD = vec3(1.0, 1.0, 1.0);", "vec3 tapD = vec3(1.0, 1.0, -1.0);"),
}


def field(kind, params, point):
    """`IRMath::SDF::evaluate` in double precision, written from its definition."""
    x, y, z = point
    hx, hy, hz = params[0] * 0.5, params[1] * 0.5, params[2] * 0.5

    def box(px, py, pz):
        return max(abs(px) - hx, abs(py) - hy, abs(pz) - hz)

    def capped(radial, axial):
        return math.hypot(max(radial, 0.0), max(axial, 0.0)) + min(max(radial, axial), 0.0)

    if kind == SPHERE:
        return math.sqrt(x * x + y * y + z * z) - params[0]
    if kind == CYLINDER:
        return capped(math.hypot(x, y) - params[0], abs(z) - hz)
    if kind == ELLIPSOID:
        k0 = math.sqrt((x / hx) ** 2 + (y / hy) ** 2 + (z / hz) ** 2)
        if k0 < 1e-6:
            return -min(hx, hy, hz)
        k1 = math.sqrt((x / hx ** 2) ** 2 + (y / hy ** 2) ** 2 + (z / hz ** 2) ** 2)
        return k0 * (k0 - 1.0) / k1
    if kind == TAPERED_BOX:
        blend = min(1.0, max(0.0, (z + hz) / (2.0 * hz)))
        factor = max(1.0 + (params[3] - 1.0) * blend, 0.001)
        return box(x / factor, y / factor, z)
    if kind == CONE:
        blend = min(1.0, max(0.0, (z + hz) / (2.0 * hz)))
        return capped(math.hypot(x, y) - params[0] * (1.0 - blend), abs(z) - hz)
    if kind == TORUS:
        return math.hypot(math.hypot(x, y) - params[0], z) - params[1]
    if kind == WEDGE:
        return max(box(x, y, z), z - hz * (1.0 - x / max(hx, 0.001)))
    if kind == CURVED_PANEL:
        bend = params[3] * hx * (x / max(hx, 0.001)) ** 2
        dx, dy, dt = abs(x) - hx, abs(y) - hy, abs(z - bend) - hz
        return (math.sqrt(max(dx, 0.0) ** 2 + max(dy, 0.0) ** 2 + max(dt, 0.0) ** 2)
                + min(max(dx, dy, dt), 0.0))
    return box(x, y, z)


def unit(vector):
    norm = math.sqrt(sum(c * c for c in vector))
    return tuple(c / norm for c in vector)


def gradient(kind, params, point, step=1e-6):
    return tuple(
        (field(kind, params, [c + step * (i == axis) for i, c in enumerate(point)])
         - field(kind, params, [c - step * (i == axis) for i, c in enumerate(point)]))
        / (2.0 * step)
        for axis in range(3))


def rotation_matrix(quaternion):
    x, y, z, w = quaternion
    return (
        (1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)),
        (2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)),
        (2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)),
    )


def to_world(matrix, vector):
    return tuple(sum(matrix[row][col] * vector[col] for col in range(3)) for row in range(3))


def to_local(matrix, vector):
    return tuple(sum(matrix[row][col] * vector[row] for row in range(3)) for col in range(3))


def smooth_surface_points(kind, params, rng, count):
    """Local points within half a cell of the surface, away from every crease:
    the oracle normal must hold still across the helper's whole tap footprint."""
    reach = max(params[0], params[1], params[2]) + 2.0
    points = []
    while len(points) < count:
        direction = unit([rng.gauss(0.0, 1.0) for _ in range(3)])
        origin = [rng.uniform(-0.4, 0.4) * reach for _ in range(3)]
        low, high = 0.0, 2.0 * reach
        if field(kind, params, origin) >= 0.0 or field(
                kind, params, [o + high * d for o, d in zip(origin, direction)]) <= 0.0:
            continue
        for _ in range(60):
            middle = 0.5 * (low + high)
            inside = field(kind, params, [o + middle * d for o, d in zip(origin, direction)]) < 0
            low, high = (middle, high) if inside else (low, middle)
        surface = [o + low * d for o, d in zip(origin, direction)]
        normal = unit(gradient(kind, params, surface))
        point = [s + rng.uniform(-0.5, 0.5) * n for s, n in zip(surface, normal)]
        centre = gradient(kind, params, point)
        if math.sqrt(sum(c * c for c in centre)) < 1e-3:
            continue
        centre = unit(centre)
        corners = (unit(gradient(kind, params, [p + 0.125 * o for p, o in zip(point, offset)]))
                   for offset in itertools.product((-1.0, 1.0), repeat=3))
        if all(sum(a * b for a, b in zip(centre, corner)) > 0.995 for corner in corners):
            points.append(point)
    return points


def row(kind, flags, params, centre, rotation, position, view, fallback=FALLBACK):
    values = [kind, flags, *params, *centre, *rotation, *position, *view, *fallback]
    return " ".join(repr(v) if isinstance(v, float) else str(v) for v in values)


def cases():
    """(input row, expected normal, label) for the whole contract."""
    rng = random.Random(6515)
    placements = [
        ((0.0, 0.0, 0.0), IDENTITY),
        ((13.5, -7.25, 4.0), IDENTITY),
        ((-21.0, 9.5, -3.75), unit((0.3, -0.5, 0.2, 0.79))),
        ((5.0, 17.0, 11.0), unit((-0.61, 0.11, 0.42, 0.66))),
    ]
    rows = []
    for kind, params in OWN_FIELD.items():
        for centre, rotation in placements:
            matrix = rotation_matrix(rotation)
            for point in smooth_surface_points(kind, params, rng, 40):
                world = tuple(c + w for c, w in zip(centre, to_world(matrix, point)))
                expected = to_world(matrix, unit(gradient(kind, params, point)))
                rows.append((row(kind, 0, params, centre, rotation, world, expected),
                             expected, f"type {kind} solid"))
    # A type with no field of its own keeps the stored face normal.
    for kind in (BOX, CUSTOM_SDF, 42):
        rows.append((row(kind, 0, (6.0, 6.0, 6.0, 0.0), (1.0, 2.0, 3.0), IDENTITY,
                         (4.0, 2.5, 3.5), (1.0, 1.0, 1.0)), FALLBACK, f"type {kind} fallback"))
    # At the centre of a sphere the four taps cancel.
    rows.append((row(SPHERE, 0, OWN_FIELD[SPHERE], (2.0, -3.0, 5.0), IDENTITY,
                     (2.0, -3.0, 5.0), (1.0, 1.0, 1.0)), FALLBACK, "vanishing gradient"))
    # A hollow shell shows either wall: the far wall's outward normal points
    # away from the viewer and is turned; a solid surface never is.
    centre, rotation = placements[2]
    matrix = rotation_matrix(rotation)
    for kind in (SPHERE, ELLIPSOID, TORUS):
        params = OWN_FIELD[kind]
        for point in smooth_surface_points(kind, params, rng, 20):
            world = tuple(c + w for c, w in zip(centre, to_world(matrix, point)))
            outward = to_world(matrix, unit(gradient(kind, params, point)))
            toward = tuple(-c for c in outward)
            for flags, view, expected, label in (
                    (1, outward, toward, "hollow far wall"),
                    (1, toward, outward, "hollow near wall"),
                    (0, outward, outward, "solid wall facing away")):
                rows.append((row(kind, flags, params, centre, rotation, world, view),
                             expected, f"type {kind} {label}"))
    return rows


def run_rows(executable, rows):
    result = subprocess.run([str(executable)], input="\n".join(r[0] for r in rows) + "\n",
                            capture_output=True, text=True, check=True)
    return [tuple(float(v) for v in line.split()) for line in result.stdout.splitlines()]


def failures(rows, normals):
    """Labels of the rows that miss: a field normal more than 1.2 degrees off
    the oracle's, or a fallback row that is not the fallback as handed in."""
    if len(normals) != len(rows):
        return ["row count"]
    missed = set()
    for (_, expected, label), normal in zip(rows, normals):
        if expected is FALLBACK:
            hit = max(abs(a - b) for a, b in zip(expected, normal)) <= 1e-6
        else:
            hit = sum(a * b for a, b in zip(expected, normal)) >= 0.9998
        if not hit:
            missed.add(label)
    return sorted(missed)


def kernel_receiver(backend):
    """Adapt only the resource names and the spatial-view query. Run the entire
    receiver so a correct outer gate cannot hide a second exclusion inside it."""
    body = read_include("c_lighting_to_trixel_body", backend)
    block = extract_block(body, "if (!sourceMode && !detachedCanvas &&")
    for before, after in (
            ("voxelFrameData.", ""), ("frameData.", ""),
            ("spatialViewEnabled(cameraViewRotation)", "spatialView"),
            ("normalOptions.x", "mainCanvas"), ("shapeReceiverOptions.x", "shapeCount"),
            ("shapeReceiverOptions.y", "finiteCoverage"),
            ("shapeReceiverOptions.z", "smoothYawStore"),
            ("lightingShapeOwners", "receiverOwners"), ("lightingShapeTiles", "receiverTiles"),
            ("lightingShapes", "receiverShapes")):
        block = block.replace(before, after)
    return " ".join(as_cpp(re.sub(r"//.*", "", block)).split())


# Observe the inverse and its inputs at the call boundary. Both inverses can
# return the same position at zero yaw, even if the kernel chose the wrong one.
RECEIVER_DRIVER = r"""
#include <cstdlib>
struct Pair { int x, y; };
struct Tile { int shapeIndex; };
template<class T> struct Buffer {
    uint slot;
    T value;
    int reads = 0;
    T operator[](uint i) {
        if (i != slot) std::exit(1);
        ++reads;
        return value;
    }
};
int main() {
    const Pair pixel{2, 1}, size{4, 3}, trixelCanvasOffsetZ1{17, -9};
    const vec2 frameCanvasOffset(0.25f, -0.75f);
    const int rawDepth = 101;
    int admitted = 0, checks = 0;
    for (int mask = 0; mask < 256; ++mask) {
        const bool sourceMode = mask & 1, detachedCanvas = mask & 2;
        const bool mainCanvas = mask & 4, perAxisRoute = mask & 8;
        const float residualYaw = mask & 16 ? -0.31f : 0.0f;
        const bool spatialView = mask & 32;
        const int shapeCount = mask & 64 ? 2 : 0;
        const bool smoothYawStore = mask & 128;
        const bool mainShape = !sourceMode && !detachedCanvas && mainCanvas &&
                               !perAxisRoute && !spatialView && shapeCount > 0;
        const bool cardinal = mainShape && !residualYaw && !smoothYawStore;
        const bool smooth = mainShape && residualYaw && smoothYawStore;
        bool usedField = false;
        for (int q = 0; q < 4; ++q)
        for (int mode : {0, 1, 2})
        for (int n : {1, 3, 16})
        for (bool finiteCoverage : {false, true})
        for (int owner : {-2, -1, 1, 2}) {
            const float rasterYaw = q * 1.5707963267948966f;
            const float visualYaw = rasterYaw + residualYaw;
            const Pair voxelRenderOptions{mode, n};
            Buffer<uint> receiverOwners{6, owner == -2 ? 0xffffffffu : kShapeSamplesPerTile + 7};
            Buffer<Tile> receiverTiles{1, {owner}};
            ShapeDescriptor descriptor{};
            descriptor.worldPosition = vec4(2.5f, -1.5f, 0.375f, 1.0f);
            descriptor.entityId = 37;
            Buffer<ShapeDescriptor> receiverShapes{1, descriptor};
            const int expectedDepth = cardinal && finiteCoverage && mode && n > 1
                ? rawDepth - (3 * n + 1) / 2 : rawDepth;
            auto inverse = [&](Pair p, int depth, Pair origin, vec2 offset, Pair options) {
                return p.x == 2 && p.y == 1 && depth == expectedDepth &&
                       origin.x == 17 && origin.y == -9 && offset.x == 0.25f &&
                       offset.y == -0.75f && options.x == mode && options.y == n;
            };
            auto trixelCanvasPixelToWorld3D = [&](Pair p, int d, Pair o, vec2 f, Pair v, int i) {
                return cardinal && i == q && inverse(p, d, o, f, v);
            };
            auto trixelCanvasPixelToWorld3DSmoothYaw =
                [&](Pair p, int d, Pair o, vec2 f, Pair v, float a) {
                    return smooth && a == visualYaw && inverse(p, d, o, f, v);
                };
            int worldNormal = 0;
            auto shapeFieldNormal = [&](ShapeDescriptor shape,
                                         bool position, vec3 view, int fallback) {
                const float c = std::cos(visualYaw), s = std::sin(visualYaw);
                // View-space ties round toward the positive end of each rotated axis.
                const vec3 center = cardinal
                    ? vec3(q == 1 || q == 2 ? 2 : 3, q >= 2 ? -2 : -1, 0)
                    : descriptor.worldPosition.xyz();
                return shape.entityId == 37 && length(shape.worldPosition.xyz() - center) == 0 &&
                       shape.worldPosition.w == 1 && position && !fallback &&
                       abs(view.x - (c - s)) < 1e-5 && abs(view.y - (s + c)) < 1e-5 &&
                       view.z == 1.0f ? 1 : -1;
            };
            RECEIVER_BLOCK
            if (receiverOwners.reads != int(cardinal || smooth)) return 1;
            if (receiverTiles.reads != int((cardinal || smooth) && owner != -2)) return 1;
            if (worldNormal != int((cardinal || smooth) && owner == 1)) return 2;
            usedField |= worldNormal == 1;
            ++checks;
        }
        admitted += usedField;
    }
    std::cout << "admitted=" << admitted << "/256 checks=" << checks << '\n';
    return admitted == 2 ? 0 : 3;
}
"""


def receiver_program(backend, block):
    iso = read_include("ir_iso_common", backend)
    helpers = [extract_function(iso, name) for name in (
        "cardinalRasterLatticeDepthOffset", "rasterYawCardinalIndex",
        "rotateCardinalZInv", "rotateYawZInv")]
    rounding = "int3 roundHalfUp(float3" if backend == "metal" else "ivec3 roundHalfUp(vec3"
    helpers.append(extract_block(iso, rounding).replace("ivec3", "vec3").replace("int3", "vec3"))
    helpers.append(extract_function(read_include("ir_shape_field_normal", backend),
                                    "cardinalFieldCenter"))
    shapes = read_include("ir_shape_data", backend)
    helpers.append(re.search(r"(?:const|constant) uint kShapeSamplesPerTile = [^;]+;", shapes)[0])
    helpers.append(extract_function(shapes, "cardinalShapeReceiverDepth"))
    return HARNESS + as_cpp("\n".join(helpers)) + RECEIVER_DRIVER.replace("RECEIVER_BLOCK", block)


RECEIVER_MUTATIONS = {
    "residual_only": ("(residualYaw != 0.0f) == ", "(residualYaw != 0.0f) && "),
    "mismatched_store": ("(residualYaw != 0.0f) == ", "(residualYaw != 0.0f) != "),
    "per_axis": ("perAxisRoute == 0 && ", ""),
    "detached": ("!detachedCanvas && ", ""),
    "source_faces": ("!sourceMode && ", ""),
    "secondary_canvas": ("mainCanvas != 0 && ", ""),
    "spatial": ("!spatialView && ", ""),
    "empty_geometry": ("shapeCount > 0 &&", ""),
    "empty_owner": ("fieldOwnerKey != 0xffffffffu", "true"),
    "invalid_tile": ("fieldShapeIndex >= 0 && ", ""),
    "out_of_range": (" && fieldShapeIndex < shapeCount", ""),
    "wrong_inverse": ("if (smoothYawStore != 0)", "if (smoothYawStore == 0)"),
    "raw_cardinal_depth": ("pixel, fieldDepth,", "pixel, rawDepth,"),
    "double_offset": ("pixel, fieldDepth,", "pixel, 2 * fieldDepth - rawDepth,"),
    "ignore_coverage": ("finiteCoverage != 0", "true"),
    "subdivision_one": ("voxelRenderOptions.y > 1", "voxelRenderOptions.y >= 1"),
    "coverage_required": ("shapeCount > 0 &&", "shapeCount > 0 && finiteCoverage &&"),
    "unsnapped_center": ("cardinalFieldCenter(fieldShape.worldPosition.xyz(), quarter)",
                         "fieldShape.worldPosition.xyz()"),
    "world_frame_snap": ("cardinalFieldCenter(fieldShape.worldPosition.xyz(), quarter)",
                         "cardinalFieldCenter(fieldShape.worldPosition.xyz(), 0)"),
    "wrong_quarter": ("rasterYawCardinalIndex(rasterYaw)", "0"),
    "wrong_view": ("rotateCardinalZInv(vec3(1.0f), quarter)", "vec3(1.0f)"),
    "wrong_smooth_yaw": ("voxelRenderOptions, visualYaw", "voxelRenderOptions, rasterYaw"),
}


def compile_cpp(directory, name, source):
    path = directory / f"{name}.cpp"
    path.write_text(source)
    executable = directory / name
    build = subprocess.run([COMPILER, "-std=c++17", "-O1", str(path), "-o", str(executable)],
                           capture_output=True, text=True)
    if build.returncode:
        raise RuntimeError(build.stderr)
    return executable


@unittest.skipUnless(COMPILER, "shader contracts require a C++ compiler")
class ShapeFieldNormalTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temporary = tempfile.TemporaryDirectory()
        cls.directory = Path(cls.temporary.name)
        cls.rows = cases()

    @classmethod
    def tearDownClass(cls):
        cls.temporary.cleanup()

    def normals(self, backend, name, helper):
        executable = compile_cpp(self.directory, f"{backend}_{name}",
                                 HARNESS + helper_closure(backend, helper) + NORMAL_DRIVER)
        return run_rows(executable, self.rows)

    def test_helper_matches_the_field_gradient_on_both_backends(self):
        labels = {label for _, _, label in self.rows}
        for kind in OWN_FIELD:
            self.assertIn(f"type {kind} solid", labels)
        for backend in ("glsl", "metal"):
            with self.subTest(backend=backend):
                self.assertEqual(
                    failures(self.rows, self.normals(backend, "production", production_helper())),
                    [])
        print(f"rows={len(self.rows)} types={len(OWN_FIELD)} backends=2")

    def test_each_helper_mutation_is_rejected_on_both_backends(self):
        helper = production_helper()
        for backend in ("glsl", "metal"):
            for name, mutate in HELPER_MUTATIONS.items():
                with self.subTest(backend=backend, mutation=name):
                    mutant = mutate(helper)
                    self.assertNotEqual(mutant, helper)
                    self.assertNotEqual(
                        failures(self.rows, self.normals(backend, name, mutant)), [])

    def test_broad_type_gate_fails_only_on_the_box_field_types(self):
        mutant = HELPER_MUTATIONS["every_non_box_type"](production_helper())
        self.assertEqual(failures(self.rows, self.normals("glsl", "broad", mutant)),
                         ["type 42 fallback", f"type {CUSTOM_SDF} fallback"])

    def test_kernel_uses_the_matching_store_and_inverse(self):
        for backend in ("glsl", "metal"):
            block = kernel_receiver(backend)
            with self.subTest(backend=backend):
                executable = compile_cpp(self.directory, f"{backend}_receiver",
                                         receiver_program(backend, block))
                run = subprocess.run([str(executable)], capture_output=True, text=True)
                self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
                print(backend, run.stdout.strip())
            for name, (before, after) in RECEIVER_MUTATIONS.items():
                with self.subTest(backend=backend, mutation=name):
                    mutant = replace_once(block, before, after)
                    executable = compile_cpp(self.directory, f"{backend}_{name}",
                                             receiver_program(backend, mutant))
                    self.assertIn(subprocess.run([str(executable)]).returncode, (1, 2))


if __name__ == "__main__":
    unittest.main()
