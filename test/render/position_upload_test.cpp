// Voxel position uploads and the GPU passes that consume the voxel pool: the
// flush keeps GPU-owned slots and pending bytes, canvas backing growth keeps
// its resources, and the cardinal occlusion and per-axis overflow kernels are
// dispatched for real and read back.

#include <gtest/gtest.h>

#if defined(IR_GRAPHICS_OPENGL) || defined(IR_GRAPHICS_METAL)

#include "common/headless_gpu.hpp"

#include <irreden/entity/entity_manager.hpp>
#include <irreden/ir_constants.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/render/buffer.hpp>
#include <irreden/render/framebuffer.hpp>
#include <irreden/render/ir_render_enums.hpp>
#include <irreden/render/ir_render_types.hpp>
#include <irreden/render/render_device.hpp>
#include <irreden/render/shader.hpp>
#include <irreden/render/systems/system_lighting_to_trixel.hpp>
#include <irreden/render/systems/system_voxel_to_trixel.hpp>
#include <irreden/render/texture.hpp>

#if defined(IR_GRAPHICS_METAL)
#include <irreden/render/metal/metal_runtime.hpp>
#else
#include <irreden/render/ir_gl_api.hpp>
#endif

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using PositionUploadTest = IRTest::HeadlessGpuTest;
using CanvasBackingResizeTest = PositionUploadTest;

TEST_F(PositionUploadTest, CardinalOcclusionKeepsTiesPartialCoverageAndSubdivisionExtents) {
    using namespace IRRender;
    using namespace IRMath;
    constexpr int size = 512;
    constexpr int stride =
        IRSystem::System<IRSystem::VOXEL_TO_TRIXEL_STAGE_1>::kPerAxisSsboAlignBytes;
    Texture2D hiZ{TextureKind::TEXTURE_2D, size, size, TextureFormat::R32I};
    Texture2D fog{TextureKind::TEXTURE_2D, 1, 1, TextureFormat::RG32UI};
    const uvec2 revealed(255u, 1u);
    fog.clear(PixelDataFormat::RG_INTEGER, PixelDataType::UINT32, &revealed);
    vec4 position(-1.5f, 2.25f, 10.0f, 1.0f);
    const std::array<std::uint32_t, 3> voxel{0xFFFFFFFFu, 0u, 0u};
    const std::array points{position, position};
    const std::array voxels{voxel, voxel};
    const std::uint32_t activeMask = 3;
    const std::uint32_t one = 1;
    Buffer positions(points.data(), sizeof(points), BUFFER_STORAGE_DYNAMIC);
    Buffer colors(voxels.data(), sizeof(voxels), BUFFER_STORAGE_DYNAMIC);
    Buffer active(&activeMask, sizeof(activeMask), BUFFER_STORAGE_DYNAMIC);
    Buffer chunks(&one, sizeof(one), BUFFER_STORAGE_DYNAMIC);
    Buffer compacted(nullptr, 64 * sizeof(std::uint32_t), BUFFER_STORAGE_DYNAMIC);
    Buffer counts(nullptr, 2 * stride, BUFFER_STORAGE_DYNAMIC);
    FrameDataVoxelToCanvas frame{};
    frame.voxelCount_ = 2;
    frame.voxelDispatchGrid_ = ivec2(1);
    frame.trixelCanvasOffsetZ1_ = ivec2(size);
    frame.canvasSizePixels_ = ivec2(size * 2);
    frame.cullIsoMin_ = ivec2(-4096);
    frame.cullIsoMax_ = ivec2(4096);
    frame.visibleIsoBounds_ = ivec4(-4096, -4096, 4096, 4096);
    frame.feederSubCap_ = 1;
    frame.feederPassTailBase_ = 2;
    Buffer uniform(&frame, sizeof(frame), BUFFER_STORAGE_DYNAMIC);
    const IRComponents::FrameDataFogObservers observers{};
    Buffer fogUniform(&observers, sizeof(observers), BUFFER_STORAGE_DYNAMIC);
    const std::string path =
        std::string(IR_TEST_RENDER_SHADER_DIR) + "/c_voxel_visibility_compact.glsl";
    ShaderProgram program{std::vector{ShaderStage{path.c_str(), ShaderType::COMPUTE}}};
    std::vector<std::int32_t> pixels(size * size);
    VoxelIndirectDispatchParams result{};
    auto admitted = [&] {
        hiZ.subImage2D(
            0,
            0,
            size,
            size,
            PixelDataFormat::RED_INTEGER,
            PixelDataType::INT32,
            pixels.data()
        );
        uniform.subData(0, sizeof(frame), &frame);
        device()->fillBuffer(&counts, 2 * stride, 0);
        positions.bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_SingleVoxelPositions);
        colors.bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_SingleVoxelColors);
        active.bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_VoxelActiveMask);
        chunks.bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_ChunkVisibility);
        compacted.bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_CompactedVoxelIndices);
        counts.bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_IndirectDispatchParams);
        uniform.bindBase(BufferTarget::UNIFORM, kBufferIndex_FrameDataVoxelToCanvas);
        fogUniform.bindBase(BufferTarget::UNIFORM, kBufferIndex_FogObservers);
        fog.bindAsImage(0, TextureAccess::READ_ONLY, TextureFormat::RG32UI);
        hiZ.bindAsImage(1, TextureAccess::READ_ONLY, TextureFormat::R32I);
        program.use();
        device()->dispatchCompute(1, 1, 1);
        device()->memoryBarrier(BarrierType::ALL);
        device()->finish();
        counts.getSubData(0, sizeof(result), &result);
        return result.visibleCount;
    };
    // The indirect grid must match the cardinal consumers even when excess
    // groups would exit early and leave the same pixels and visible count.
#if defined(IR_GRAPHICS_METAL)
    constexpr unsigned expectedGroupsX = 1;
    constexpr unsigned expectedGroupsZ = 8;
#else
    constexpr unsigned expectedGroupsX = 2;
    constexpr unsigned expectedGroupsZ = 32;
#endif
    frame.voxelRenderOptions_ = ivec2(2, 1);
    ASSERT_EQ(admitted(), 2u);
    EXPECT_EQ(result.numGroupsX, expectedGroupsX);
    frame.voxelRenderOptions_ = ivec2(2, 16);
    ASSERT_EQ(admitted(), 2u);
    EXPECT_EQ(result.numGroupsZ, expectedGroupsZ);
    frame.voxelCount_ = 1;
    for (int mode : {0, 1, 2}) {
        for (int density : {1, 4, 16}) {
            for (int cardinal = 0; cardinal < 4; ++cardinal) {
                SCOPED_TRACE(
                    ::testing::Message()
                    << "mode=" << mode << " density=" << density << " cardinal=" << cardinal
                );
                frame.voxelRenderOptions_ = ivec2(mode, density);
                frame.rasterYaw_ = cardinal * kHalfPi;
                frame.trixelCanvasOffsetZ1_ = ivec2(size);
                const int scale = mode == 0 ? 1 : density;
                const ivec3 origin = rotateCardinalZ(
                    roundVec3HalfUp(vec3(position) * float(scale)),
                    static_cast<CardinalIndex>(cardinal)
                );
                const int nearest = pos3DtoDistance(origin) * kDepthEncodeShift;
                std::fill(pixels.begin(), pixels.end(), nearest - 16);
                frame.occlusionCullMipCount_ = 0;
                EXPECT_EQ(admitted(), 1u) << "disabled gate must retain the depth candidate";
                frame.occlusionCullMipCount_ = 1;
                EXPECT_EQ(admitted(), 0u) << "strictly hidden positive control must fire";
                std::fill(pixels.begin(), pixels.end(), nearest);
                EXPECT_EQ(admitted(), 1u) << "ties must remain eligible for winner election";
                std::fill(pixels.begin(), pixels.end(), nearest - 16);
                const std::array<ivec2, 4> offsets =
                    mode == 0
                        ? std::array<ivec2, 4>{ivec2(0), ivec2(2, 0), ivec2(0, 3), ivec2(2, 3)}
                        : std::array<ivec2, 4>{
                              ivec2(0),
                              ivec2(-scale, -scale),
                              ivec2(scale, -scale),
                              ivec2(0, 2 * scale)
                          };
                for (const auto offset : offsets) {
                    // Independent iso projections of the cell origin and three
                    // positive-axis face endpoints. Any uncovered endpoint must
                    // keep the source voxel, including the high-density reach.
                    const ivec2 texel = (ivec2(size) + pos3DtoPos2DIso(origin) + offset) / 2;
                    const int index = texel.y * size + texel.x;
                    ASSERT_GE(index, 0);
                    ASSERT_LT(index, static_cast<int>(pixels.size()));
                    pixels[index] = 65535;
                    EXPECT_EQ(admitted(), 1u);
                    pixels[index] = nearest - 16;
                }
                frame.trixelCanvasOffsetZ1_ = ivec2(-4096);
                EXPECT_EQ(admitted(), 1u) << "off-canvas hulls must not clamp to occluders";
            }
        }
    }
}

