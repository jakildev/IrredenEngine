// Headless GPU dispatch coverage: each test compiles a real engine shader or
// drives the real render API on a headless context, reads the result back to
// the CPU and asserts on it directly — no full-frame screenshot, no pixel diff.
//
// `GpuComputeDispatchTest` (OpenGL): the sun-shadow clear kernel over the
// published record-pool layout, buffer-to-buffer copies and indexed storage
// unbinding.
//
// `MetalGpuComputeDispatchTest` (Metal): indexed buffer unbinding, the bounded
// light volume, threadgroup limits, R32I atomic scratch resolve, voxel winner
// election, per-axis cell clear, blend state and sun record demand. The suite
// also has cases in metal_clear_upload_test.cpp, so both files must name the
// same fixture type.
//
// A host that cannot create the context or device skips, so the always-run CPU
// suite stays green there.

#include <gtest/gtest.h>

#include "test_paths.hpp"
#include <algorithm>

#if defined(IR_GRAPHICS_OPENGL)

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include "common/headless_gpu.hpp"
#include "common/sun_pool_clear.hpp"

#include <irreden/ir_math.hpp>
#include <irreden/render/buffer.hpp>
#include <irreden/render/framebuffer.hpp>
#include <irreden/render/gpu_binding_slots.hpp>
#include <irreden/render/gpu_frame_data.hpp>
#include <irreden/render/ir_gl_api.hpp>
#include <irreden/render/render_device.hpp>
#include <irreden/render/ir_render_enums.hpp>
#include <irreden/render/shader.hpp>
#include <irreden/render/sun_face_query_layout.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace {

namespace Shadow = IRPrefab::SunShadow;

constexpr int kClearLocalSize = 16; // local_size_x / local_size_y in the shader
// Words allocated past the layout. A whole number of records' worth, so a
// capacity taken from the bound length instead of the published word count
// would resolve to a different, valid-looking layout.
constexpr std::uint32_t kPoolGuardWords = 4096u * Shadow::kSourceFaceWordsPerRecord;

using GpuComputeDispatchTest = IRTest::HeadlessGlTest;

std::size_t guardedPoolBytes(const Shadow::SourceFaceLayout &layout) {
    return (std::size_t(layout.bufferWords()) + kPoolGuardWords) * sizeof(std::uint32_t);
}

// Every word stale except the allocator's capacity word, so a clear that
// never runs, or that addresses another layout, fails the readback.
std::vector<std::uint32_t> staleSunPool(const Shadow::SourceFaceLayout &layout) {
    std::vector<std::uint32_t> words(
        guardedPoolBytes(layout) / sizeof(std::uint32_t),
        IRTest::kSunPoolStaleWord
    );
    words[Shadow::kSourceFaceCapacityOffset] = layout.capacity_;
    return words;
}

// Publishes @p layout's word count through @p frameData and dispatches the
// clear over @p pool with the production group counts, then blocks until the
// writes are readable.
void publishAndClearSunPool(
    IRRender::ShaderProgram &clearProgram,
    IRRender::Buffer &pool,
    IRRender::Buffer &frameData,
    const Shadow::SourceFaceLayout &layout
) {
    using namespace IRRender;
    FrameDataSun frame{};
    frame.sunRecordBufferWords_ = layout.bufferWords();
    frameData.subData(0, sizeof(frame), &frame);

    clearProgram.use();
    pool.bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_SunShadowDepthMap);
    frameData.bindBase(BufferTarget::UNIFORM, kBufferIndex_FrameDataSun);
    // The shader linear-indexes as gid.y * kSunShadowMapDim + gid.x.
    const int groupsX = IRMath::divCeil(Shadow::kSunShadowMapDim, kClearLocalSize);
    const int groupsY =
        IRMath::divCeil(Shadow::kSunShadowMapDim * Shadow::kSunShadowCascadeCount, kClearLocalSize);
    ENG_API->glDispatchCompute(groupsX, groupsY, 1);
    ENG_API->glMemoryBarrier(GL_ALL_BARRIER_BITS);
    ENG_API->glFinish();
}

void expectSunPoolClearedAt(const IRRender::Buffer &pool, const Shadow::SourceFaceLayout &layout) {
    const std::vector<std::uint32_t> words =
        IRTest::readWords(pool, guardedPoolBytes(layout) / sizeof(std::uint32_t));
    IRTest::expectSunPoolCleared(words, layout);
    IRTest::expectSunPoolRetainedOutsideTheClear(words, layout);
}

IRRender::ShaderProgram makeClearSunShadowProgram() {
    const std::string shaderPath =
        std::string(IR_TEST_RENDER_SHADER_DIR) + "/c_clear_sun_shadow_map.glsl";
    return IRRender::ShaderProgram{
        std::vector{IRRender::ShaderStage{shaderPath.c_str(), IRRender::ShaderType::COMPUTE}}
    };
}

// The lit sentinel is the bake's precondition, and every tail word the clear
// authors sits at an offset the record capacity moves. The clear recovers that
// capacity from the published word count alone.
TEST_F(GpuComputeDispatchTest, ClearSunShadowKernelClearsThePublishedLayout) {
    using namespace IRRender;
    ShaderProgram clearProgram = makeClearSunShadowProgram();
    const FrameDataSun unpublished{};
    Buffer frameData{&unpublished, sizeof(unpublished), BUFFER_STORAGE_DYNAMIC};

    for (const std::uint32_t capacity :
         {1024u, Shadow::kSourceFaceCapacity, Shadow::kSourceFaceCapacityCeiling}) {
        SCOPED_TRACE(capacity);
        const Shadow::SourceFaceLayout layout{capacity};
        const std::vector<std::uint32_t> seed = staleSunPool(layout);
        Buffer pool{seed.data(), seed.size() * sizeof(std::uint32_t), BUFFER_STORAGE_DYNAMIC};

        publishAndClearSunPool(clearProgram, pool, frameData, layout);

        expectSunPoolClearedAt(pool, layout);
    }
}

// Growth replaces the storage behind the same Buffer. The clear that follows
// the republished word count addresses the grown layout through a fresh bind.
TEST_F(GpuComputeDispatchTest, ClearSunShadowKernelFollowsASameObjectResize) {
    using namespace IRRender;
    ShaderProgram clearProgram = makeClearSunShadowProgram();
    const FrameDataSun unpublished{};
    Buffer frameData{&unpublished, sizeof(unpublished), BUFFER_STORAGE_DYNAMIC};

    const Shadow::SourceFaceLayout initial{Shadow::kSourceFaceCapacity};
    const std::vector<std::uint32_t> initialSeed = staleSunPool(initial);
    Buffer pool{
        initialSeed.data(),
        initialSeed.size() * sizeof(std::uint32_t),
        BUFFER_STORAGE_DYNAMIC
    };
    publishAndClearSunPool(clearProgram, pool, frameData, initial);
    expectSunPoolClearedAt(pool, initial);

    const Shadow::SourceFaceLayout grown{Shadow::kSourceFaceCapacityCeiling};
    const std::vector<std::uint32_t> grownSeed = staleSunPool(grown);
    pool.resize(grownSeed.size() * sizeof(std::uint32_t));
    pool.subData(0, grownSeed.size() * sizeof(std::uint32_t), grownSeed.data());

    publishAndClearSunPool(clearProgram, pool, frameData, grown);

    expectSunPoolClearedAt(pool, grown);
}

// glCopyNamedBufferSubData's size is GLsizeiptr, and on Win64 it is the
// stack-passed 5th argument: a caller declaring it GLsizei writes only 4 of
// the 8 bytes the driver reads, and the call fails with GL_INVALID_VALUE.
TEST_F(GpuComputeDispatchTest, CopyNamedBufferSubDataMatchesSourceBytes) {
    using namespace IRRender;

    constexpr std::size_t kSrcBytes = 4096;
    constexpr std::size_t kCopyBytes = 336;
    constexpr GLintptr kSrcOffset = 288;
    constexpr GLintptr kDstOffset = 0;

    std::vector<std::uint8_t> srcSeed(kSrcBytes);
    for (std::size_t i = 0; i < srcSeed.size(); ++i) {
        srcSeed[i] = static_cast<std::uint8_t>(i);
    }
    const std::vector<std::uint8_t> dstSeed(kCopyBytes, 0xCD);

    Buffer src{srcSeed.data(), srcSeed.size(), BUFFER_STORAGE_NONE};
    Buffer dst{dstSeed.data(), dstSeed.size(), BUFFER_STORAGE_NONE};

    ENG_API->glCopyNamedBufferSubData(
        src.getHandle(),
        dst.getHandle(),
        kSrcOffset,
        kDstOffset,
        static_cast<GLsizeiptr>(kCopyBytes)
    );
    ASSERT_EQ(ENG_API->glGetError(), static_cast<GLenum>(GL_NO_ERROR));

    std::vector<std::uint8_t> readback(kCopyBytes, 0);
    dst.getSubData(0, readback.size(), readback.data());

    const auto copyBytes = static_cast<std::ptrdiff_t>(kCopyBytes);
    const std::vector<std::uint8_t> expected(
        srcSeed.begin() + kSrcOffset,
        srcSeed.begin() + kSrcOffset + copyBytes
    );
    EXPECT_EQ(readback, expected);
}

