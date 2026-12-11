#ifndef IR_GLSL_DIALECT
#define IR_GLSL_DIALECT

// Spells GLSL's type names and bit casts in MSL so a resource-free `.glsl`
// include compiles on Metal unchanged. A Metal file includes this on an
// earlier line than any `../*.glsl` include; the Shader counterpart parity
// audit enforces the order and bans these names everywhere else on Metal.
// Typedefs and functions only: a macro would rewrite Metal-side tokens too.

#include <metal_stdlib>

typedef metal::float2 vec2;
typedef metal::float3 vec3;
typedef metal::float4 vec4;
typedef metal::int2 ivec2;
typedef metal::int3 ivec3;
typedef metal::int4 ivec4;
typedef metal::uint2 uvec2;
typedef metal::uint3 uvec3;
typedef metal::uint4 uvec4;
typedef metal::bool2 bvec2;
typedef metal::bool3 bvec3;
typedef metal::bool4 bvec4;
typedef metal::float2x2 mat2;
typedef metal::float3x3 mat3;
typedef metal::float4x4 mat4;

inline uint floatBitsToUint(float value) {
    return as_type<uint>(value);
}

inline float uintBitsToFloat(uint value) {
    return as_type<float>(value);
}

#endif