void expectEmptyCanvasDepth(const IRRender::Texture2D &texture) {
    const IRMath::uvec2 size = texture.getSize();
    std::vector<std::int32_t> pixels(std::size_t(size.x) * size.y, -1);
    IRRender::device()->memoryBarrier(IRRender::BarrierType::ALL);
    IRRender::device()->finish();
    texture.getSubImage2D(
        0,
        0,
        size.x,
        size.y,
        IRRender::PixelDataFormat::RED_INTEGER,
        IRRender::PixelDataType::INT32,
        pixels.data()
    );
    EXPECT_TRUE(
        std::all_of(
            pixels.begin(),
            pixels.end(),
            [](std::int32_t value) { return value == IRConstants::kTrixelDistanceMaxDistance; }
        )
    ) << "depth extent "
      << size.x << "x" << size.y;
}

TEST_F(CanvasBackingResizeTest, CardinalGrowthClearsBackingAndPreservesAncillaryResources) {
    using namespace IRRender;
    using Canvas = IRComponents::C_TriangleCanvasTextures;
    RenderingResourceManager resources{128};
    const auto destroyCanvas = [](Canvas *canvas) {
        canvas->onDestroy();
        delete canvas;
    };
    std::unique_ptr<Canvas, decltype(destroyCanvas)> canvas(
        new Canvas(IRMath::ivec2(8)),
        destroyCanvas
    );
    canvas->renderedSubdivisions_ = 4;
    canvas->sampleLayout_ = TrixelSampleLayout::LOCAL_TRIANGLES;
    canvas->renderedSampleLayout_ = TrixelSampleLayout::SOURCE_FACES;
    canvas->renderedCellOffset_ = IRMath::vec3(0.25f, -0.5f, 0.75f);
    canvas->sourceFaceRotation_ = IRMath::vec4(0.0f, 0.0f, 0.6f, 0.8f);
    canvas->anyPerTrixelPriority_ = 1;
    const std::array<std::uint32_t, 4> sourceData{11, 22, 33, 44};
    canvas->sourceFaces_ =
        createResource<Buffer>(sourceData.data(), sizeof(sourceData), BUFFER_STORAGE_DYNAMIC);
    canvas->sourceFaceCapacity_ = 1;
    canvas->sourceFaceOrder_ =
        createResource<Buffer>(sourceData.data(), sizeof(sourceData), BUFFER_STORAGE_DYNAMIC);
    canvas->sourceFaceOrderCapacity_ = 4;
    const auto sourceFaces = canvas->sourceFaces_;
    const auto sourceOrder = canvas->sourceFaceOrder_;
    canvas->shapeGeometry_.prepareSampleOwners(IRMath::ivec2(8));
    const auto shapeOwners = canvas->shapeGeometry_.sampleOwners_;
    canvas->shapeGeometry_.frameData_.shapeCount = 1;
    canvas->shapeGeometry_.tileCount_ = 1;
    canvas->shapeGeometry_.publishSamples(true, 1);
    const std::int32_t occupied = 17;
    const std::vector<int> occupiedDistances(8 * 8, occupied);
    canvas->writeDistances(IRMath::ivec2(0), IRMath::ivec2(8), occupiedDistances.data());
    for (const auto &mip : canvas->hiZMips_) {
        mip.second->clear(PixelDataFormat::RED_INTEGER, PixelDataType::INT32, &occupied);
    }

    canvas->resizeBacking(IRMath::ivec2(32, 16));
    EXPECT_EQ(canvas->size_, IRMath::ivec2(32, 16));
    EXPECT_EQ(canvas->getTextureColors()->getSize(), IRMath::uvec2(32, 16));
    EXPECT_EQ(canvas->getTextureEntityIds()->getSize(), IRMath::uvec2(32, 16));
    expectEmptyCanvasDepth(*canvas->getTextureDistances());
    IRMath::uvec2 expectedMipSize(32, 16);
    for (const auto &mip : canvas->hiZMips_) {
        expectedMipSize = IRMath::max((expectedMipSize + IRMath::uvec2(1)) / 2u, IRMath::uvec2(1));
        EXPECT_EQ(mip.second->getSize(), expectedMipSize);
        expectEmptyCanvasDepth(*mip.second);
    }
    EXPECT_EQ(expectedMipSize, IRMath::uvec2(1));
    EXPECT_EQ(canvas->renderedSubdivisions_, 4);
    EXPECT_EQ(canvas->sampleLayout_, TrixelSampleLayout::LOCAL_TRIANGLES);
    EXPECT_EQ(canvas->renderedSampleLayout_, TrixelSampleLayout::SOURCE_FACES);
    EXPECT_EQ(canvas->renderedCellOffset_, IRMath::vec3(0.25f, -0.5f, 0.75f));
    EXPECT_EQ(canvas->sourceFaceRotation_, IRMath::vec4(0.0f, 0.0f, 0.6f, 0.8f));
    EXPECT_EQ(canvas->anyPerTrixelPriority_, 1);
    EXPECT_EQ(canvas->sourceFaces_, sourceFaces);
    EXPECT_EQ(canvas->sourceFaceOrder_, sourceOrder);
    EXPECT_EQ(canvas->sourceFaceCapacity_, 1u);
    EXPECT_EQ(canvas->sourceFaceOrderCapacity_, 4u);
    EXPECT_EQ(canvas->shapeGeometry_.sampleOwners_, shapeOwners);
    EXPECT_FALSE(canvas->shapeGeometry_.samplesValid());
    EXPECT_EQ(canvas->shapeGeometry_.ownerSize_, IRMath::ivec2(0));
    std::array<std::uint32_t, 4> sourceReadback{};
    sourceFaces.second->getSubData(0, sizeof(sourceReadback), sourceReadback.data());
    EXPECT_EQ(sourceReadback, sourceData);
    const auto colors = canvas->textureTriangleColors_;
    const int liveResources = resources.liveResourceCount();
    canvas->resizeBacking(IRMath::ivec2(32, 16));
    EXPECT_EQ(canvas->textureTriangleColors_, colors);
    EXPECT_EQ(resources.liveResourceCount(), liveResources);
    canvas.reset();
    EXPECT_EQ(resources.liveResourceCount(), 0);
    EXPECT_EQ(resources.freeIdCount(), 128u);
}