TEST_F(GpuComputeDispatchTest, DeviceUnbindClearsIndexedStorageBinding) {
    using namespace IRRender;

    constexpr std::uint32_t kBorrowedSlot = 27;
    constexpr std::uint32_t seed = 0;
    Buffer buffer{&seed, sizeof(seed), BUFFER_STORAGE_NONE};
    buffer.bindBase(BufferTarget::SHADER_STORAGE, kBorrowedSlot);

    const auto getIndexedInteger =
        reinterpret_cast<PFNGLGETINTEGERI_VPROC>(glfwGetProcAddress("glGetIntegeri_v"));
    ASSERT_NE(getIndexedInteger, nullptr);
    GLint binding = 0;
    getIndexedInteger(GL_SHADER_STORAGE_BUFFER_BINDING, kBorrowedSlot, &binding);
    ASSERT_EQ(binding, static_cast<GLint>(buffer.getHandle()));

    device()->unbindBufferBase(BufferTarget::SHADER_STORAGE, kBorrowedSlot);
    getIndexedInteger(GL_SHADER_STORAGE_BUFFER_BINDING, kBorrowedSlot, &binding);
    EXPECT_EQ(binding, 0);
}

} // namespace

#elif defined(IR_GRAPHICS_METAL)

// The Metal fixture covers a backend-specific path. OpenGL has no analogous
// bug — GL writes real image atomics straight to the texture — so this fixture
// exists to reproduce the *Metal-only* gap headlessly: a non-main canvas's R32I
// distance texture, written by one in-tick compute dispatch, reads back as the
// clear value from a SECOND in-tick dispatch (engine/render/CLAUDE.md
// §"GPU resource contracts", the "Metal R32I image atomics land in scratch
// storage" bullet: a foreign canvas's atomic depth must be resolved into a
// main-canvas-layout texture before a later compute dispatch reads it). Metal
// has no windowless RenderDevice bring-up in the normal engine boot (the
// CAMetalLayer is window-bound), so the fixture uses
// bootstrapHeadlessRenderDevice() — device + command queue, no swapchain — then
// drives the real ShaderProgram / Texture2D / dispatchCompute path.

#include "common/headless_gpu.hpp"

#include <irreden/ir_constants.hpp>
#include <irreden/render/buffer.hpp>
#include <irreden/render/framebuffer.hpp>
#include <irreden/render/ir_render_enums.hpp>
#include <irreden/render/ir_render_types.hpp>
#include <irreden/render/metal/metal_runtime.hpp>
#include <irreden/render/light_volume_dispatch.hpp>
#include <irreden/render/render_device.hpp>
#include <irreden/render/shader.hpp>
#include <irreden/render/shapes_2d.hpp>
#include <irreden/render/sun_face_query_layout.hpp>
#include <irreden/render/sun_record_demand.hpp>
#include <irreden/render/texture.hpp>
#include <irreden/render/vao.hpp>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace {

// 1024 texels: every linear index stays below the clear sentinel 65535, so a
// missed write is unambiguously distinguishable from a correct one.
constexpr int kTexDim = 32;
constexpr int kTexelCount = kTexDim * kTexDim;
constexpr std::int32_t kEmptyDistanceEncoded = 65535; // kTrixelDistanceMaxDistance.
constexpr std::uint32_t kOutputBinding = 0;           // matches [[buffer(0)]] in c_r32i_read.

using IRTest::readWords;
using IRTest::snapshotClearTexture;
using MetalGpuComputeDispatchTest = IRTest::HeadlessMetalTest;

TEST_F(MetalGpuComputeDispatchTest, DeviceUnbindClearsOnlyTheSelectedBufferTable) {
    using namespace IRRender;

    constexpr std::uint32_t kBorrowedSlot = 27;
    constexpr std::uint32_t seed = 0;
    Buffer uniform{&seed, sizeof(seed), BUFFER_STORAGE_NONE};
    Buffer storage{&seed, sizeof(seed), BUFFER_STORAGE_NONE};
    uniform.bindBase(BufferTarget::UNIFORM, kBorrowedSlot);
    storage.bindBase(BufferTarget::SHADER_STORAGE, kBorrowedSlot);

    ASSERT_EQ(
        boundMetalBuffer(BufferTarget::UNIFORM, kBorrowedSlot).buffer_,
        uniform.getNativeBuffer()
    );
    ASSERT_EQ(
        boundMetalBuffer(BufferTarget::SHADER_STORAGE, kBorrowedSlot).buffer_,
        storage.getNativeBuffer()
    );

    device_->unbindBufferBase(BufferTarget::SHADER_STORAGE, kBorrowedSlot);

    EXPECT_EQ(boundMetalBuffer(BufferTarget::SHADER_STORAGE, kBorrowedSlot).buffer_, nullptr);
    EXPECT_EQ(
        boundMetalBuffer(BufferTarget::UNIFORM, kBorrowedSlot).buffer_,
        uniform.getNativeBuffer()
    );
}

