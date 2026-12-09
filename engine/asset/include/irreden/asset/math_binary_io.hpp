#ifndef IR_ASSET_MATH_BINARY_IO_H
#define IR_ASSET_MATH_BINARY_IO_H

// Centralizes vec3/vec4/Color binary I/O — lives in engine/asset/ (not engine/math/) to avoid the
// reverse dep.

#include <irreden/asset/binary_io.hpp>
#include <irreden/math/ir_math_types.hpp>

namespace IRMath::BinaryIO {

inline void writeVec2(IRAsset::BinaryWriter &w, const IRMath::vec2 &v) {
    w.writeF32(v.x);
    w.writeF32(v.y);
}

inline void writeIVec2(IRAsset::BinaryWriter &w, const IRMath::ivec2 &v) {
    w.writeI32(v.x);
    w.writeI32(v.y);
}

inline IRAsset::Result<IRMath::vec2> readVec2(IRAsset::BinaryReader &r) {
    auto x = r.readF32();
    if (!x.ok())
        return IRAsset::forwardError<IRMath::vec2>(x);
    auto y = r.readF32();
    if (!y.ok())
        return IRAsset::forwardError<IRMath::vec2>(y);
    return IRAsset::Result<IRMath::vec2>::success(IRMath::vec2(x.value_, y.value_));
}

inline IRAsset::Result<IRMath::ivec2> readIVec2(IRAsset::BinaryReader &r) {
    auto x = r.readI32();
    if (!x.ok())
        return IRAsset::forwardError<IRMath::ivec2>(x);
    auto y = r.readI32();
    if (!y.ok())
        return IRAsset::forwardError<IRMath::ivec2>(y);
    return IRAsset::Result<IRMath::ivec2>::success(IRMath::ivec2(x.value_, y.value_));
}

inline void writeVec3(IRAsset::BinaryWriter &w, const IRMath::vec3 &v) {
    w.writeF32(v.x);
    w.writeF32(v.y);
    w.writeF32(v.z);
}

inline void writeVec4(IRAsset::BinaryWriter &w, const IRMath::vec4 &v) {
    w.writeF32(v.x);
    w.writeF32(v.y);
    w.writeF32(v.z);
    w.writeF32(v.w);
}

inline IRAsset::Result<IRMath::vec3> readVec3(IRAsset::BinaryReader &r) {
    auto x = r.readF32();
    if (!x.ok())
        return IRAsset::forwardError<IRMath::vec3>(x);
    auto y = r.readF32();
    if (!y.ok())
        return IRAsset::forwardError<IRMath::vec3>(y);
    auto z = r.readF32();
    if (!z.ok())
        return IRAsset::forwardError<IRMath::vec3>(z);
    return IRAsset::Result<IRMath::vec3>::success(IRMath::vec3(x.value_, y.value_, z.value_));
}

inline IRAsset::Result<IRMath::vec4> readVec4(IRAsset::BinaryReader &r) {
    auto x = r.readF32();
    if (!x.ok())
        return IRAsset::forwardError<IRMath::vec4>(x);
    auto y = r.readF32();
    if (!y.ok())
        return IRAsset::forwardError<IRMath::vec4>(y);
    auto z = r.readF32();
    if (!z.ok())
        return IRAsset::forwardError<IRMath::vec4>(z);
    auto w = r.readF32();
    if (!w.ok())
        return IRAsset::forwardError<IRMath::vec4>(w);
    return IRAsset::Result<IRMath::vec4>::success(
        IRMath::vec4(x.value_, y.value_, z.value_, w.value_)
    );
}

inline void writeColorPacked(IRAsset::BinaryWriter &w, IRMath::Color color) {
    w.writeU32(color.toPackedRGBA());
}

} // namespace IRMath::BinaryIO

#endif /* IR_ASSET_MATH_BINARY_IO_H */