TEST_F(CanvasBackingResizeTest, GlitchPresentationImagesSurviveOrdinaryCreationAndFollowBacking) {
    using namespace IRRender;
    using Canvas = IRComponents::C_TriangleCanvasTextures;
    RenderingResourceManager resources{32};
    const auto destroyCanvas = [](Canvas *canvas) {
        canvas->onDestroy();
        delete canvas;
    };
    std::unique_ptr<Canvas, decltype(destroyCanvas)> canvas(
        new Canvas(IRMath::ivec2(8)),
        destroyCanvas
    );

    EXPECT_TRUE(canvas->ensureGlitchPresentationImages());
    const auto source = canvas->glitchSourceLitColors_;
    const auto overrides = canvas->glitchPresentationOverrides_;
    EXPECT_FALSE(canvas->ensureGlitchPresentationImages());
    EXPECT_EQ(canvas->glitchSourceLitColors_, source);
    EXPECT_EQ(canvas->glitchPresentationOverrides_, overrides);
    canvas->createGlitchImages();
    EXPECT_EQ(canvas->glitchSourceLitColors_, source);
    EXPECT_EQ(canvas->glitchPresentationOverrides_, overrides);
    EXPECT_TRUE(canvas->hasGlitchImages());
    EXPECT_TRUE(canvas->hasGlitchPresentationImages());

    canvas->resizeBacking(IRMath::ivec2(16, 12));
    EXPECT_FALSE(canvas->hasGlitchImages());
    EXPECT_FALSE(canvas->hasGlitchPresentationImages());
    EXPECT_TRUE(canvas->ensureGlitchPresentationImages());
    EXPECT_EQ(canvas->glitchSourceLitColors_.second->getSize(), IRMath::uvec2(16, 12));
    EXPECT_EQ(canvas->glitchPresentationOverrides_.second->getSize(), IRMath::uvec2(16, 12));

    IRSystem::System<IRSystem::LIGHTING_TO_TRIXEL> lighting;
    Canvas secondCanvas(IRMath::ivec2(8));
    EXPECT_EQ(lighting.glitchPresentationImageCreationCount_, 0u);
    lighting.ensureGlitchPresentationImages(secondCanvas);
    EXPECT_EQ(lighting.glitchPresentationImageCreationCount_, 1u);
    const auto secondSource = secondCanvas.glitchSourceLitColors_;
    const auto secondOverrides = secondCanvas.glitchPresentationOverrides_;
    lighting.ensureGlitchPresentationImages(secondCanvas);
    EXPECT_EQ(lighting.glitchPresentationImageCreationCount_, 1u);
    EXPECT_EQ(secondCanvas.glitchSourceLitColors_, secondSource);
    EXPECT_EQ(secondCanvas.glitchPresentationOverrides_, secondOverrides);
    secondCanvas.onDestroy();

    canvas.reset();
    EXPECT_EQ(resources.liveResourceCount(), 0);
}

// The decoded bulk readers strip every carrier field from a full 64-bit id:
// a non-square RG32UI plane seeded with ids whose masked high word is nonzero
// and carrier flags set reads back, per texel, as the seeded id on both the
// main canvas and a per-axis canvas — and as readEntityIdAt — while the raw
// reader still exposes the flags.
TEST_F(CanvasBackingResizeTest, DecodedEntityIdReadersStripCarrierFieldsFromFullIds) {
    using namespace IRRender;
    using Canvas = IRComponents::C_TriangleCanvasTextures;
    RenderingResourceManager resources{32};
    const IRMath::ivec2 size{5, 3};
    const std::uint32_t flags = kEntityIdFogBodyMaskInHighWord | kEntityIdCutFaceMaskInHighWord |
                                (1u << kEntityIdPriorityShiftInHighWord);
    std::vector<IREntity::EntityId> seeded;
    std::vector<IRMath::uvec2> carriers;
    for (int i = 0; i < size.x * size.y; ++i) {
        const IREntity::EntityId id = (IREntity::EntityId{0x2u + (i % 3u)} << 32) | (0x100u + i);
        seeded.push_back(id);
        carriers.emplace_back(
            static_cast<std::uint32_t>(id),
            static_cast<std::uint32_t>(id >> 32) | (i % 2 == 0 ? flags : 0u)
        );
    }
    ASSERT_NE(static_cast<std::uint32_t>(seeded.front() >> 32) & kEntityIdHighWordMask, 0u);

    const auto destroyCanvas = [](Canvas *canvas) {
        canvas->onDestroy();
        delete canvas;
    };
    std::unique_ptr<Canvas, decltype(destroyCanvas)> canvas(new Canvas(size), destroyCanvas);
    canvas->textureTriangleEntityIds_.second->subImage2D(
        0,
        0,
        size.x,
        size.y,
        PixelDataFormat::RG_INTEGER,
        PixelDataType::UINT32,
        carriers.data()
    );
    IRComponents::PerAxisCanvasStore::AxisTextures axis;
    axis.entityIds_ = IRComponents::detail::makeCanvasEntityIdTexture(size);
    axis.entityIds_.second->subImage2D(
        0,
        0,
        size.x,
        size.y,
        PixelDataFormat::RG_INTEGER,
        PixelDataType::UINT32,
        carriers.data()
    );
    device()->finish();

    std::vector<IREntity::EntityId> ids;
    std::vector<IRMath::uvec2> raw;
    std::vector<IREntity::EntityId> axisIds;
    canvas->readEntityIds(ids);
    canvas->readEntityIdCarriers(raw);
    axis.readEntityIds(size, axisIds);
    ASSERT_EQ(ids.size(), seeded.size());
    ASSERT_EQ(raw.size(), seeded.size());
    ASSERT_EQ(axisIds.size(), seeded.size());
    for (int y = 0; y < size.y; ++y) {
        for (int x = 0; x < size.x; ++x) {
            const std::size_t i = static_cast<std::size_t>(y) * size.x + x;
            EXPECT_EQ(ids[i], seeded[i]) << x << "," << y;
            EXPECT_EQ(ids[i], canvas->readEntityIdAt(IRMath::ivec2(x, y))) << x << "," << y;
            EXPECT_EQ(axisIds[i], seeded[i]) << x << "," << y;
            EXPECT_EQ(raw[i], carriers[i]) << x << "," << y;
        }
    }
    EXPECT_EQ(raw.front().y & flags, flags);

    destroyResource<Texture2D>(axis.entityIds_.first);
    canvas.reset();
    EXPECT_EQ(resources.liveResourceCount(), 0);
}