TEST_F(MetalGpuComputeDispatchTest, BoundedLightVolumeMatchesFullVolumeAfterEveryIteration) {
    using namespace IRRender;
    using namespace IRMath;

    constexpr int size = 128;
    constexpr int halfExtent = size / 2;
    constexpr std::size_t byteCount = std::size_t(size) * size * size * 4;
    constexpr int occlusionSize = 256;
    constexpr std::size_t bitfieldWords =
        std::size_t(occlusionSize) * occlusionSize * occlusionSize / 32;
    const auto program = [](const char *filename) {
        const std::string path = std::string(IR_TEST_RENDER_SHADER_DIR) + "/" + filename;
        return ShaderProgram{std::vector{ShaderStage{path.c_str(), ShaderType::COMPUTE}}};
    };
    auto clear = program("c_clear_light_volume.glsl");
    auto seed = program("c_seed_light_volume.glsl");
    auto propagate = program("c_propagate_light_volume.glsl");

    // Each arm owns color read/write followed by ID read/write. Keep these
    // resources across frames so shrinking, moving and absent sources exercise
    // the same ping-pong lifetime as a persistent canvas.
    std::vector<Texture3D> textures;
    textures.reserve(8);
    for (int i = 0; i < 8; ++i) {
        textures.emplace_back(TextureKind::TEXTURE_3D, size, size, size, TextureFormat::RGBA8);
    }
    Buffer parameters{nullptr, sizeof(LightVolumeParams), BUFFER_STORAGE_DYNAMIC};
    Buffer sources{nullptr, 8 * sizeof(GPULightSource), BUFFER_STORAGE_DYNAMIC};
    Buffer occlusion{
        nullptr,
        (4 + 2 * bitfieldWords) * sizeof(std::uint32_t),
        BUFFER_STORAGE_DYNAMIC
    };
    const std::vector<std::uint8_t> poison(byteCount, 0xA5);
    const std::vector<std::uint8_t> zero(byteCount, 0);
    auto read = [&](int index) {
        textures[index].bindAsImage(0, TextureAccess::READ_ONLY, TextureFormat::RGBA8);
        auto *native = boundMetalImageTexture(0);
        std::vector<std::uint8_t> bytes(byteCount);
        native->getBytes(
            bytes.data(),
            size * 4,
            size * size * 4,
            MTL::Region(0, 0, 0, size, size, size),
            0,
            0
        );
        return bytes;
    };
    const auto byteOffset = [](ivec3 cell) {
        return ((std::size_t(cell.z) * size + cell.y) * size + cell.x) * 4;
    };
    struct Seed {
        ivec3 cell_;
        vec3 color_;
        float alpha_;
        float radius_ = 32.0f;
    };
    struct Frame {
        const char *name_;
        ivec3 origin_;
        ivec3 occlusionOrigin_;
        int iterations_;
        bool carryId_;
        bool walls_;
        std::vector<Seed> seeds_;
    };
    const std::vector<Frame> frames{
        {"interior ties and quantized residual",
         ivec3(0),
         ivec3(0),
         3,
         true,
         false,
         {{ivec3(33, 39, 43), vec3(1, 0, 0), 1.0f},
          {ivec3(37, 39, 43), vec3(0, 1, 0), 1.0f},
          {ivec3(89, 41, 42), vec3(0), 1.0f},
          {ivec3(39, 37, 73), vec3(0, 0, 1), 0.001f}}},
        {"discounted boundary",
         ivec3(-97, 11, 23),
         ivec3(-97, 11, 23),
         4,
         true,
         false,
         {{ivec3(0, 1, 126), vec3(1, 0.5f, 0), 0.61f}}},
        {"voxel and blocker walls with shifted anchor",
         ivec3(300, -200, 17),
         ivec3(305, -197, 19),
         7,
         true,
         true,
         {{ivec3(54, 49, 46), vec3(1, 0, 1), 1.0f}}},
        {"maximum radius without IDs",
         ivec3(15, -61, 6),
         ivec3(15, -61, 6),
         32,
         false,
         false,
         {{ivec3(65, 61, 63), vec3(0.25f, 0.75f, 1), 1.0f}}},
        {"one iteration at upper corner",
         ivec3(-300, 6, 22),
         ivec3(-300, 6, 22),
         1,
         true,
         false,
         {{ivec3(127, 126, 125), vec3(0, 1, 1), 1.0f}}},
        {"all sources disappear", ivec3(600, -30, 80), ivec3(600, -30, 80), 32, false, false, {}},
    };

    for (const Frame &frame : frames) {
        SCOPED_TRACE(frame.name_);
        device_->finish();
        for (auto &texture : textures) {
            texture.subImage3D(
                size,
                size,
                size,
                PixelDataFormat::RGBA,
                PixelDataType::UNSIGNED_BYTE,
                poison.data()
            );
        }
        clear.use();
        for (int arm : {0, 4}) {
            for (int ping = 0; ping < (frame.seeds_.empty() ? 1 : 2); ++ping) {
                textures[arm + ping]
                    .bindAsImage(0, TextureAccess::WRITE_ONLY, TextureFormat::RGBA8);
                textures[arm + 2 + ping]
                    .bindAsImage(1, TextureAccess::WRITE_ONLY, TextureFormat::RGBA8);
                device_->dispatchCompute(size / 8, size / 8, size / 8);
            }
        }
        device_->finish();
        for (int index = 0; index < 8; ++index) {
            const auto &expected = frame.seeds_.empty() && index % 2 != 0 ? poison : zero;
            ASSERT_EQ(read(index), expected) << "unexpected clear state in texture " << index;
        }

        std::vector<GPULightSource> lights;
        for (const Seed &input : frame.seeds_) {
            GPULightSource light{};
            const ivec3 world = input.cell_ - ivec3(halfExtent) + frame.origin_;
            light.originAndType_ = vec4(vec3(world), 0.0f);
            light.trueOriginVoxel_ = vec4(vec3(world), 0.0f);
            light.colorAndIntensity_ = vec4(input.color_, 1.0f);
            light.coneAndSeedAlpha_ = vec4(0, input.alpha_, 0, 0);
            light.directionAndRadius_.w = input.radius_;
            lights.push_back(light);
        }
        LightVolumeParams params{};
        params.lightCount_ = static_cast<int>(lights.size());
        const int flags = frame.carryId_ ? kLightVolumeFlagHasSpot : 0;
        params.worldOriginVoxel_ = ivec4(frame.origin_, flags);
        params.stepFalloff_ = frame.iterations_ > 0 ? 1.0f / frame.iterations_ : 1.0f;
        params.propagationOrigin_ = ivec4(0);
        parameters.subData(0, sizeof(params), &params);
        parameters.bindBase(BufferTarget::UNIFORM, kBufferIndex_LightVolumeParams);
        if (!lights.empty()) {
            sources.subData(0, lights.size() * sizeof(GPULightSource), lights.data());
            sources.bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_LightSourceBuffer);
            textures[0].bindAsImage(0, TextureAccess::WRITE_ONLY, TextureFormat::RGBA8);
            textures[2].bindAsImage(1, TextureAccess::WRITE_ONLY, TextureFormat::RGBA8);
            seed.use();
            device_->dispatchCompute(1, 1, 1);
        }
        device_->finish();
        const auto seedColors = read(0);
        const auto seedIds = read(2);
        for (std::size_t i = 0; i < frame.seeds_.size(); ++i) {
            const auto offset = byteOffset(frame.seeds_[i].cell_);
            for (int channel = 0; channel < 3; ++channel) {
                EXPECT_EQ(
                    seedColors[offset + channel],
                    static_cast<std::uint8_t>(frame.seeds_[i].color_[channel] * 255.0f + 0.5f)
                );
            }
            EXPECT_EQ(
                seedColors[offset + 3],
                static_cast<std::uint8_t>(frame.seeds_[i].alpha_ * 255.0f + 0.5f)
            );
            if (frame.carryId_)
                EXPECT_EQ(seedIds[offset], i + 1);
        }
        // Seed only once: separate seed dispatches could choose different
        // winners for coincident sources, which is unrelated to dispatch bounds.
        textures[4].subImage3D(
            size,
            size,
            size,
            PixelDataFormat::RGBA,
            PixelDataType::UNSIGNED_BYTE,
            seedColors.data()
        );
        textures[6].subImage3D(
            size,
            size,
            size,
            PixelDataFormat::RGBA,
            PixelDataType::UNSIGNED_BYTE,
            seedIds.data()
        );

        std::vector<std::uint32_t> occlusionWords(4 + 2 * bitfieldWords, 0u);
        const ivec4 occlusionOrigin(frame.occlusionOrigin_, 0);
        std::memcpy(occlusionWords.data(), &occlusionOrigin, sizeof(occlusionOrigin));
        if (frame.walls_) {
            const auto setBit = [&](ivec3 cell, bool blocker) {
                const ivec3 grid = cell - ivec3(halfExtent) + frame.origin_ -
                                   frame.occlusionOrigin_ + ivec3(occlusionSize / 2);
                const auto flat =
                    (std::size_t(grid.z) * occlusionSize + grid.y) * occlusionSize + grid.x;
                occlusionWords[4 + (blocker ? bitfieldWords : 0) + flat / 32] |= 1u << (flat % 32);
            };
            for (int a = 0; a < size; ++a) {
                for (int b = 0; b < size; ++b) {
                    setBit(ivec3(55, a, b), false);
                    setBit(ivec3(a, 51, b), true);
                }
            }
        }
        occlusion.subData(0, occlusionWords.size() * sizeof(std::uint32_t), occlusionWords.data());
        occlusion.bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_LightOcclusionGrid);
        const auto bounded = IRRender::detail::lightVolumePropagationDispatch(
            lights,
            frame.origin_,
            frame.iterations_
        );
        const auto dispatchArm = [&](int arm, int readPing) {
            params.propagationOrigin_ = arm == 0 ? ivec4(0) : ivec4(bounded.origin_, 0);
            parameters.subData(0, sizeof(params), &params);
            parameters.bindBase(BufferTarget::UNIFORM, kBufferIndex_LightVolumeParams);
            textures[arm + readPing].bindAsImage(0, TextureAccess::READ_ONLY, TextureFormat::RGBA8);
            textures[arm + 1 - readPing]
                .bindAsImage(1, TextureAccess::WRITE_ONLY, TextureFormat::RGBA8);
            textures[arm + 2 + readPing]
                .bindAsImage(2, TextureAccess::READ_ONLY, TextureFormat::RGBA8);
            textures[arm + 3 - readPing]
                .bindAsImage(3, TextureAccess::WRITE_ONLY, TextureFormat::RGBA8);
            propagate.use();
            const ivec3 groups = arm == 0 ? ivec3(size / 8, size / 8, size / 4) : bounded.groups_;
            device_->dispatchCompute(groups.x, groups.y, groups.z);
        };
        int readPing = 0;
        for (int iteration = 0; !lights.empty() && iteration < frame.iterations_; ++iteration) {
            SCOPED_TRACE(iteration);
            dispatchArm(0, readPing);
            if (&frame == &frames.front() && iteration == 0) {
                // Omit the destination clear deliberately. Cropped dispatches
                // cannot overwrite its poisoned exterior, unlike a full sweep.
                device_->finish();
                for (int index : {5, 7}) {
                    textures[index].subImage3D(
                        size,
                        size,
                        size,
                        PixelDataFormat::RGBA,
                        PixelDataType::UNSIGNED_BYTE,
                        poison.data()
                    );
                }
                dispatchArm(4, readPing);
                device_->finish();
                EXPECT_NE(read(5), read(1));
                EXPECT_NE(read(7), read(3));
                clear.use();
                textures[5].bindAsImage(0, TextureAccess::WRITE_ONLY, TextureFormat::RGBA8);
                textures[7].bindAsImage(1, TextureAccess::WRITE_ONLY, TextureFormat::RGBA8);
                device_->dispatchCompute(size / 8, size / 8, size / 8);
            }
            dispatchArm(4, readPing);
            readPing = 1 - readPing;
            device_->finish();
            const auto fullColors = read(readPing);
            EXPECT_EQ(read(4 + readPing), fullColors);
            EXPECT_EQ(read(6 + readPing), read(2 + readPing));
            if (!frame.carryId_)
                EXPECT_EQ(read(6 + readPing), zero);
            if (frame.walls_) {
                EXPECT_GT(fullColors[byteOffset(ivec3(55, 49, 46)) + 3], 0u);
                EXPECT_EQ(fullColors[byteOffset(ivec3(56, 49, 46)) + 3], 0u);
                if (iteration >= 1)
                    EXPECT_GT(fullColors[byteOffset(ivec3(54, 51, 46)) + 3], 0u);
                EXPECT_EQ(fullColors[byteOffset(ivec3(54, 52, 46)) + 3], 0u);
            }
        }
        if (lights.empty()) {
            EXPECT_EQ(read(0), zero);
            EXPECT_EQ(read(4), zero);
            EXPECT_EQ(bounded.groups_, ivec3(0));
        }
    }
    setActiveMetalPipeline(nullptr);
}

