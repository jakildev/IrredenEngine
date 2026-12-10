// Spike prelude for route (b): the names a GLSL body uses, spelled for the Metal compiler.
// A Metal entry file includes this first, declares a context struct whose members carry the
// GLSL resource names, and includes the shared GLSL body inside that struct, so the body's
// functions are member functions and see each resource as a bare name.
#ifndef IR_GLSL_DIALECT_METAL
#define IR_GLSL_DIALECT_METAL

#include <metal_stdlib>
#include <metal_atomic>
using namespace metal;

typedef float2 vec2;
typedef float3 vec3;
typedef float4 vec4;
typedef int2 ivec2;
typedef int3 ivec3;
typedef int4 ivec4;
typedef uint2 uvec2;
typedef uint3 uvec3;
typedef uint4 uvec4;
typedef bool2 bvec2;
typedef bool3 bvec3;
typedef bool4 bvec4;
typedef float2x2 mat2;
typedef float3x3 mat3;
typedef float4x4 mat4;

inline uint floatBitsToUint(float v) { return as_type<uint>(v); }
inline float uintBitsToFloat(uint v) { return as_type<float>(v); }

// Image reads. GLSL returns a four-component vector for every image format.
template <typename T, access A>
inline ivec2 imageSize(texture2d<T, A> image) {
    return ivec2(int(image.get_width()), int(image.get_height()));
}
template <typename T, access A>
inline vec<T, 4> imageLoad(texture2d<T, A> image, ivec2 pixel) {
    return image.read(uint2(pixel));
}

// Storage-buffer atomics on a block member declared `device atomic_uint*`.
inline uint atomicAdd(device atomic_uint &word, uint value) {
    return atomic_fetch_add_explicit(&word, value, memory_order_relaxed);
}
inline uint atomicMin(device atomic_uint &word, uint value) {
    return atomic_fetch_min_explicit(&word, value, memory_order_relaxed);
}

// A GLSL combined sampler: the texture and the sampler state it is read through. The entry
// declaration builds one from its texture argument and a constexpr sampler. Everything here is a
// template so a program that samples nothing never instantiates a texture class: each texture
// type a translation unit completes costs about 40 ms of compile time.
template <typename Image> struct CombinedSampler {
    Image image;
    sampler state;
};
typedef CombinedSampler<texture2d<float>> sampler2D;
typedef CombinedSampler<texture3d<float>> sampler3D;
template <typename S>
inline ivec2 textureSize(S s, int lod) {
    return ivec2(int(s.image.get_width(uint(lod))), int(s.image.get_height(uint(lod))));
}
template <typename S> inline vec4 texture(S s, vec2 uv) { return s.image.sample(s.state, uv); }
template <typename S> inline vec4 texture(S s, vec3 uvw) { return s.image.sample(s.state, uvw); }
template <typename S> inline vec4 textureLod(S s, vec2 uv, float lod) { return s.image.sample(s.state, uv, level(lod)); }
template <typename S> inline vec4 textureLod(S s, vec3 uvw, float lod) { return s.image.sample(s.state, uvw, level(lod)); }

// A GLSL r32i image written through imageAtomicMin. The engine keeps such an image's live
// values in a scratch buffer of one word per texel, row-major, and resolves it into the
// texture afterwards, so the handle is the scratch pointer and the image size.
struct iimage2DAtomic {
    device atomic_int *store;
    ivec2 size;
};
inline ivec2 imageSize(iimage2DAtomic image) { return image.size; }
inline int imageAtomicMin(iimage2DAtomic image, ivec2 pixel, int value) {
    return atomic_fetch_min_explicit(
        &image.store[uint(pixel.y) * uint(image.size.x) + uint(pixel.x)], value, memory_order_relaxed
    );
}
inline ivec4 imageLoad(iimage2DAtomic image, ivec2 pixel) {
    return ivec4(atomic_load_explicit(
        &image.store[uint(pixel.y) * uint(image.size.x) + uint(pixel.x)], memory_order_relaxed
    ), 0, 0, 1);
}

// Parameter qualifiers with no spelling both compilers accept. The GLSL side defines the same
// two names as `out T` and `inout T`.
#define IR_OUT(T) thread T &
#define IR_INOUT(T) thread T &

// Component-wise comparisons, which GLSL spells as functions.
template <typename T, int N> inline vec<bool, N> lessThan(vec<T, N> a, vec<T, N> b) { return a < b; }
template <typename T, int N> inline vec<bool, N> lessThanEqual(vec<T, N> a, vec<T, N> b) { return a <= b; }
template <typename T, int N> inline vec<bool, N> greaterThan(vec<T, N> a, vec<T, N> b) { return a > b; }
template <typename T, int N> inline vec<bool, N> greaterThanEqual(vec<T, N> a, vec<T, N> b) { return a >= b; }
template <typename T, int N> inline vec<bool, N> equal(vec<T, N> a, vec<T, N> b) { return a == b; }
template <typename T, int N> inline vec<bool, N> notEqual(vec<T, N> a, vec<T, N> b) { return a != b; }

template <typename T, access A>
inline vec<T, 4> imageLoad(texture3d<T, A> image, ivec3 voxel) {
    return image.read(uint3(voxel));
}

inline float radians(float degrees) { return degrees * 0.017453292519943295f; }

#endif
