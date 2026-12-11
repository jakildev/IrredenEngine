#ifndef VOXEL_FIXTURES_H
#define VOXEL_FIXTURES_H

#include <irreden/asset/voxel_set_format.hpp>
#include <irreden/math/sdf.hpp>

#include <vector>

namespace IRTest {

inline std::vector<IRAsset::ShapeRecord> makeFivePrimitiveGroup() {
    using namespace IRAsset;
    using namespace IRMath;

    std::vector<ShapeRecord> records;
    ShapeRecord r1;
    r1.shapeTypeId_ = static_cast<std::uint32_t>(SDF::ShapeType::SPHERE);
    r1.params_ = vec4(3.0f, 0.0f, 0.0f, 0.0f);
    r1.color_ = Color{200, 50, 25, 255};
    r1.flags_ = 1u << 3;
    r1.boneId_ = 0;
    r1.offset_ = vec3(1.0f, 2.0f, 3.0f);
    r1.rotation_ = vec4(0.0f, 0.0f, 0.0f, 1.0f);
    r1.csgOp_ = CsgOp::NONE;
    records.push_back(r1);
    ShapeRecord r2;
    r2.shapeTypeId_ = static_cast<std::uint32_t>(SDF::ShapeType::BOX);
    r2.params_ = vec4(2.0f, 3.0f, 4.0f, 0.0f);
    r2.color_ = Color{0, 200, 0, 255};
    r2.flags_ = (1u << 3) | (1u << 0);
    r2.boneId_ = 4;
    r2.offset_ = vec3(-5.0f, 0.0f, 1.0f);
    r2.rotation_ = vec4(0.7071068f, 0.0f, 0.0f, 0.7071068f);
    r2.csgOp_ = CsgOp::UNION;
    records.push_back(r2);
    ShapeRecord r3;
    r3.shapeTypeId_ = static_cast<std::uint32_t>(SDF::ShapeType::CYLINDER);
    r3.params_ = vec4(1.5f, 6.0f, 0.0f, 0.0f);
    r3.color_ = Color{0, 0, 255, 128};
    r3.flags_ = 1u << 3;
    r3.boneId_ = 7;
    r3.offset_ = vec3(2.5f, -1.0f, 0.0f);
    r3.rotation_ = vec4(0.0f, 0.7071068f, 0.0f, 0.7071068f);
    r3.csgOp_ = CsgOp::SMOOTH_UNION;
    records.push_back(r3);
    ShapeRecord r4;
    r4.shapeTypeId_ = static_cast<std::uint32_t>(SDF::ShapeType::ELLIPSOID);
    r4.params_ = vec4(2.0f, 1.0f, 3.0f, 0.0f);
    r4.color_ = Color{255, 255, 0, 255};
    r4.flags_ = 1u << 3;
    r4.boneId_ = 0;
    r4.offset_ = vec3(0.0f, 4.0f, -2.0f);
    r4.rotation_ = vec4(0.0f, 0.0f, 0.7071068f, 0.7071068f);
    r4.csgOp_ = CsgOp::SUBTRACT;
    records.push_back(r4);
    ShapeRecord r5;
    r5.shapeTypeId_ = static_cast<std::uint32_t>(SDF::ShapeType::WEDGE);
    r5.params_ = vec4(2.0f, 2.0f, 2.0f, 1.0f);
    r5.color_ = Color{128, 64, 200, 255};
    r5.flags_ = 1u << 3;
    r5.boneId_ = 2;
    r5.offset_ = vec3(-3.0f, -3.0f, 5.0f);
    r5.rotation_ = vec4(0.5f, 0.5f, 0.5f, 0.5f);
    r5.csgOp_ = CsgOp::INTERSECT;
    records.push_back(r5);
    return records;
}

} // namespace IRTest

#endif