TEST_F(
    MetalGpuComputeDispatchTest,
    BoundedLightVolumeMixedRadiusSchedulePreservesOverlapAfterEveryIteration
) {
    using namespace IRRender;
    using namespace IRMath;

    constexpr int size = 128;
    constexpr int halfExtent = size / 2;
    constexpr std::size_t byteCount = std::size_t(size) * size * size * 4;
    constexpr int occlusionSize = 256;
    constexpr std::size_t bitfieldWords =
        std::size_t(occlusionSize) * occlusionSize * occlusionSize / 32;
    const auto program = [](const char *filename) {
        const std::string path = std::string(IR_TEST_RENDER_SHADER_DIR) + "/" + filename;
        return ShaderProgram{std::vector{ShaderStage{path.c_str(), ShaderType::COMPUTE}}};
    };
    auto clear = program("c_clear_light_volume.glsl");
    auto seed = program("c_seed_light_volume.glsl");
    auto propagate = program("c_propagate_light_volume.glsl");

    std::vector<Texture3D> textures;
    textures.reserve(8);
    for (int i = 0; i < 8; ++i) {
        textures.emplace_back(TextureKind::TEXTURE_3D, size, size, size, TextureFormat::RGBA8);
    }
    Buffer parameters{nullptr, sizeof(LightVolumeParams), BUFFER_STORAGE_DYNAMIC};
    Buffer sources{nullptr, 4 * sizeof(GPULightSource), BUFFER_STORAGE_DYNAMIC};
    Buffer occlusion{
        nullptr,
        (4 + 2 * bitfieldWords) * sizeof(std::uint32_t),
        BUFFER_STORAGE_DYNAMIC
    };
    const std::vector<std::uint8_t> zero(byteCount, 0);
    const auto read = [&](int index) {
        textures[index].bindAsImage(0, TextureAccess::READ_ONLY, TextureFormat::RGBA8);
        auto *native = boundMetalImageTexture(0);
        std::vector<std::uint8_t> bytes(byteCount);
        native->getBytes(
            bytes.data(),
            size * 4,
            size * size * 4,
            MTL::Region(0, 0, 0, size, size, size),
            0,
            0
        );
        return bytes;
    };
    const auto makeLight = [&](ivec3 cell, int radius, vec3 color) {
        GPULightSource light{};
        const ivec3 world = cell - ivec3(halfExtent);
        light.originAndType_ = vec4(vec3(world), 0.0f);
        light.trueOriginVoxel_ = light.originAndType_;
        light.colorAndIntensity_ = vec4(color, 1.0f);
        light.directionAndRadius_.w = static_cast<float>(radius);
        light.coneAndSeedAlpha_.y = 1.0f;
        return light;
    };
    const auto clearTextures = [&]() {
        clear.use();
        for (int arm : {0, 4}) {
            for (int ping = 0; ping < 2; ++ping) {
                textures[arm + ping]
                    .bindAsImage(0, TextureAccess::WRITE_ONLY, TextureFormat::RGBA8);
                textures[arm + 2 + ping]
                    .bindAsImage(1, TextureAccess::WRITE_ONLY, TextureFormat::RGBA8);
                device_->dispatchCompute(size / 8, size / 8, size / 8);
            }
        }
        device_->finish();
        for (int index = 0; index < 8; ++index) {
            ASSERT_EQ(read(index), zero);
        }
    };
    const auto uploadOcclusion = [&](bool wall) {
        std::vector<std::uint32_t> words(4 + 2 * bitfieldWords, 0u);
        if (wall) {
            for (int z = 48; z <= 80; ++z) {
                for (int y = 48; y <= 80; ++y) {
                    const ivec3 cell(58, y, z);
                    const ivec3 grid = cell - ivec3(halfExtent) + ivec3(occlusionSize / 2);
                    const std::size_t flat =
                        (std::size_t(grid.z) * occlusionSize + grid.y) * occlusionSize + grid.x;
                    words[4 + flat / 32] |= 1u << (flat % 32);
                }
            }
        }
        occlusion.subData(0, words.size() * sizeof(std::uint32_t), words.data());
        occlusion.bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_LightOcclusionGrid);
    };

    const auto run = [&](std::vector<GPULightSource> lights,
                         bool wall,
                         bool narrowestFirst,
                         bool compareEveryIteration) {
        clearTextures();
        uploadOcclusion(wall);
        std::vector<GPULightSource> scratch;
        std::vector<IRRender::detail::LightVolumePropagationPass> passes;
        IRRender::detail::lightVolumePropagationSchedule(lights, ivec3(0), scratch, passes);
        if (narrowestFirst) {
            std::reverse(passes.begin(), passes.end());
        }
        sources.subData(0, lights.size() * sizeof(GPULightSource), lights.data());
        sources.bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_LightSourceBuffer);
        int readPing = 0;
        for (const auto &pass : passes) {
            LightVolumeParams params{};
            params.lightCount_ = static_cast<int>(pass.lightCount_);
            params.stepFalloff_ = pass.stepFalloff_;
            params.worldOriginVoxel_ = ivec4(0);
            params.propagationOrigin_ =
                ivec4(pass.dispatch_.origin_, static_cast<int>(pass.lightOffset_));
            parameters.subData(0, sizeof(params), &params);
            parameters.bindBase(BufferTarget::UNIFORM, kBufferIndex_LightVolumeParams);
            seed.use();
            for (int arm : {0, 4}) {
                textures[arm + readPing]
                    .bindAsImage(0, TextureAccess::READ_WRITE, TextureFormat::RGBA8);
                textures[arm + 2 + readPing]
                    .bindAsImage(1, TextureAccess::READ_WRITE, TextureFormat::RGBA8);
                device_->dispatchCompute(IRMath::divCeil(pass.lightCount_, 64u), 1, 1);
            }
            device_->memoryBarrier(BarrierType::SHADER_IMAGE_ACCESS);

            for (int iteration = 0; iteration < pass.iterations_; ++iteration) {
                for (int arm : {0, 4}) {
                    params.propagationOrigin_ =
                        arm == 0
                            ? ivec4(0, 0, 0, static_cast<int>(pass.lightOffset_))
                            : ivec4(pass.dispatch_.origin_, static_cast<int>(pass.lightOffset_));
                    parameters.subData(0, sizeof(params), &params);
                    parameters.bindBase(BufferTarget::UNIFORM, kBufferIndex_LightVolumeParams);
                    textures[arm + readPing]
                        .bindAsImage(0, TextureAccess::READ_ONLY, TextureFormat::RGBA8);
                    textures[arm + 1 - readPing]
                        .bindAsImage(1, TextureAccess::WRITE_ONLY, TextureFormat::RGBA8);
                    textures[arm + 2 + readPing]
                        .bindAsImage(2, TextureAccess::READ_ONLY, TextureFormat::RGBA8);
                    textures[arm + 3 - readPing]
                        .bindAsImage(3, TextureAccess::WRITE_ONLY, TextureFormat::RGBA8);
                    propagate.use();
                    const ivec3 groups =
                        arm == 0 ? ivec3(size / 8, size / 8, size / 4) : pass.dispatch_.groups_;
                    device_->dispatchCompute(groups.x, groups.y, groups.z);
                    device_->memoryBarrier(BarrierType::SHADER_IMAGE_ACCESS);
                }
                readPing = 1 - readPing;
                if (compareEveryIteration) {
                    device_->finish();
                    EXPECT_EQ(read(readPing), read(4 + readPing));
                }
            }
        }
        device_->finish();
        const auto full = read(readPing);
        const auto bounded = read(4 + readPing);
        EXPECT_EQ(full, bounded);
        return bounded;
    };

    const auto checkMaxField = [&](const std::vector<std::uint8_t> &wide,
                                   const std::vector<std::uint8_t> &narrow,
                                   const std::vector<std::uint8_t> &both,
                                   int brighterTolerance) {
        int mismatches = 0;
        for (std::size_t offset = 0; offset < byteCount; offset += 4) {
            const std::uint8_t expectedAlpha = IRMath::max(wide[offset + 3], narrow[offset + 3]);
            if (both[offset + 3] < expectedAlpha ||
                both[offset + 3] > expectedAlpha + brighterTolerance) {
                ++mismatches;
                continue;
            }
            if (wide[offset + 3] == narrow[offset + 3] || both[offset + 3] != expectedAlpha) {
                continue;
            }
            const auto &winner = wide[offset + 3] > narrow[offset + 3] ? wide : narrow;
            for (int channel = 0; channel < 3; ++channel) {
                mismatches += both[offset + channel] != winner[offset + channel] ? 1 : 0;
            }
        }
        EXPECT_EQ(mismatches, 0);
    };

    const GPULightSource wide = makeLight(ivec3(48, 64, 64), 32, vec3(1, 0, 0));
    const GPULightSource lamp = makeLight(ivec3(64, 64, 64), 8, vec3(0, 1, 0));
    std::vector<std::uint8_t> overlapReference;
    for (bool wall : {false, true}) {
        SCOPED_TRACE(wall ? "wall" : "open");
        const auto wideOnly = run({wide}, wall, false, false);
        const auto lampOnly = run({lamp}, wall, false, false);
        const auto both = run({wide, lamp}, wall, false, false);
        checkMaxField(wideOnly, lampOnly, both, 0);
        if (!wall) {
            overlapReference = both;
        }
    }
    const auto narrowestFirst = run({wide, lamp}, false, true, false);
    int narrowestFirstDifferences = 0;
    for (std::size_t offset = 0; offset < byteCount; offset += 4) {
        narrowestFirstDifferences +=
            std::memcmp(narrowestFirst.data() + offset, overlapReference.data() + offset, 4) != 0
                ? 1
                : 0;
    }
    EXPECT_GT(narrowestFirstDifferences, 0);
    RecordProperty("narrowest_first_differing_cells", narrowestFirstDifferences);

    const GPULightSource radius30 = makeLight(ivec3(62, 64, 64), 30, vec3(1, 0, 0));
    const GPULightSource radius29 = makeLight(ivec3(65, 64, 64), 29, vec3(0, 0, 1));
    const auto radius30Only = run({radius30}, false, false, false);
    const auto radius29Only = run({radius29}, false, false, false);
    const auto residualPair = run({radius30, radius29}, false, false, true);
    checkMaxField(radius30Only, radius29Only, residualPair, 6);
    setActiveMetalPipeline(nullptr);
}