TEST_F(CanvasBackingResizeTest, ResolveGrowthAndParkedResumePreserveFaceStoreAndScratch) {
    using namespace IRRender;
    using Axes = IRComponents::C_PerAxisTrixelCanvases;
    RenderingResourceManager resources{128};
    struct PoolEdgeRestore {
        int previous_ = VoxelPoolConfig::getEdge();
        ~PoolEdgeRestore() {
            VoxelPoolConfig::setSize(previous_);
        }
    } restorePool;
    VoxelPoolConfig::setSize(8);
    const auto destroyAxes = [](Axes *axes) {
        axes->onDestroy();
        delete axes;
    };
    std::unique_ptr<Axes, decltype(destroyAxes)> axes(new Axes, destroyAxes);
    axes->allocate(IRMath::ivec2(8, 16), IRMath::ivec2(8));
    for (auto &axis : axes->axes_) {
        axis.createGlitchScratch(axes->size_);
        axis.createGlitchHistory(axes->size_);
    }
    axes->createGlitchWorklist();
    const auto faceTextures = axes->axes_;
    const auto winners = axes->winnerIds_;
    const auto voxelEntityIds = axes->voxelEntityIds_;
    const auto compacted = axes->cellCompacted_;
    const auto indirect = axes->cellIndirect_;
    const auto glitchFlags = axes->glitchTileFlags_;
    const auto glitchList = axes->glitchTileList_;
    const auto glitchArgs = axes->glitchTileArgs_;
    const auto glitchGrid = axes->glitchTileGrid_;
    const int glitchStride = axes->glitchTileRegionStride_;
    const auto layout = axes->overflowScratchLayout();
    const int liveResources = resources.liveResourceCount();
    const std::uint32_t scratchValue = 0x12345678u;
    winners.second->subData(0, sizeof(scratchValue), &scratchValue);
    const std::array<std::uint32_t, 4> mainIds{13u, 1u, 17u, 2u};
    Buffer sharedIds(mainIds.data(), sizeof(mainIds), BUFFER_STORAGE_DYNAMIC);
    device()->copyBufferSubData(&sharedIds, 0, voxelEntityIds.second, 0, sizeof(mainIds));
    const std::array<std::uint32_t, 4> privateIds{91u, 3u, 97u, 4u};
    sharedIds.subData(0, sizeof(privateIds), privateIds.data());
    device()->finish();
    const auto expectRetainedFaces = [&] {
        for (int axis = 0; axis < Axes::kAxisCount; ++axis) {
            EXPECT_EQ(axes->axes_[axis].colors_, faceTextures[axis].colors_);
            EXPECT_EQ(axes->axes_[axis].distances_, faceTextures[axis].distances_);
            EXPECT_EQ(axes->axes_[axis].entityIds_, faceTextures[axis].entityIds_);
            EXPECT_EQ(axes->axes_[axis].ao_, faceTextures[axis].ao_);
            EXPECT_EQ(axes->axes_[axis].sunShadow_, faceTextures[axis].sunShadow_);
            EXPECT_EQ(
                axes->axes_[axis].glitchScratchColors_,
                faceTextures[axis].glitchScratchColors_
            );
            EXPECT_EQ(
                axes->axes_[axis].glitchHistoryColors_,
                faceTextures[axis].glitchHistoryColors_
            );
            EXPECT_EQ(
                axes->axes_[axis].glitchHistoryEntityIds_,
                faceTextures[axis].glitchHistoryEntityIds_
            );
        }
        EXPECT_EQ(axes->winnerIds_, winners);
        EXPECT_EQ(axes->voxelEntityIds_, voxelEntityIds);
        std::array<std::uint32_t, 4> retainedIds{};
        axes->voxelEntityIds_.second->getSubData(0, sizeof(retainedIds), retainedIds.data());
        EXPECT_EQ(retainedIds, mainIds);
        EXPECT_EQ(axes->cellCompacted_, compacted);
        EXPECT_EQ(axes->cellIndirect_, indirect);
        EXPECT_EQ(axes->glitchTileFlags_, glitchFlags);
        EXPECT_EQ(axes->glitchTileList_, glitchList);
        EXPECT_EQ(axes->glitchTileArgs_, glitchArgs);
        EXPECT_EQ(axes->glitchTileGrid_, glitchGrid);
        EXPECT_EQ(axes->glitchTileRegionStride_, glitchStride);
        EXPECT_EQ(axes->overflowScratchLayout(), layout);
        EXPECT_EQ(resources.liveResourceCount(), liveResources);
        std::uint32_t scratchReadback = 0;
        winners.second->getSubData(0, sizeof(scratchReadback), &scratchReadback);
        EXPECT_EQ(scratchReadback, scratchValue);
    };
    for (IRMath::ivec2 target : {IRMath::ivec2(16), IRMath::ivec2(32, 16)}) {
        if (target.x == 32) {
            axes->park();
            EXPECT_FALSE(axes->isAllocated());
            EXPECT_TRUE(axes->hasParked());
            axes->unpark();
        }
        const std::int32_t occupied = 17;
        axes->resolveDepth_.second
            ->clear(PixelDataFormat::RED_INTEGER, PixelDataType::INT32, &occupied);
        axes->resizeResolveDepth(target);
        EXPECT_EQ(axes->mainSize_, target);
        EXPECT_EQ(axes->resolveDepth_.second->getSize(), IRMath::uvec2(target));
        expectEmptyCanvasDepth(*axes->resolveDepth_.second);
        expectRetainedFaces();
        const auto resolve = axes->resolveDepth_;
        axes->resizeResolveDepth(target);
        EXPECT_EQ(axes->resolveDepth_, resolve);
    }
    axes.reset();
    EXPECT_EQ(resources.liveResourceCount(), 0);
    EXPECT_EQ(resources.freeIdCount(), 128u);
}

TEST_F(PositionUploadTest, FramebufferEntityIdsAllocateLazilyAndClearIndependently) {
    using namespace IRRender;
    Framebuffer target{
        IRMath::ivec2(4),
        IRMath::ivec2(2),
        TextureFormat::RGBA8,
        TextureFormat::DEPTH24_STENCIL8
    };
    EXPECT_THROW(target.getTextureEntityIds(), std::runtime_error);
    EXPECT_THROW(target.clearEntityIds(), std::runtime_error);
    target.bindWithEntityIds();
    EXPECT_EQ(target.getTextureEntityIds().getSize(), IRMath::uvec2(6));
    const IRMath::uvec2 owner(17u, 29u);
    const std::uint8_t color[4]{31, 63, 127, 255};
    target.getTextureColorForWrite()
        .clear(PixelDataFormat::RGBA, PixelDataType::UNSIGNED_BYTE, color);
    target.getTextureEntityIds().clear(PixelDataFormat::RG_INTEGER, PixelDataType::UINT32, &owner);
    target.clearEntityIds();
    target.bind();
    device()->finish();
    IRMath::uvec2 actual(1);
    target.getTextureEntityIds()
        .getSubImage2D(0, 0, 1, 1, PixelDataFormat::RG_INTEGER, PixelDataType::UINT32, &actual);
    EXPECT_EQ(actual, IRMath::uvec2(0));
    std::array<std::uint8_t, 4> actualColor{};
    target.getTextureColor().getSubImage2D(
        0,
        0,
        1,
        1,
        PixelDataFormat::RGBA,
        PixelDataType::UNSIGNED_BYTE,
        actualColor.data()
    );
    EXPECT_EQ(actualColor, (std::array<std::uint8_t, 4>{31, 63, 127, 255}));
    target.unbind();
}