TEST_F(MetalGpuComputeDispatchTest, VoxelStagesFitCompiledThreadgroupLimits) {
    using namespace IRRender;
    for (const char *functionName : {
             "c_voxel_to_trixel_stage_1",
             "c_voxel_to_trixel_stage_1_feeder",
             "c_voxel_to_trixel_stage_1_winner_resolve",
             "c_voxel_to_trixel_stage_2",
             "c_voxel_to_trixel_stage_2_winner",
         }) {
        SCOPED_TRACE(functionName);
        const std::string shaderPath =
            std::string(IR_TEST_RENDER_SHADER_DIR) + "/" + functionName + ".glsl";
        ShaderProgram shader{std::vector{ShaderStage{shaderPath.c_str(), ShaderType::COMPUTE}}};
        shader.use();
        auto *provider = activeMetalPipeline();
        ASSERT_NE(provider, nullptr);
        auto *state = provider->getComputePipelineState();
        ASSERT_NE(state, nullptr);
        const auto threads = provider->getThreadsPerThreadgroup();
        const auto threadCount = threads.width * threads.height * threads.depth;
        EXPECT_LE(threadCount, state->maxTotalThreadsPerThreadgroup());
        RecordProperty(
            functionName,
            std::to_string(threadCount) + "/" +
                std::to_string(state->maxTotalThreadsPerThreadgroup())
        );
        setActiveMetalPipeline(nullptr);
    }
}

// Positive control / oracle validation: with NO write dispatch, a read of the
// cleared texture must report exactly the clear sentinel. This proves the
// harness can distinguish a missed write from a correct one: a real
// second-dispatch read gap would fail the expectation, while
// that Texture2D::clear lands on the command buffer before the read encoder.
TEST_F(MetalGpuComputeDispatchTest, ClearedTextureReadsBackAsClearSentinel) {
    using namespace IRRender;

    Texture2D distances{TextureKind::TEXTURE_2D, kTexDim, kTexDim, TextureFormat::R32I};
    const std::int32_t clearValue = kEmptyDistanceEncoded;
    distances.clear(PixelDataFormat::RED_INTEGER, PixelDataType::INT32, &clearValue);

    const std::vector<std::int32_t> outSeed(kTexelCount, -1);
    Buffer output{
        outSeed.data(),
        outSeed.size() * sizeof(std::int32_t),
        BUFFER_STORAGE_NONE,
        BufferTarget::SHADER_STORAGE,
        kOutputBinding
    };

    const std::string readPath = std::string(IR_TEST_GPU_SHADER_DIR) + "/c_r32i_read.glsl";
    ShaderProgram readProgram{std::vector{ShaderStage{readPath.c_str(), ShaderType::COMPUTE}}};

    readProgram.use();
    distances.bindAsImage(0, TextureAccess::READ_ONLY, TextureFormat::R32I);
    output.bindBase(BufferTarget::SHADER_STORAGE, kOutputBinding);
    device_->dispatchCompute(kTexDim, kTexDim, 1);
    device_->finish();

    std::vector<std::int32_t> readback(kTexelCount, -2);
    output.getSubData(0, readback.size() * sizeof(std::int32_t), readback.data());

    std::size_t nonSentinel = 0;
    for (int i = 0; i < kTexelCount; ++i) {
        if (readback[i] != kEmptyDistanceEncoded) {
            ++nonSentinel;
        }
    }
    EXPECT_EQ(nonSentinel, 0u)
        << nonSentinel << " / " << kTexelCount
        << " texels did not read back the clear sentinel — Texture2D::clear or "
           "the access::read path is not behaving as the oracle assumes.";
}

TEST_F(MetalGpuComputeDispatchTest, SecondDispatchSeesFirstDispatchDistanceWrites) {
    using namespace IRRender;

    Texture2D distances{TextureKind::TEXTURE_2D, kTexDim, kTexDim, TextureFormat::R32I};

    // Clear to the empty sentinel first, so a read that misses the write reports
    // exactly 65535 (the documented symptom) rather than undefined memory.
    const std::int32_t clearValue = kEmptyDistanceEncoded;
    distances.clear(PixelDataFormat::RED_INTEGER, PixelDataType::INT32, &clearValue);

    // Seed with -1 (never a valid texel value) so a read dispatch that fails to
    // run at all is distinguishable from one that reads the clear sentinel.
    const std::vector<std::int32_t> outSeed(kTexelCount, -1);
    Buffer output{
        outSeed.data(),
        outSeed.size() * sizeof(std::int32_t),
        BUFFER_STORAGE_NONE,
        BufferTarget::SHADER_STORAGE,
        kOutputBinding
    };

    const std::string writePath = std::string(IR_TEST_GPU_SHADER_DIR) + "/c_r32i_write.glsl";
    const std::string readPath = std::string(IR_TEST_GPU_SHADER_DIR) + "/c_r32i_read.glsl";
    ShaderProgram writeProgram{std::vector{ShaderStage{writePath.c_str(), ShaderType::COMPUTE}}};
    ShaderProgram readProgram{std::vector{ShaderStage{readPath.c_str(), ShaderType::COMPUTE}}};

    // Dispatch 1 — populate the distance texture (mirrors c_voxel_to_trixel_stage_2's
    // access::write store, the step at which a canvas's distances become canonical).
    writeProgram.use();
    distances.bindAsImage(0, TextureAccess::WRITE_ONLY, TextureFormat::R32I);
    device_->dispatchCompute(kTexDim, kTexDim, 1);

    // Dispatch 2 — a fresh compute encoder on the SAME command buffer reads the
    // texture back through the exact access::read path c_bake_sun_shadow_map uses.
    readProgram.use();
    distances.bindAsImage(0, TextureAccess::READ_ONLY, TextureFormat::R32I);
    output.bindBase(BufferTarget::SHADER_STORAGE, kOutputBinding);
    device_->dispatchCompute(kTexDim, kTexDim, 1);

    device_->finish(); // commit + wait so the SSBO readback observes GPU results.

    std::vector<std::int32_t> readback(kTexelCount, -2);
    output.getSubData(0, readback.size() * sizeof(std::int32_t), readback.data());

    std::size_t emptyReads = 0; // read back the clear sentinel — the gap.
    std::size_t wrongReads = 0; // neither the written index nor the sentinel.
    for (int i = 0; i < kTexelCount; ++i) {
        if (readback[i] == kEmptyDistanceEncoded) {
            ++emptyReads;
        } else if (readback[i] != i) {
            ++wrongReads;
        }
    }
    EXPECT_EQ(emptyReads, 0u)
        << emptyReads << " / " << kTexelCount
        << " texels read back the clear sentinel (65535): the second in-tick "
           "dispatch did not see the first dispatch's distance writes (#1640).";
    EXPECT_EQ(wrongReads, 0u) << wrongReads
                              << " texels read back neither their written linear index "
                                 "nor the clear sentinel.";
}

TEST_F(MetalGpuComputeDispatchTest, VoxelWinnerCountDeduplicatesAcrossWorkgroupsAndMaskWords) {
    using namespace IRRender;
    constexpr int width = 35;
    constexpr int height = 19;
    Texture2D distances{TextureKind::TEXTURE_2D, width, height, TextureFormat::R32I};
    std::vector<std::uint32_t> winners(width * height, 0xFFFFFFFFu);
    for (std::size_t i = 0; i < winners.size(); i += 2) {
        constexpr std::uint32_t ids[] = {0, 31, 32, 63, 95};
        winners[i] = ids[i % 5];
    }
    Buffer winnerBuffer{
        winners.data(),
        winners.size() * sizeof(std::uint32_t),
        BUFFER_STORAGE_DYNAMIC
    };
    std::uint32_t seen[3]{};
    Buffer seenBuffer{seen, sizeof(seen), BUFFER_STORAGE_DYNAMIC};
    VoxelIndirectDispatchParams params{};
    params.visibleCount = 100;
    Buffer counts{&params, sizeof(params), BUFFER_STORAGE_DYNAMIC};
    const std::string path = std::string(IR_TEST_RENDER_SHADER_DIR) + "/c_voxel_winner_count.glsl";
    ShaderProgram program{std::vector{ShaderStage{path.c_str(), ShaderType::COMPUTE}}};
    program.use();
    distances.bindAsImage(1, TextureAccess::READ_ONLY, TextureFormat::R32I);
    winnerBuffer.bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_PerAxisResolveScratch);
    seenBuffer.bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_ChunkVisibility);
    counts.bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_IndirectDispatchParams);
    device_->dispatchCompute(3, 2, 1);
    device_->finish();
    counts.getSubData(0, sizeof(params), &params);
    EXPECT_EQ(params.winningVoxelCount, 5u);
    EXPECT_EQ(params.visibleCount, 100u);
    seenBuffer.getSubData(0, sizeof(seen), seen);
    EXPECT_EQ(seen[0], 0x80000001u);
    EXPECT_EQ(seen[1], 0x80000001u);
    EXPECT_EQ(seen[2], 0x80000000u);

    device_->fillBuffer(&seenBuffer, sizeof(seen), 0);
    device_->fillBuffer(&winnerBuffer, winners.size() * sizeof(std::uint32_t), 0xFF);
    params.winningVoxelCount = 0;
    counts.subData(0, sizeof(params), &params);
    device_->dispatchCompute(3, 2, 1);
    device_->finish();
    counts.getSubData(0, sizeof(params), &params);
    EXPECT_EQ(params.winningVoxelCount, 0u);
}

// c_per_axis_cell_clear resets a per-axis store at exactly the listed cells:
// colour, entity id, the R32I distance texture AND its image-atomic scratch,
// which the next frame's store taps atomic-min into. Unlisted cells keep their
// seeded values, so a kernel that cleared too much fails as surely as one that
// missed the scratch.
TEST_F(MetalGpuComputeDispatchTest, PerAxisCellClearResetsListedCellsAndTheirScratch) {
    using namespace IRRender;

    constexpr std::int32_t kPerAxisEmpty = IRConstants::kPerAxisTrixelDistanceEmpty;
    constexpr std::uint32_t kCompactedBinding = 25;
    constexpr std::uint32_t kCellArgsBinding = 26;
    constexpr std::size_t kVisibleCountWord = 8 + 3;

    Texture2D colors{TextureKind::TEXTURE_2D, kTexDim, kTexDim, TextureFormat::RGBA8};
    Texture2D distances{TextureKind::TEXTURE_2D, kTexDim, kTexDim, TextureFormat::R32I};
    Texture2D entityIds{TextureKind::TEXTURE_2D, kTexDim, kTexDim, TextureFormat::RG32UI};

    // Pair the scratch, seed every plane, and drain so the CPU scratch seed
    // below is not overwritten by the queued clear mirror.
    distances.bindAsImage(1, TextureAccess::WRITE_ONLY, TextureFormat::R32I);
    const std::int32_t seededDistance = 1234;
    distances.clear(PixelDataFormat::RED_INTEGER, PixelDataType::INT32, &seededDistance);
    const std::uint8_t seededColor[4] = {10, 20, 30, 40};
    colors.clear(PixelDataFormat::RGBA, PixelDataType::UNSIGNED_BYTE, seededColor);
    const std::uint32_t seededId[2] = {7u, 9u};
    entityIds.clear(PixelDataFormat::RG_INTEGER, PixelDataType::UINT32, seededId);
    device_->finish();
    auto *scratch =
        lookupImageAtomicScratchBuffer(static_cast<MTL::Texture *>(distances.getNativeTexture()));
    ASSERT_NE(scratch, nullptr);
    auto *scratchWords = static_cast<std::int32_t *>(scratch->contents());
    for (int i = 0; i < kTexelCount; ++i) {
        scratchWords[i] = i;
    }

    // Every third cell is listed — more than one 256-cell group, out of order.
    std::vector<std::uint32_t> listed;
    for (int i = kTexelCount - 1; i >= 0; i -= 3) {
        listed.push_back(static_cast<std::uint32_t>(i));
    }
    std::vector<std::uint32_t> cellArgs(64, 0u);
    cellArgs[kVisibleCountWord] = static_cast<std::uint32_t>(listed.size());
    Buffer compacted{
        listed.data(),
        listed.size() * sizeof(std::uint32_t),
        BUFFER_STORAGE_NONE,
        BufferTarget::SHADER_STORAGE,
        kCompactedBinding
    };
    Buffer args{
        cellArgs.data(),
        cellArgs.size() * sizeof(std::uint32_t),
        BUFFER_STORAGE_NONE,
        BufferTarget::SHADER_STORAGE,
        kCellArgsBinding
    };

    const std::string clearPath =
        std::string(IR_TEST_RENDER_SHADER_DIR) + "/c_per_axis_cell_clear.glsl";
    ShaderProgram clearProgram{std::vector{ShaderStage{clearPath.c_str(), ShaderType::COMPUTE}}};
    clearProgram.use();
    colors.bindAsImage(0, TextureAccess::WRITE_ONLY, TextureFormat::RGBA8);
    entityIds.bindAsImage(2, TextureAccess::WRITE_ONLY, TextureFormat::RG32UI);
    distances.bindAsImage(1, TextureAccess::WRITE_ONLY, TextureFormat::R32I);
    compacted.bindBase(BufferTarget::SHADER_STORAGE, kCompactedBinding);
    args.bindBase(BufferTarget::SHADER_STORAGE, kCellArgsBinding);
    device_->dispatchCompute(static_cast<int>((listed.size() + 255) / 256), 1, 1);

    const std::vector<std::uint8_t> poison(kTexelCount * 8, 0xEE);
    Buffer colorSnap{poison.data(), kTexelCount * 4, BUFFER_STORAGE_DYNAMIC};
    Buffer distanceSnap{poison.data(), kTexelCount * 4, BUFFER_STORAGE_DYNAMIC};
    Buffer idSnap{poison.data(), kTexelCount * 8, BUFFER_STORAGE_DYNAMIC};
    snapshotClearTexture(colors, colorSnap, 4);
    snapshotClearTexture(distances, distanceSnap, 4);
    snapshotClearTexture(entityIds, idSnap, 8);
    device_->finish();

    std::vector<std::uint8_t> colorTexels(kTexelCount * 4);
    std::vector<std::int32_t> distanceTexels(kTexelCount);
    std::vector<std::uint32_t> idTexels(kTexelCount * 2);
    colorSnap.getSubData(0, colorTexels.size(), colorTexels.data());
    distanceSnap.getSubData(0, distanceTexels.size() * sizeof(std::int32_t), distanceTexels.data());
    idSnap.getSubData(0, idTexels.size() * sizeof(std::uint32_t), idTexels.data());

    std::vector<bool> isListed(kTexelCount, false);
    for (const std::uint32_t cell : listed) {
        isListed[cell] = true;
    }
    int wrong = 0;
    for (int i = 0; i < kTexelCount; ++i) {
        const bool reset = isListed[static_cast<std::size_t>(i)];
        const std::uint8_t *rgba = &colorTexels[static_cast<std::size_t>(i) * 4];
        const bool colorOk = reset
                                 ? (rgba[0] | rgba[1] | rgba[2] | rgba[3]) == 0
                                 : rgba[0] == 10 && rgba[1] == 20 && rgba[2] == 30 && rgba[3] == 40;
        const std::uint32_t *id = &idTexels[static_cast<std::size_t>(i) * 2];
        const bool idOk = reset ? id[0] == 0u && id[1] == 0u : id[0] == 7u && id[1] == 9u;
        const bool distanceOk = distanceTexels[i] == (reset ? kPerAxisEmpty : seededDistance);
        const bool scratchOk = scratchWords[i] == (reset ? kPerAxisEmpty : i);
        if (!(colorOk && idOk && distanceOk && scratchOk)) {
            if (++wrong <= 4) {
                ADD_FAILURE() << "cell " << i << (reset ? " (listed)" : " (unlisted)")
                              << ": colour " << colorOk << " id " << idOk << " distance "
                              << distanceTexels[i] << " scratch " << scratchWords[i];
            }
        }
    }
    EXPECT_EQ(wrong, 0) << wrong << " / " << kTexelCount << " cells hold the wrong state.";
}

// RenderDevice::resolveImageAtomicScratch materializes the R32I
// image-atomic scratch buffer into the texture it mirrors, so a later
// sampler / access::read pass sees depth the atomic passes wrote. In the
// pipeline that is what carries the shadow-feeder ring into trixelDistances
// on Metal; here it is exercised directly against the scratch.
//
// An R32I texture pairs its scratch at whichever comes first, bindAsImage
// (MetalTexture2DImpl::bindImage) or Texture2D::clear — both route through
// ensureImageAtomicScratchBuffer. Binding FIRST is a precondition of this test,
// not incidental setup: it fixes the order so the clear's mirror seeds the
// sentinel baseline the CPU seed below then overwrites. The seed pattern is
// written straight into the scratch's shared-storage contents, standing in for
// the atomic-min writes the stage-1 dispatches perform.
TEST_F(MetalGpuComputeDispatchTest, ResolveImageAtomicScratchLandsScratchInTexture) {
    using namespace IRRender;

    Texture2D distances{TextureKind::TEXTURE_2D, kTexDim, kTexDim, TextureFormat::R32I};

    // Pair the scratch, then clear the TEXTURE to the empty sentinel.
    //
    // The finish() is load-bearing, not tidiness. The clear ENQUEUES two
    // blits — one into the texture, one mirroring the clear into the scratch —
    // and the CPU seed below writes shared-storage memory immediately. Without a
    // sync the GPU runs the mirror after the seed and overwrites the pattern
    // with sentinels, so the resolve faithfully copies sentinels back and the
    // assertion fails for a reason that has nothing to do with the resolve.
    // (Production never has this hazard: there the scratch is written by the
    // stage-1 atomics, so producer and consumer are both on the command buffer
    // in encoder order.)
    distances.bindAsImage(0, TextureAccess::READ_WRITE, TextureFormat::R32I);
    const std::int32_t clearValue = kEmptyDistanceEncoded;
    distances.clear(PixelDataFormat::RED_INTEGER, PixelDataType::INT32, &clearValue);
    device_->finish();

    auto *scratch =
        lookupImageAtomicScratchBuffer(static_cast<MTL::Texture *>(distances.getNativeTexture()));
    ASSERT_NE(scratch, nullptr) << "bindAsImage on an R32I texture must pair a scratch buffer.";

    // Distinguishable from both the clear sentinel (65535) and the -1/-2
    // readback seeds, and distinct per texel so a partial blit is visible.
    auto *scratchTexels = static_cast<std::int32_t *>(scratch->contents());
    for (int i = 0; i < kTexelCount; ++i) {
        scratchTexels[i] = i;
    }

    const std::vector<std::int32_t> outSeed(kTexelCount, -1);
    Buffer output{
        outSeed.data(),
        outSeed.size() * sizeof(std::int32_t),
        BUFFER_STORAGE_NONE,
        BufferTarget::SHADER_STORAGE,
        kOutputBinding
    };

    device_->resolveImageAtomicScratch(&distances);

    const std::string readPath = std::string(IR_TEST_GPU_SHADER_DIR) + "/c_r32i_read.glsl";
    ShaderProgram readProgram{std::vector{ShaderStage{readPath.c_str(), ShaderType::COMPUTE}}};
    readProgram.use();
    distances.bindAsImage(0, TextureAccess::READ_ONLY, TextureFormat::R32I);
    output.bindBase(BufferTarget::SHADER_STORAGE, kOutputBinding);
    device_->dispatchCompute(kTexDim, kTexDim, 1);
    device_->finish();

    std::vector<std::int32_t> readback(kTexelCount, -2);
    output.getSubData(0, readback.size() * sizeof(std::int32_t), readback.data());

    std::size_t sentinelReads = 0; // the resolve never reached this texel.
    std::size_t wrongReads = 0;    // neither the seeded value nor the sentinel.
    for (int i = 0; i < kTexelCount; ++i) {
        if (readback[i] == kEmptyDistanceEncoded) {
            ++sentinelReads;
        } else if (readback[i] != i) {
            ++wrongReads;
        }
    }
    EXPECT_EQ(sentinelReads, 0u)
        << sentinelReads << " / " << kTexelCount
        << " texels still read the clear sentinel — resolveImageAtomicScratch did not "
           "materialize the scratch into the texture (#2488).";
    EXPECT_EQ(wrongReads, 0u) << wrongReads
                              << " texels read back neither their seeded "
                                 "scratch value nor the clear sentinel.";
}