TEST_F(PositionUploadTest, OverflowSortHandlesFirstPopulationAndCountTransitions) {
    using namespace IRRender;
    using Axes = IRComponents::C_PerAxisTrixelCanvases;
    constexpr std::uint32_t cap = 1u << 19;
    const auto layout = Axes::scratchLayoutFor(64, static_cast<int>(cap));
    const std::uint32_t ctrl = static_cast<std::uint32_t>(layout.y);
    const std::uint32_t entries = static_cast<std::uint32_t>(layout.z);
    using Record = std::array<std::uint32_t, kFaceSortRecordWords>;
    std::vector<std::uint32_t> words(entries + cap * kFaceSortRecordWords, 0xA5A5A5A5u);
    Buffer scratch(words.data(), words.size() * sizeof(std::uint32_t), BUFFER_STORAGE_DYNAMIC);
    FrameDataVoxelToCanvas frame{};
    frame.overflowScratchLayout_ = layout;
    Buffer uniform(&frame, sizeof(frame), BUFFER_STORAGE_DYNAMIC);
    constexpr std::uint32_t argsUints =
        Axes::kOverflowSortCommandCount * Axes::kOverflowSortCommandUints;
    std::vector<std::uint32_t> argsWords(argsUints, 0xA5A5A5A5u);
    Buffer args(argsWords.data(), argsWords.size() * sizeof(std::uint32_t), BUFFER_STORAGE_DYNAMIC);
    const std::string path =
        std::string(IR_TEST_RENDER_SHADER_DIR) + "/c_per_axis_overflow_sort.glsl";
    ShaderProgram program{std::vector{ShaderStage{path.c_str(), ShaderType::COMPUTE}}};
    const auto recordLess = [](const Record &a, const Record &b) {
        if (a[0] != b[0])
            return a[0] < b[0];
        if (a[2] != b[2])
            return a[2] < b[2];
        if (a[1] != b[1])
            return a[1] < b[1];
        return a[3] < b[3];
    };
    struct SortCase {
        std::uint32_t count;
        std::uint32_t admittedChunks;
        std::uint32_t liveVoxels;
    };
    for (const SortCase sortCase : {
             SortCase{0u, 0u, 0u},
             SortCase{1024u, 4u, 1024u},
             SortCase{4097u, 6u, 1366u},
             SortCase{12291u, 17u, 4097u},
             SortCase{1u, 1u, 1u},
             SortCase{0u, 1u, 1u},
             SortCase{262145u, 342u, 87382u},
         }) {
        const std::uint32_t count = sortCase.count;
        SCOPED_TRACE(
            ::testing::Message() << "count=" << count << " admittedChunks="
                                 << sortCase.admittedChunks << " liveVoxels=" << sortCase.liveVoxels
        );
        words[ctrl + 1] = count;
        std::vector<Record> expected;
        expected.reserve(count);
        for (std::uint32_t i = 0; i < count; ++i) {
            Record record{
                (i / 4u) % 37u,
                ((i / 4u) * 97u) % 65521u,
                ((i / 4u) * 41u) % 101u,
                count - i
            };
            expected.push_back(record);
            for (std::uint32_t word = 0; word < kFaceSortRecordWords; ++word)
                words[entries + i * kFaceSortRecordWords + word] = record[word];
        }
        std::sort(expected.begin(), expected.end(), recordLess);
        scratch.subData(0, words.size() * sizeof(std::uint32_t), words.data());
        args.subData(0, argsWords.size() * sizeof(std::uint32_t), argsWords.data());
        scratch.bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_PerAxisResolveScratch);
        args.bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_IndirectDispatchParams);
        uniform.bindBase(BufferTarget::UNIFORM, kBufferIndex_FrameDataVoxelToCanvas);
        program.use();
        auto step = [&](int mode,
                        std::uint32_t k,
                        std::uint32_t lo,
                        std::uint32_t hi,
                        std::uint32_t command) {
            frame.overflowSortStep_ = IRMath::ivec4(mode, k, lo, hi);
            uniform.subData(0, sizeof(frame), &frame);
            const auto offset =
                static_cast<std::ptrdiff_t>(command * Axes::kOverflowSortCommandUints) *
                sizeof(std::uint32_t);
#if defined(IR_GRAPHICS_METAL)
            if (mode == 3)
                device_->dispatchCompute(1, 1, 1);
            else
                device_->dispatchComputeIndirect(&args, offset);
            device_->memoryBarrier(BarrierType::SHADER_STORAGE);
            device_->memoryBarrier(BarrierType::COMMAND);
#else
            if (mode == 3)
                ENG_API->glDispatchCompute(1, 1, 1);
            else {
                ENG_API->glBindBuffer(GL_DISPATCH_INDIRECT_BUFFER, args.getHandle());
                ENG_API->glDispatchComputeIndirect(offset);
            }
            ENG_API->glMemoryBarrier(GL_ALL_BARRIER_BITS);
#endif
        };
        const auto entryBound = IRSystem::detail::overflowSortEntryBound(
            sortCase.admittedChunks,
            sortCase.liveVoxels,
            cap
        );
        const auto dispatchSpan = IRSystem::detail::overflowSortDispatchSpan(entryBound, cap);
        EXPECT_GE(entryBound, count);
        IRSystem::detail::forEachOverflowSortStep(
            dispatchSpan,
            [&](int mode,
                std::uint32_t k,
                std::uint32_t pLo,
                std::uint32_t pHi,
                std::uint32_t commandIndex) { step(mode, k, pLo, pHi, commandIndex); }
        );
        EXPECT_GE(dispatchSpan, count);
#if defined(IR_GRAPHICS_METAL)
        device_->finish();
#else
        ENG_API->glFinish();
#endif
        std::vector<std::uint32_t> actual(words.size());
        scratch.getSubData(0, actual.size() * sizeof(std::uint32_t), actual.data());
        std::vector<Record> observed;
        observed.reserve(count);
        for (std::uint32_t i = 0; i < count; ++i) {
            Record record{};
            for (std::uint32_t word = 0; word < kFaceSortRecordWords; ++word) {
                record[word] = actual[entries + i * kFaceSortRecordWords + word];
            }
            observed.push_back(record);
        }
        EXPECT_EQ(observed, expected);
        for (std::uint32_t i = 0; i < static_cast<std::uint32_t>(entries - ctrl); ++i)
            EXPECT_EQ(actual[ctrl + i], words[ctrl + i]);
        std::vector<std::uint32_t> grids(argsUints);
        args.getSubData(0, grids.size() * sizeof(std::uint32_t), grids.data());
        EXPECT_LE(grids[0], 1024u);
        EXPECT_EQ(grids[1] == 0, count == 0);
        if (count == 262145u)
            EXPECT_EQ(grids[1], 2u);
        if (count == 0) {
            for (std::uint32_t command = 0; command < Axes::kOverflowSortCommandCount; ++command)
                EXPECT_EQ(grids[command * Axes::kOverflowSortCommandUints + 1], 0u);
        }
    }
}

TEST_F(PositionUploadTest, OverflowLightingDispatchUsesCurrentCountAndPreservesDrawArguments) {
    using namespace IRRender;
    const std::string path =
        std::string(IR_TEST_RENDER_SHADER_DIR) + "/c_per_axis_cell_finalize.glsl";
    ShaderProgram program{std::vector{ShaderStage{path.c_str(), ShaderType::COMPUTE}}};
    struct Case {
        std::uint32_t count;
        std::uint32_t groupsX;
        std::uint32_t groupsY;
    };
    // Nonempty-to-empty and X-to-Y spill transitions must overwrite stale args.
    const Case cases[] = {
        {8388608, 1024, 128},
        {0, 1, 0},
        {1, 1, 1},
        {64, 1, 1},
        {65, 2, 1},
        {65536, 1024, 1},
        {65537, 1024, 2},
        {0, 1, 0}
    };
    constexpr std::size_t stride = kPerAxisCellIndirectStrideBytes / sizeof(std::uint32_t);
    std::vector<std::uint32_t> expected(stride * 3, 0xA5A5A5A5u);
    for (std::size_t axis = 0; axis < 3; ++axis) {
        expected[axis * stride + 1] = static_cast<std::uint32_t>(axis * 257);
    }
    Buffer indirect(
        expected.data(),
        expected.size() * sizeof(std::uint32_t),
        BUFFER_STORAGE_DYNAMIC
    );
    std::vector<std::uint32_t> control(stride * 2, 0xDEADBEEFu);
    Buffer scratch(control.data(), control.size() * sizeof(std::uint32_t), BUFFER_STORAGE_DYNAMIC);
    for (const auto &entry : cases) {
        SCOPED_TRACE(entry.count);
        control[stride + 1] = entry.count;
        scratch.subData(0, control.size() * sizeof(std::uint32_t), control.data());
        scratch.bindRange(
            BufferTarget::SHADER_STORAGE,
            kBufferIndex_PerAxisResolveScratch,
            kPerAxisCellIndirectStrideBytes,
            kPerAxisCellIndirectStrideBytes
        );
        indirect.bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_PerAxisCellIndirect);
        program.use();
#if defined(IR_GRAPHICS_METAL)
        device_->dispatchCompute(3, 1, 1);
        device_->finish();
#else
        ENG_API->glDispatchCompute(3, 1, 1);
        ENG_API->glMemoryBarrier(GL_ALL_BARRIER_BITS);
        ENG_API->glFinish();
#endif
        for (std::size_t axis = 0; axis < 3; ++axis) {
            const auto base =
                axis * stride + kPerAxisCellDispatchArgsOffsetBytes / sizeof(std::uint32_t);
            expected[base] = axis == 0 ? 1 : static_cast<std::uint32_t>(axis + 1);
            expected[base + 1] = axis == 0 ? 0 : 1;
            expected[base + 2] = 1;
            expected[base + 3] = static_cast<std::uint32_t>(axis * 257);
        }
        const auto base = kOverflowLightingDispatchArgsOffsetBytes / sizeof(std::uint32_t);
        expected[base] = entry.groupsX;
        expected[base + 1] = entry.groupsY;
        expected[base + 2] = 1;
        expected[base + 3] = entry.count;
        std::vector<std::uint32_t> actual(expected.size());
        indirect.getSubData(0, actual.size() * sizeof(std::uint32_t), actual.data());
        EXPECT_EQ(actual, expected);
        std::vector<std::uint32_t> actualControl(control.size());
        scratch.getSubData(0, actualControl.size() * sizeof(std::uint32_t), actualControl.data());
        EXPECT_EQ(actualControl, control);
    }
}