// Negative control for the test above, differing from it in exactly one line:
// no resolveImageAtomicScratch call. The texture must still read back as the
// clear sentinel despite the scratch holding the same pattern — i.e. the
// assertion above CAN fail, and it is the resolve that makes it pass rather
// than any incidental coupling between the scratch and the texture.
//
// It carries the same clear/seed finish() as its sibling for a specific reason:
// without it the clear's mirror blit wipes the seed, and this control passes
// because the scratch holds sentinels rather than because the resolve is
// absent — a green control that is blind to the property it exists to pin.
TEST_F(MetalGpuComputeDispatchTest, SeededScratchAloneDoesNotReachTheTexture) {
    using namespace IRRender;

    Texture2D distances{TextureKind::TEXTURE_2D, kTexDim, kTexDim, TextureFormat::R32I};

    distances.bindAsImage(0, TextureAccess::READ_WRITE, TextureFormat::R32I);
    const std::int32_t clearValue = kEmptyDistanceEncoded;
    distances.clear(PixelDataFormat::RED_INTEGER, PixelDataType::INT32, &clearValue);
    device_->finish();

    auto *scratch =
        lookupImageAtomicScratchBuffer(static_cast<MTL::Texture *>(distances.getNativeTexture()));
    ASSERT_NE(scratch, nullptr) << "bindAsImage on an R32I texture must pair a scratch buffer.";

    auto *scratchTexels = static_cast<std::int32_t *>(scratch->contents());
    for (int i = 0; i < kTexelCount; ++i) {
        scratchTexels[i] = i;
    }

    const std::vector<std::int32_t> outSeed(kTexelCount, -1);
    Buffer output{
        outSeed.data(),
        outSeed.size() * sizeof(std::int32_t),
        BUFFER_STORAGE_NONE,
        BufferTarget::SHADER_STORAGE,
        kOutputBinding
    };

    // No resolveImageAtomicScratch here — that is the whole control.

    const std::string readPath = std::string(IR_TEST_GPU_SHADER_DIR) + "/c_r32i_read.glsl";
    ShaderProgram readProgram{std::vector{ShaderStage{readPath.c_str(), ShaderType::COMPUTE}}};
    readProgram.use();
    distances.bindAsImage(0, TextureAccess::READ_ONLY, TextureFormat::R32I);
    output.bindBase(BufferTarget::SHADER_STORAGE, kOutputBinding);
    device_->dispatchCompute(kTexDim, kTexDim, 1);
    device_->finish();

    std::vector<std::int32_t> readback(kTexelCount, -2);
    output.getSubData(0, readback.size() * sizeof(std::int32_t), readback.data());

    std::size_t nonSentinel = 0;
    for (int i = 0; i < kTexelCount; ++i) {
        if (readback[i] != kEmptyDistanceEncoded) {
            ++nonSentinel;
        }
    }
    EXPECT_EQ(nonSentinel, 0u)
        << nonSentinel << " / " << kTexelCount
        << " texels read back a non-sentinel value with no resolve call — the sibling "
           "test's assertion would pass without resolveImageAtomicScratch doing anything.";
}

// First-tick arm: replays the PRODUCTION order (clear -> bind -> resolve),
// which is the reverse of the two tests above. They bind first, which pairs the
// scratch before the clear runs, so the clear's mirror establishes the
// sentinel baseline they then assume — structurally unable to observe a canvas's
// very first tick. The tick orders it the other way round: the per-frame clear
// (clearCanvasAndDistances -> Texture2D::clear, canvas_clear.hpp) runs
// well before stage 1's first bindAsImage on the distance texture.
//
// This differs from ClearedTextureReadsBackAsClearSentinel by exactly one line —
// the resolve call — so a failure here is attributable to the resolve reading a
// scratch the clear never seeded, and nothing else. A freshly created scratch is
// zero-filled (metal_runtime.cpp), and 0 encodes the NEAREST depth rather than
// "empty", so an unseeded resolve would stamp a solid surface across the whole
// canvas for that tick. What keeps it seeded is the clear ensuring (not
// merely looking up) the scratch, which is what makes the "mirrors the clear
// unconditionally" claim at sun_shadow_constants.hpp hold on the first tick.
TEST_F(MetalGpuComputeDispatchTest, ResolveOnFirstTickLeavesTheClearSentinel) {
    using namespace IRRender;

    Texture2D distances{TextureKind::TEXTURE_2D, kTexDim, kTexDim, TextureFormat::R32I};

    // Production order: clear BEFORE any bindAsImage pairs a scratch.
    const std::int32_t clearValue = kEmptyDistanceEncoded;
    distances.clear(PixelDataFormat::RED_INTEGER, PixelDataType::INT32, &clearValue);

    // Stage 1's first image bind on this texture. No dispatch follows it here —
    // an atomic-min pass would only lower texels further, so the empty-canvas
    // case is the one that isolates the clear's own baseline.
    distances.bindAsImage(0, TextureAccess::READ_WRITE, TextureFormat::R32I);

    // No finish() anywhere in this test, deliberately: unlike its two siblings
    // there is no CPU seed to race, so every write is on the command buffer in
    // encoder order exactly as production has it.
    device_->resolveImageAtomicScratch(&distances);

    const std::vector<std::int32_t> outSeed(kTexelCount, -1);
    Buffer output{
        outSeed.data(),
        outSeed.size() * sizeof(std::int32_t),
        BUFFER_STORAGE_NONE,
        BufferTarget::SHADER_STORAGE,
        kOutputBinding
    };

    const std::string readPath = std::string(IR_TEST_GPU_SHADER_DIR) + "/c_r32i_read.glsl";
    ShaderProgram readProgram{std::vector{ShaderStage{readPath.c_str(), ShaderType::COMPUTE}}};
    readProgram.use();
    distances.bindAsImage(0, TextureAccess::READ_ONLY, TextureFormat::R32I);
    output.bindBase(BufferTarget::SHADER_STORAGE, kOutputBinding);
    device_->dispatchCompute(kTexDim, kTexDim, 1);
    device_->finish();

    std::vector<std::int32_t> readback(kTexelCount, -2);
    output.getSubData(0, readback.size() * sizeof(std::int32_t), readback.data());

    std::size_t zeroReads = 0;   // the unseeded-scratch symptom: nearest depth.
    std::size_t nonSentinel = 0; // any other departure from the clear value.
    for (int i = 0; i < kTexelCount; ++i) {
        if (readback[i] == kEmptyDistanceEncoded) {
            continue;
        }
        ++nonSentinel;
        if (readback[i] == 0) {
            ++zeroReads;
        }
    }
    EXPECT_EQ(zeroReads, 0u)
        << zeroReads << " / " << kTexelCount
        << " texels read back 0 (nearest depth) after a first-tick resolve — the clear "
           "did not seed the scratch, so the resolve blitted a zero-filled buffer over "
           "the 65535 sentinel (#2488).";
    EXPECT_EQ(nonSentinel, 0u)
        << nonSentinel << " / " << kTexelCount
        << " texels departed from the clear sentinel after a resolve with no atomic "
           "pass in between.";
}

// Blend-state parity with GL: a draw honours enableBlending() /
// disableBlending() the way GL_BLEND does. Blending starts off, enabling it
// applies SourceAlpha / OneMinusSourceAlpha to RGB and alpha alike, and the
// matching disable turns it off again. The fractional-alpha source is the
// discriminator: an unblended draw writes it verbatim, a blended one mixes it
// into the seeded target. Blend state is baked into the Metal pipeline state,
// so this also proves the off and on variants are cached separately.
TEST_F(MetalGpuComputeDispatchTest, DrawBlendingFollowsDeviceToggle) {
    using namespace IRRender;
    constexpr int kTargetDim = 4;
    constexpr std::uint8_t kSource[4] = {255, 0, 0, 128};
    constexpr std::uint8_t kDestination[4] = {0, 0, 255, 255};
    // a = 128/255: rgb = src * a + dst * (1 - a), alpha = a * a + 1 * (1 - a).
    constexpr std::uint8_t kBlended[4] = {128, 0, 127, 191};

    Framebuffer target{
        IRMath::ivec2(kTargetDim),
        IRMath::ivec2(0),
        TextureFormat::RGBA8,
        TextureFormat::DEPTH24_STENCIL8
    };
    Texture2D source{TextureKind::TEXTURE_2D, kTargetDim, kTargetDim, TextureFormat::RGBA8};
    source.clear(PixelDataFormat::RGBA, PixelDataType::UNSIGNED_BYTE, kSource);

    // The textured quad spans [-0.5, 0.5]; doubling it covers the whole target.
    FrameDataFramebuffer frameData{};
    frameData.mvpMatrix = IRMath::scale(IRMath::mat4(1.0f), IRMath::vec3(2.0f, 2.0f, 1.0f));
    Buffer frameDataBuffer{
        &frameData,
        sizeof(frameData),
        BUFFER_STORAGE_DYNAMIC,
        BufferTarget::UNIFORM,
        kBufferIndex_FramebufferFrameDataUniform
    };
    Buffer quadVertices{IRShapes2D::k2DQuadTextured, sizeof(IRShapes2D::k2DQuadTextured), 0};
    VertexLayout quad{&quadVertices, nullptr, 2, kAttrList2Float2};

    const std::string vertPath =
        std::string(IR_TEST_RENDER_SHADER_DIR) + "/v_framebuffer_to_screen.glsl";
    const std::string fragPath =
        std::string(IR_TEST_RENDER_SHADER_DIR) + "/f_framebuffer_to_screen.glsl";
    ShaderProgram program{std::vector{
        ShaderStage{vertPath.c_str(), ShaderType::VERTEX},
        ShaderStage{fragPath.c_str(), ShaderType::FRAGMENT}
    }};

    target.bind();
    program.use();
    quad.bind();
    source.bind(0);
    device_->setDepthTest(false);
    device_->setDepthWrite(false);

    const auto drawOverDestination = [&]() {
        target.getTextureColorForWrite()
            .clear(PixelDataFormat::RGBA, PixelDataType::UNSIGNED_BYTE, kDestination);
        device_->drawArrays(DrawMode::TRIANGLES, 0, 6);
        device_->finish();
        std::vector<std::uint8_t> pixels(kTargetDim * kTargetDim * 4);
        target.getTextureColor().getSubImage2D(
            0,
            0,
            kTargetDim,
            kTargetDim,
            PixelDataFormat::RGBA,
            PixelDataType::UNSIGNED_BYTE,
            pixels.data()
        );
        return pixels;
    };
    // One unit of slack per channel absorbs blend-unit rounding.
    const auto expectEveryTexel = [](const std::vector<std::uint8_t> &pixels,
                                     const std::uint8_t (&expected)[4],
                                     const char *phase) {
        for (std::size_t byte = 0; byte < pixels.size(); ++byte) {
            ASSERT_LE(IRMath::abs(int(pixels[byte]) - int(expected[byte % 4])), 1)
                << phase << ": texel " << byte / 4 << " channel " << byte % 4 << " = "
                << int(pixels[byte]) << ", expected " << int(expected[byte % 4]);
        }
    };

    expectEveryTexel(drawOverDestination(), kSource, "default (blending off)");
    device_->enableBlending();
    expectEveryTexel(drawOverDestination(), kBlended, "after enableBlending");
    device_->disableBlending();
    expectEveryTexel(drawOverDestination(), kSource, "after disableBlending");

    device_->setDepthTest(true);
    device_->setDepthWrite(true);
    setActiveMetalPipeline(nullptr);
}

// The sun record pool's demand readback across a pool resize. A sample is
// handed back only once its submission completes, reads the storage generation
// its copy was encoded against, and is judged against that generation's
// capacity. Each property has an arm that breaks it and must read wrong.
TEST_F(MetalGpuComputeDispatchTest, SunRecordDemandReadsCompletedSamplesAcrossAPoolResize) {
    using namespace IRRender;
    using namespace IRPrefab::SunShadow;
    constexpr std::uint32_t kExhaustingDemand = 71470;
    constexpr std::uint32_t kGrownDemand = 90000;
    constexpr std::size_t kWord = sizeof(std::uint32_t);
    constexpr std::size_t kHeaderByte = std::size_t(kSourceFaceHeaderOffset) * kWord;
    const SourceFaceLayout grown{
        grownSourceFaceCapacity(kExhaustingDemand, kSourceFaceCapacity, kSourceFaceCapacityCeiling)
    };
    ASSERT_EQ(grown.capacity_, 131072u);
    Buffer exhaustingDemand{&kExhaustingDemand, kWord, BUFFER_STORAGE_NONE};
    Buffer grownDemand{&kGrownDemand, kWord, BUFFER_STORAGE_NONE};

    // Two frames in one uncommitted command buffer with the resize between
    // them, as applyRecordDemand grows the pool before the next frame's clear.
    // GPU-timeline copies stand in for each frame's producers.
    const auto recordTwoGenerations =
        [&](Buffer &pool, SourceFaceDemandRing &ring, bool sampleFirstFrameAfterResize) {
            device_->copyBufferSubData(&exhaustingDemand, 0, &pool, kHeaderByte, kWord);
            if (!sampleFirstFrameAfterResize) {
                ring.sample(&pool, kSourceFaceCapacity);
            }
            pool.resize(grown.bufferBytes());
            const std::uint32_t capacityWord = grown.capacity_;
            pool.subData(std::size_t(kSourceFaceCapacityOffset) * kWord, kWord, &capacityWord);
            if (sampleFirstFrameAfterResize) {
                ring.sample(&pool, kSourceFaceCapacity);
            }
            device_->copyBufferSubData(&grownDemand, 0, &pool, kHeaderByte, kWord);
            ring.sample(&pool, grown.capacity_);
        };
    const auto drain = [&](SourceFaceDemandRing &ring, std::uint64_t completed) {
        std::vector<SourceFaceDemandSample> samples;
        ring.drainCompleted(completed, [&](const SourceFaceDemandSample &sample) {
            samples.push_back(sample);
        });
        return samples;
    };

    {
        Buffer pool{nullptr, kSourceFaceDefaultLayout.bufferBytes(), BUFFER_STORAGE_DYNAMIC};
        SourceFaceDemandRing ring;
        recordTwoGenerations(pool, ring, false);
        EXPECT_TRUE(drain(ring, device_->completedSubmissionSerial()).empty())
            << "samples of the recording submission stay pending";
        device_->finish();
        const auto samples = drain(ring, device_->completedSubmissionSerial());
        ASSERT_EQ(samples.size(), 2u);
        EXPECT_EQ(samples[0].frame_, 1u);
        EXPECT_EQ(samples[0].requested_, kExhaustingDemand)
            << "the copy queued before the resize reads the old storage";
        EXPECT_EQ(samples[0].capacity_, kSourceFaceCapacity);
        EXPECT_TRUE(samples[0].exhausted());
        EXPECT_EQ(samples[1].frame_, 2u);
        EXPECT_EQ(samples[1].requested_, kGrownDemand);
        EXPECT_EQ(samples[1].capacity_, grown.capacity_);
        EXPECT_FALSE(samples[1].exhausted());
        // Judged against the live pool instead of its own generation, the
        // exhausted frame would read as served.
        EXPECT_LE(samples[0].requested_, grown.capacity_);
        std::uint32_t capacityWord = 0;
        pool.getSubData(std::size_t(kSourceFaceCapacityOffset) * kWord, kWord, &capacityWord);
        EXPECT_EQ(capacityWord, grown.capacity_);
        EXPECT_EQ(
            static_cast<MTL::Buffer *>(pool.getNativeBuffer())->length(),
            grown.bufferBytes()
        );
    }
    {
        // Early read: treating the recording submission as complete hands the
        // slots over before the GPU has written them.
        Buffer pool{nullptr, kSourceFaceDefaultLayout.bufferBytes(), BUFFER_STORAGE_DYNAMIC};
        SourceFaceDemandRing ring;
        recordTwoGenerations(pool, ring, false);
        const auto early = drain(ring, device_->submissionSerial());
        ASSERT_EQ(early.size(), 2u);
        EXPECT_NE(early[0].requested_, kExhaustingDemand);
        EXPECT_NE(early[1].requested_, kGrownDemand);
        device_->finish();
    }
    {
        // Wrong storage generation: the first frame's copy encoded against the
        // replacement storage misses the demand its producers wrote.
        Buffer pool{nullptr, kSourceFaceDefaultLayout.bufferBytes(), BUFFER_STORAGE_DYNAMIC};
        SourceFaceDemandRing ring;
        recordTwoGenerations(pool, ring, true);
        device_->finish();
        const auto samples = drain(ring, device_->completedSubmissionSerial());
        ASSERT_EQ(samples.size(), 2u);
        EXPECT_NE(samples[0].requested_, kExhaustingDemand);
        EXPECT_EQ(samples[1].requested_, kGrownDemand);
    }
}

} // namespace

#else // other backend (e.g. Vulkan)

// Keep a registered placeholder so the suite still appears (as skipped) rather
// than silently vanishing from the cross-backend test inventory.
TEST(GpuComputeDispatchTest, SkippedOnUnsupportedBackend) {
    GTEST_SKIP() << "Headless GPU compute test targets the OpenGL and Metal backends.";
}

#endif // IR_GRAPHICS_OPENGL / IR_GRAPHICS_METAL