TEST_F(PositionUploadTest, ScatterCellTieCodesSurviveDepthQuantization) {
    using namespace IRRender;
    const std::uint32_t bands[] = {0u, 1u, 131071u, 262143u, 262144u, 262145u, 524286u, 524287u};
    std::vector<float> values(128, -1.0f);
    Buffer output{
        values.data(),
        values.size() * sizeof(float),
        BUFFER_STORAGE_NONE,
        BufferTarget::SHADER_STORAGE,
        0
    };
    const std::string path = std::string(IR_TEST_GPU_SHADER_DIR) + "/c_scatter_depth_probe.glsl";
    ShaderProgram program{std::vector{ShaderStage{path.c_str(), ShaderType::COMPUTE}}};
    program.use();
    output.bindBase(BufferTarget::SHADER_STORAGE, 0);
#if defined(IR_GRAPHICS_METAL)
    device_->dispatchCompute(128, 1, 1);
    device_->finish();
#else
    ENG_API->glDispatchCompute(128, 1, 1);
    ENG_API->glMemoryBarrier(GL_ALL_BARRIER_BITS);
    ENG_API->glFinish();
#endif
    output.getSubData(0, values.size() * sizeof(float), values.data());
    for (std::uint32_t i = 0; i < values.size(); ++i) {
        // Each cell-tie step spans two D24 codes; odd codes are unused.
        const std::uint32_t expected = bands[i >> 4u] * 32u + (i & 15u) * 2u;
        ASSERT_GE(values[i], 0.0f);
        ASSERT_LE(values[i], 1.0f);
        const auto depth24 = static_cast<std::uint32_t>(double(values[i]) * 16777215.0 + 0.5);
        EXPECT_EQ(depth24, expected) << "code " << expected;
        if (i != 0) {
            EXPECT_GT(values[i], values[i - 1]) << "float depth code " << expected;
        }
    }
    EXPECT_EQ(values.front(), 0.0f);
    EXPECT_EQ(values.back(), 1.0f - 1.0f / 16777216.0f);
}

// Disjoint single-slot ranges, every other slot from 0, until the position
// queue saturates: repeats and touching ranges coalesce, so only this many
// disjoint ranges can. The pool needs `kSaturatingSlots` of capacity.
constexpr std::size_t kSaturatingSlots =
    2 * (IRComponents::C_VoxelPool::kMaxPendingPositionRanges + 1);
void saturatePositionQueue(IRComponents::C_VoxelPool &pool) {
    for (std::size_t i = 0; !pool.positionRangesSaturated(); i += 2) {
        pool.queuePositionRange(i, 1);
    }
}

// Slots whose bit is set in `gpuMask` are GPU-transform-owned. A saturated
// queue takes the static-scan path; otherwise every static slot is queued on
// its own, so GPU-owned slots split the pending batch into disjoint runs. A
// queued GPU fill stands in for the transform prepass, and a snapshot copied
// from the buffer before the flush must keep the pre-upload contents. The fill
// byte is nonzero so it cannot pass for a fresh allocation's zeroed memory.
void expectPositionFlushPreservesGpuOwnedSlots(
    bool saturate, bool queuedGpuWrite, unsigned gpuMask
) {
    using namespace IRRender;
    using namespace IRComponents;
    using namespace IRMath;
    constexpr std::size_t slotCount = 8;
    // Saturation needs a pool wide enough for that many disjoint ranges; the
    // first `slotCount` slots carry the GPU mask and are the ones compared.
    const std::size_t poolSlots = saturate ? kSaturatingSlots : slotCount;
    const std::size_t bytes = poolSlots * sizeof(VoxelGpuPosition);
    constexpr std::uint8_t kGpuFill = 0x11;
    VoxelGpuPosition gpuFilled;
    std::memset(&gpuFilled, kGpuFill, sizeof(gpuFilled));
    C_VoxelPool pool(ivec3(static_cast<int>(poolSlots), 1, 1));
    pool.allocateVoxels(poolSlots);
    std::vector<VoxelGpuPosition> seeded(poolSlots, {vec3(-99.0f), 0.0f});
    for (std::size_t i = 0; i < slotCount; ++i) {
        pool.getPositionGlobals()[i].pos_ = vec3(static_cast<float>(i + 1));
        pool.setTransformIndexForRange(i, 1, (gpuMask & (1u << i)) ? 0u : kVoxelTransformStatic);
    }
    pool.clearPendingPositionRanges();
    Buffer positions(seeded.data(), bytes, BUFFER_STORAGE_DYNAMIC);
    if (saturate) {
        saturatePositionQueue(pool);
        ASSERT_TRUE(pool.positionRangesSaturated());
    } else {
        for (std::size_t i = 0; i < slotCount; ++i) {
            if (!(gpuMask & (1u << i))) {
                pool.queuePositionRange(i, 1);
            }
        }
    }
#if defined(IR_GRAPHICS_METAL)
    const std::vector<VoxelGpuPosition> snapshotSeed(poolSlots, {vec3(-7.0f), 0.0f});
    Buffer snapshot(snapshotSeed.data(), bytes, BUFFER_STORAGE_DYNAMIC);
    if (queuedGpuWrite) {
        device()->fillBuffer(&positions, bytes, kGpuFill);
        auto *blit = metalCommandBuffer()->blitCommandEncoder();
        blit->copyFromBuffer(
            static_cast<MTL::Buffer *>(positions.getNativeBuffer()),
            0,
            static_cast<MTL::Buffer *>(snapshot.getNativeBuffer()),
            0,
            bytes
        );
        blit->endEncoding();
    }
#endif
    std::vector<BufferUploadRange> scratch;
    IRSystem::flushPendingPositionRanges(pool, &positions, scratch);
#if defined(IR_GRAPHICS_METAL)
    device()->finish();
#endif
    std::vector<VoxelGpuPosition> result(poolSlots);
    positions.getSubData(0, bytes, result.data());
    for (std::size_t i = 0; i < slotCount; ++i) {
        const vec3 expected = (gpuMask & (1u << i))
                                  ? (queuedGpuWrite ? gpuFilled.pos_ : seeded[i].pos_)
                                  : pool.getPositionGlobals()[i].pos_;
        EXPECT_EQ(result[i].pos_, expected) << "slot " << i;
    }
#if defined(IR_GRAPHICS_METAL)
    if (queuedGpuWrite) {
        snapshot.getSubData(0, bytes, result.data());
        for (std::size_t i = 0; i < slotCount; ++i) {
            EXPECT_EQ(result[i].pos_, gpuFilled.pos_) << "snapshot slot " << i;
        }
    }
#endif
    EXPECT_TRUE(pool.getPendingPositionRanges().empty());
    EXPECT_TRUE(scratch.empty());
}

#if defined(IR_GRAPHICS_METAL)
const std::vector<bool> kQueuedGpuWriteModes{false, true};
#else
const std::vector<bool> kQueuedGpuWriteModes{false};
#endif
constexpr std::array<unsigned, 5> kGpuOwnedMasks{0u, 0x0Au, 0x55u, 0xAAu, 0xFFu};

TEST_F(PositionUploadTest, SaturatedQueuePreservesGpuOwnedPositions) {
    for (const bool queuedGpuWrite : kQueuedGpuWriteModes) {
        SCOPED_TRACE(queuedGpuWrite);
        for (const unsigned gpuMask : kGpuOwnedMasks) {
            SCOPED_TRACE(gpuMask);
            expectPositionFlushPreservesGpuOwnedSlots(true, queuedGpuWrite, gpuMask);
        }
    }
}

// The mostly-static million's shape: one single-voxel range per moving cell,
// scattered through a pool of settled cells. The flush submits those slots and
// nothing else: no fallback to a whole CPU-pool upload.
TEST_F(PositionUploadTest, TenThousandDisjointRangesSubmitOnlyTheirSlots) {
    using namespace IRRender;
    using namespace IRComponents;
    using namespace IRMath;
    constexpr std::size_t kMoving = 10000;
    constexpr std::size_t kStride = 4;
    constexpr std::size_t slotCount = kMoving * kStride;
    constexpr std::size_t bytes = slotCount * sizeof(VoxelGpuPosition);
    C_VoxelPool pool(ivec3(static_cast<int>(slotCount), 1, 1));
    pool.allocateVoxels(slotCount);
    for (std::size_t i = 0; i < slotCount; ++i) {
        pool.getPositionGlobals()[i].pos_ = vec3(static_cast<float>(i + 1));
    }
    pool.clearPendingPositionRanges();
    // Two catch-up updates queue every moving cell before the flush.
    for (int update = 0; update < 2; ++update) {
        for (std::size_t cell = 0; cell < kMoving; ++cell) {
            pool.queuePositionRange(cell * kStride, 1);
        }
    }
    ASSERT_FALSE(pool.positionRangesSaturated());

    const std::vector<VoxelGpuPosition> seeded(slotCount, {vec3(-99.0f), 0.0f});
    Buffer positions(seeded.data(), bytes, BUFFER_STORAGE_DYNAMIC);
#if defined(IR_GRAPHICS_METAL)
    device_->fillBuffer(&positions, bytes, 0x11);
    const BufferWriteStats writesBefore = metalBufferWriteStats();
#endif
    std::vector<BufferUploadRange> scratch;
    RenderRunWitness &witness = renderRunWitness();
    const std::uint64_t bytesBefore = witness.framePositionBytes_;
    IRSystem::flushPendingPositionRanges(pool, &positions, scratch);
    EXPECT_EQ(witness.framePositionBytes_ - bytesBefore, kMoving * sizeof(VoxelGpuPosition));
#if defined(IR_GRAPHICS_METAL)
    EXPECT_EQ(metalBufferWriteStats().stagedGpuCopies_ - writesBefore.stagedGpuCopies_, 1u);
#endif
    witness.framePositionBytes_ = bytesBefore;
#if defined(IR_GRAPHICS_METAL)
    device_->finish();
#endif
    std::vector<VoxelGpuPosition> result(slotCount);
    positions.getSubData(0, bytes, result.data());
#if defined(IR_GRAPHICS_METAL)
    VoxelGpuPosition gpuFilled;
    std::memset(&gpuFilled, 0x11, sizeof(gpuFilled));
#endif
    for (std::size_t i = 0; i < slotCount; ++i) {
        const vec3 expected = i % kStride == 0 ? pool.getPositionGlobals()[i].pos_
#if defined(IR_GRAPHICS_METAL)
                                               : gpuFilled.pos_;
#else
                                               : vec3(-99.0f);
#endif
        ASSERT_EQ(result[i].pos_, expected) << "slot " << i;
    }
    EXPECT_TRUE(pool.getPendingPositionRanges().empty());
}

TEST_F(PositionUploadTest, PendingBatchPreservesGpuOwnedGaps) {
    for (const bool queuedGpuWrite : kQueuedGpuWriteModes) {
        SCOPED_TRACE(queuedGpuWrite);
        for (const unsigned gpuMask : kGpuOwnedMasks) {
            SCOPED_TRACE(gpuMask);
            expectPositionFlushPreservesGpuOwnedSlots(false, queuedGpuWrite, gpuMask);
        }
    }
}

TEST_F(PositionUploadTest, SparseRangesUpdateSpansAndKeepGaps) {
    using namespace IRRender;
    constexpr std::uint32_t kSeed = 0xA5A5A5A5u;
    const std::array<std::uint32_t, 2> first{1u, 2u};
    const std::uint32_t second = 3u;
    const std::array<std::uint32_t, 3> third{4u, 5u, 6u};
    const std::array<BufferUploadRange, 3> ranges{
        BufferUploadRange{1 * sizeof(std::uint32_t), sizeof(first), first.data()},
        BufferUploadRange{5 * sizeof(std::uint32_t), sizeof(second), &second},
        BufferUploadRange{12 * sizeof(std::uint32_t), sizeof(third), third.data()},
    };
    std::vector<std::uint32_t> expected(16, kSeed);
    std::copy(first.begin(), first.end(), expected.begin() + 1);
    expected[5] = second;
    std::copy(third.begin(), third.end(), expected.begin() + 12);

    const std::vector<std::uint32_t> seed(16, kSeed);
    Buffer buffer(seed.data(), seed.size() * sizeof(std::uint32_t), BUFFER_STORAGE_DYNAMIC);
    buffer.subDataRanges(ranges);
#if defined(IR_GRAPHICS_METAL)
    device_->finish();
#endif
    std::vector<std::uint32_t> readback(seed.size());
    buffer.getSubData(0, readback.size() * sizeof(std::uint32_t), readback.data());
    EXPECT_EQ(readback, expected);
}

TEST_F(PositionUploadTest, SparseRangesRequireSortedDisjointOffsetsOnEveryBackend) {
    using namespace IRRender;
    const std::array<std::uint32_t, 4> seed{};
    Buffer buffer(seed.data(), sizeof(seed), BUFFER_STORAGE_DYNAMIC);
    const std::array<BufferUploadRange, 2> ranges{
        BufferUploadRange{2 * sizeof(std::uint32_t), sizeof(std::uint32_t), &seed[2]},
        BufferUploadRange{sizeof(std::uint32_t), sizeof(std::uint32_t), &seed[1]},
    };
    EXPECT_THROW(buffer.subDataRanges(ranges), std::runtime_error);
}

#if defined(IR_GRAPHICS_METAL)
TEST_F(PositionUploadTest, ConsecutivePartialUploadsPreserveGpuWritesAndOldSnapshots) {
    using namespace IRRender;
    for (const bool reverse : {false, true}) {
        std::vector<std::uint32_t> seed(4, 0u);
        Buffer positions(seed.data(), seed.size() * sizeof(std::uint32_t), BUFFER_STORAGE_DYNAMIC);
        Buffer snapshot(seed.data(), seed.size() * sizeof(std::uint32_t), BUFFER_STORAGE_DYNAMIC);
        device_->fillBuffer(&positions, seed.size() * sizeof(std::uint32_t), 0x11);
        auto *blit = metalCommandBuffer()->blitCommandEncoder();
        blit->copyFromBuffer(
            static_cast<MTL::Buffer *>(positions.getNativeBuffer()),
            0,
            static_cast<MTL::Buffer *>(snapshot.getNativeBuffer()),
            0,
            seed.size() * sizeof(std::uint32_t)
        );
        blit->endEncoding();
        const std::uint32_t first = 0x22222222;
        const std::uint32_t second = 0x33333333;
        if (reverse) {
            positions.subData(2 * sizeof(std::uint32_t), sizeof(second), &second);
            positions.subData(sizeof(std::uint32_t), sizeof(first), &first);
        } else {
            positions.subData(sizeof(std::uint32_t), sizeof(first), &first);
            positions.subData(2 * sizeof(std::uint32_t), sizeof(second), &second);
        }
        device_->finish();
        std::vector<std::uint32_t> readback(4);
        positions.getSubData(0, readback.size() * sizeof(std::uint32_t), readback.data());
        EXPECT_EQ(readback, (std::vector<std::uint32_t>{0x11111111, first, second, 0x11111111}));
        snapshot.getSubData(0, readback.size() * sizeof(std::uint32_t), readback.data());
        EXPECT_EQ(readback, std::vector<std::uint32_t>(4, 0x11111111));
    }
}

// One logical flush of many disjoint runs into an encoded buffer is one staged
// patch into the same backing, on both the pending-batch and the static-scan
// (saturated) paths.
TEST_F(PositionUploadTest, PositionFlushStagesOnePatchIntoAnEncodedBuffer) {
    using namespace IRRender;
    using namespace IRComponents;
    using namespace IRMath;
    constexpr std::uint8_t kGpuFill = 0x11;
    for (const bool saturate : {false, true}) {
        SCOPED_TRACE(saturate);
        const std::size_t slotCount = saturate ? kSaturatingSlots : 256;
        const std::size_t bytes = slotCount * sizeof(VoxelGpuPosition);
        C_VoxelPool pool(ivec3(static_cast<int>(slotCount), 1, 1));
        pool.allocateVoxels(slotCount);
        for (std::size_t i = 0; i < slotCount; ++i) {
            pool.getPositionGlobals()[i].pos_ = vec3(static_cast<float>(i + 1));
            // The static scan splits at GPU-owned slots; the pending batch
            // splits at unqueued ones.
            pool.setTransformIndexForRange(
                i,
                1,
                (saturate && i % 2 == 1) ? 0u : kVoxelTransformStatic
            );
        }
        pool.clearPendingPositionRanges();
        if (saturate) {
            saturatePositionQueue(pool);
        } else {
            for (std::size_t i = 0; i < slotCount; i += 2) {
                pool.queuePositionRange(i, 1);
            }
            ASSERT_EQ(pool.getPendingPositionRanges().size(), slotCount / 2);
        }
        const std::vector<VoxelGpuPosition> seeded(slotCount, {vec3(-99.0f), 0.0f});
        Buffer positions(seeded.data(), bytes, BUFFER_STORAGE_DYNAMIC);
        device_->fillBuffer(&positions, bytes, kGpuFill);

        std::vector<BufferUploadRange> scratch;
        const std::size_t retiredBefore = deferredMetalBufferReleaseCount();
        const BufferWriteStats before = metalBufferWriteStats();
        void *const backing = positions.getNativeBuffer();
        IRSystem::flushPendingPositionRanges(pool, &positions, scratch);
        EXPECT_EQ(deferredMetalBufferReleaseCount(), retiredBefore);
        EXPECT_EQ(positions.getNativeBuffer(), backing);
        EXPECT_EQ(metalBufferWriteStats().stagedPatches_ - before.stagedPatches_, 1u);
        EXPECT_EQ(metalBufferWriteStats().stagedBytes_ - before.stagedBytes_, bytes / 2);
        device_->finish();

        std::vector<VoxelGpuPosition> result(slotCount);
        positions.getSubData(0, bytes, result.data());
        VoxelGpuPosition gpuFilled;
        std::memset(&gpuFilled, kGpuFill, sizeof(gpuFilled));
        for (std::size_t i = 0; i < slotCount; ++i) {
            if (i % 2 == 0) {
                EXPECT_EQ(result[i].pos_, pool.getPositionGlobals()[i].pos_) << "slot " << i;
            } else {
                EXPECT_EQ(std::memcmp(&result[i], &gpuFilled, sizeof(gpuFilled)), 0)
                    << "slot " << i;
            }
        }
    }
}

TEST_F(PositionUploadTest, EncodedSparseBatchPreservesGapsAndSnapshot) {
    using namespace IRRender;
    for (const bool coversWholeBuffer : {false, true}) {
        SCOPED_TRACE(coversWholeBuffer);
        const std::vector<std::uint32_t> seed(8, 0u);
        constexpr std::size_t bytes = 8 * sizeof(std::uint32_t);
        Buffer buffer(seed.data(), bytes, BUFFER_STORAGE_DYNAMIC);
        Buffer snapshot(seed.data(), bytes, BUFFER_STORAGE_DYNAMIC);
        device_->fillBuffer(&buffer, bytes, 0x11);
        auto *blit = metalCommandBuffer()->blitCommandEncoder();
        blit->copyFromBuffer(
            static_cast<MTL::Buffer *>(buffer.getNativeBuffer()),
            0,
            static_cast<MTL::Buffer *>(snapshot.getNativeBuffer()),
            0,
            bytes
        );
        blit->endEncoding();

        const std::array<std::uint32_t, 4> head{1u, 2u, 3u, 4u};
        const std::array<std::uint32_t, 4> tail{5u, 6u, 7u, 8u};
        std::vector<BufferUploadRange> ranges;
        std::vector<std::uint32_t> expected(8, 0x11111111u);
        if (coversWholeBuffer) {
            ranges = {{0, sizeof(head), head.data()}, {sizeof(head), sizeof(tail), tail.data()}};
            std::copy(head.begin(), head.end(), expected.begin());
            std::copy(tail.begin(), tail.end(), expected.begin() + 4);
        } else {
            ranges = {
                {1 * sizeof(std::uint32_t), sizeof(std::uint32_t), &head[0]},
                {3 * sizeof(std::uint32_t), 2 * sizeof(std::uint32_t), &tail[0]},
            };
            expected[1] = head[0];
            expected[3] = tail[0];
            expected[4] = tail[1];
        }
        const std::size_t retiredBefore = deferredMetalBufferReleaseCount();
        buffer.subDataRanges(ranges);
        // Only a write covering every byte swaps the backing.
        EXPECT_EQ(deferredMetalBufferReleaseCount() - retiredBefore, coversWholeBuffer ? 1u : 0u);
        device_->finish();

        std::vector<std::uint32_t> readback(8);
        buffer.getSubData(0, bytes, readback.data());
        EXPECT_EQ(readback, expected);
        snapshot.getSubData(0, bytes, readback.data());
        EXPECT_EQ(readback, std::vector<std::uint32_t>(8, 0x11111111u));
    }
}

TEST_F(PositionUploadTest, UnalignedSparseBatchWaitsAndPatchesInPlace) {
    using namespace IRRender;
    std::vector<std::uint8_t> expected(16, 0x55);
    Buffer bytes(expected.data(), expected.size(), BUFFER_STORAGE_DYNAMIC);
    device_->fillBuffer(&bytes, 12, 0x11);
    const std::uint8_t first = 0x7F;
    const std::array<std::uint8_t, 2> second{0x21, 0x22};
    const std::array<BufferUploadRange, 2> ranges{
        BufferUploadRange{3, 1, &first},
        BufferUploadRange{9, second.size(), second.data()},
    };
    const std::uint64_t waitsBefore = metalBufferWriteStats().midFrameWaits_;
    bytes.subDataRanges(ranges);
    EXPECT_EQ(metalBufferWriteStats().midFrameWaits_ - waitsBefore, 1u);
    // The wait drains every deferred release; a backing swap would leave one.
    EXPECT_EQ(deferredMetalBufferReleaseCount(), 0u);
    device_->finish();
    std::vector<std::uint8_t> result(expected.size());
    bytes.getSubData(0, result.size(), result.data());
    std::fill(expected.begin(), expected.begin() + 12, 0x11);
    expected[3] = first;
    expected[9] = second[0];
    expected[10] = second[1];
    EXPECT_EQ(result, expected);
}

TEST_F(PositionUploadTest, OffsetFillLeavesTheBytesOutsideItsRangeUntouched) {
    using namespace IRRender;
    std::vector<std::uint8_t> expected(16, 0x55);
    Buffer bytes(expected.data(), expected.size(), BUFFER_STORAGE_DYNAMIC);
    device_->fillBuffer(&bytes, 4, 8, 0xFF);
    device_->fillBuffer(&bytes, 12, 2, 0x00);
    device_->finish();
    std::vector<std::uint8_t> result(expected.size());
    bytes.getSubData(0, result.size(), result.data());
    std::fill(expected.begin() + 4, expected.begin() + 12, 0xFF);
    std::fill(expected.begin() + 12, expected.begin() + 14, 0x00);
    EXPECT_EQ(result, expected);
}

TEST_F(PositionUploadTest, UnalignedPartialUploadPreservesPendingGpuBytes) {
    using namespace IRRender;
    for (const std::size_t byteCount : {8u, 9u}) {
        std::vector<std::uint8_t> seed(byteCount, 0x55);
        Buffer bytes(seed.data(), seed.size(), BUFFER_STORAGE_DYNAMIC);
        device_->fillBuffer(&bytes, 8, 0x11);
        const std::uint8_t patch = 0x7F;
        bytes.subData(3, 1, &patch);
        device_->finish();
        std::vector<std::uint8_t> result(byteCount);
        bytes.getSubData(0, result.size(), result.data());
        std::fill(seed.begin(), seed.begin() + 8, 0x11);
        seed[3] = patch;
        EXPECT_EQ(result, seed);
    }
}

#endif

} // namespace

#endif // IR_GRAPHICS_OPENGL || IR_GRAPHICS_METAL
