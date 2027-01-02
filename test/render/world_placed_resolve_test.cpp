// The world-placed sun cast's storage: the scratch buffer and distance texture
// BAKE_SUN_SHADOW_MAP sizes to the main canvas. Frame setup (`beginTick`) owns
// every creation, replacement and seed; the per-canvas tick only consumes the
// pair. The fixture drives the registered system's own hooks on a real device
// and counts GPU resource creations separately in each phase.

#include <gtest/gtest.h>

// metal-cpp must precede the engine headers that open `IRRender`, whose `Buffer`
// it would otherwise name.
#include "common/headless_gpu.hpp"
#include "common/hidden_window.hpp"
#include "common/null_render_device.hpp"

#include <irreden/ir_entity.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/render/canvas_coverage.hpp>
#include <irreden/render/entity_canvas.hpp>
#include <irreden/render/lighting_canvas.hpp>
#include <irreden/render/systems/system_bake_sun_shadow_map.hpp>
#include <irreden/render/voxel_pool_config.hpp>

#if defined(IR_GRAPHICS_OPENGL)
#include <irreden/render/ir_gl_api.hpp>
#endif

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <vector>

namespace {

using namespace IRComponents;
using IRMath::ivec2;
using IRMath::ivec3;
using IRRender::Buffer;
using IRRender::ResourceId;
using IRRender::Texture2D;
using BakeSystem = IRSystem::System<IRSystem::BAKE_SUN_SHADOW_MAP>;

constexpr int kEmptyDistance = IRConstants::kTrixelDistanceMaxDistance;
// Scatter, blit and bake.
constexpr int kOneCasterCastDispatches = 3;
// Clear and main-canvas bake.
constexpr int kLegacyBakeDispatches = 2;

// Counts the dispatches of one phase on their way to the live device. Installed
// only around a bake hook, which issues no other device call than these.
class CountingDevice final : public IRTest::NullRenderDevice {
  public:
    explicit CountingDevice(IRRender::RenderDevice &live)
        : live_{live} {}

    void dispatchCompute(std::uint32_t x, std::uint32_t y, std::uint32_t z) override {
        ++dispatches_;
        live_.dispatchCompute(x, y, z);
    }
    void memoryBarrier(IRRender::BarrierType barrier) override {
        live_.memoryBarrier(barrier);
    }
    void fillBuffer(
        const Buffer *buffer, std::size_t offset, std::size_t size, std::uint8_t value
    ) override {
        live_.fillBuffer(buffer, offset, size, value);
    }
    void copyBufferSubData(
        const Buffer *source,
        std::ptrdiff_t sourceOffset,
        const Buffer *destination,
        std::ptrdiff_t destinationOffset,
        std::size_t size
    ) override {
        live_.copyBufferSubData(source, sourceOffset, destination, destinationOffset, size);
    }
    std::uint64_t submissionSerial() const override {
        return live_.submissionSerial();
    }
    std::uint64_t completedSubmissionSerial() override {
        return live_.completedSubmissionSerial();
    }

    int dispatches_ = 0;

  private:
    IRRender::RenderDevice &live_;
};

struct PhaseActivity {
    int created_ = 0;
    int destroyed_ = 0;
    int dispatches_ = 0;
};

struct FrameActivity {
    PhaseActivity setup_;
    PhaseActivity tick_;
};

struct ResolvePair {
    ResourceId scratch_ = 0;
    ResourceId depth_ = 0;

    bool operator==(const ResolvePair &) const = default;
};

// The main canvas needs a render manager, which needs the engine's window.
// Members are declared in the order `World` declares them.
struct RenderHost {
    explicit RenderHost(ivec2 gameResolution)
        : renderer_{gameResolution} {}

    IREntity::EntityManager entities_;
    IRSystem::SystemManager systems_;
    IRRender::RenderingResourceManager resources_;
    IRRender::RenderManager renderer_;
};

class WorldPlacedResolveTest : public testing::Test {
  protected:
    static constexpr ivec2 kGameResolution{64, 64};
    static constexpr int kPoolEdge = 8;
    static constexpr int kCasterCanvasEdge = 32;

    void SetUp() override {
        if (!window_.open(IRWindow::WindowMode::OFFSCREEN)) {
            GTEST_SKIP() << "no graphics context on this host";
        }
        previousDirectory_ = std::filesystem::current_path();
        std::filesystem::current_path(IR_LUA_HOST_FIXTURE_DIR);
        previousPoolEdge_ = IRRender::VoxelPoolConfig::getEdge();
        IRRender::VoxelPoolConfig::setSize(kPoolEdge);
        host_ = std::make_unique<RenderHost>(kGameResolution);
        // Metal drops a dispatch issued with no command buffer open. Each frame's
        // finish leaves one open for the next.
        IRRender::device()->prepareFrameCommands();

        createNeighbourResources();
        bake_ = IRSystem::getSystemParams<BakeSystem>(
            IRSystem::createSystem<IRSystem::BAKE_SUN_SHADOW_MAP>()
        );
        bake_->voxelFaceCoverage_ = false;
        IRRender::setSunShadowsEnabled(true);

        main_ = IRRender::getCanvas("main");
        IRPrefab::Lighting::attachToCanvas(main_);
        IREntity::getComponent<C_TriangleCanvasTextures>(main_).clearDistances();
        createCaster();
    }

    void TearDown() override {
        host_.reset();
        if (previousDirectory_.empty()) {
            return;
        }
        IRRender::VoxelPoolConfig::setSize(previousPoolEdge_);
        std::filesystem::current_path(previousDirectory_);
    }

    // What the stages registered before and after the bake own in a pipeline.
    static void createNeighbourResources() {
        const auto uniform = [](const char *name, std::size_t bytes, std::uint32_t slot) {
            IRRender::createNamedResource<Buffer>(
                name,
                nullptr,
                bytes,
                IRRender::BUFFER_STORAGE_DYNAMIC,
                IRRender::BufferTarget::UNIFORM,
                slot
            );
        };
        uniform(
            "SingleVoxelFrameData",
            sizeof(IRRender::FrameDataVoxelToCanvas),
            IRRender::kBufferIndex_FrameDataVoxelToCanvas
        );
        uniform(
            "ComputeSunShadowFrameData",
            sizeof(IRRender::FrameDataSun),
            IRRender::kBufferIndex_FrameDataSun
        );
        uniform(
            "RevoxelizeDetachedParamsBuffer",
            sizeof(IRSystem::DetachedShadowFrame),
            IRRender::kBufferIndex_RevoxelizeDetachedParams
        );
        IRRender::createNamedResource<Texture2D>(
            "FogCullVisiblePlaceholder",
            IRRender::TextureKind::TEXTURE_2D,
            1,
            1,
            IRRender::TextureFormat::RG32UI,
            IRRender::TextureWrap::CLAMP_TO_EDGE,
            IRRender::TextureFilter::NEAREST
        );
    }

    // One surface texel at the centre of a world-placed canvas at the origin,
    // which projects to the middle of the main canvas.
    void createCaster() {
        caster_ = IREntity::createEntity(
            IRPrefab::EntityCanvas::createWithVoxelPool(
                "caster",
                ivec2(kCasterCanvasEdge),
                ivec3(kPoolEdge)
            )
        );
        const IREntity::EntityId canvas = casterCanvas().canvasEntity_;
        auto &rotation = IREntity::getComponent<C_CanvasLocalRotation>(canvas);
        rotation = C_CanvasLocalRotation{IRMath::vec4(0.0f, 0.0f, 0.0f, 1.0f)};
        rotation.reVoxelize_ = true;
        rotation.worldPlaced_ = true;
        auto &textures = IREntity::getComponent<C_TriangleCanvasTextures>(canvas);
        textures.renderedSubdivisions_ = 1;
        textures.clearDistances();
        textures.setTrixel(ivec2(kCasterCanvasEdge / 2), IRMath::IRColors::kWhite, 0);
    }

    C_EntityCanvas &casterCanvas() {
        return IREntity::getComponent<C_EntityCanvas>(caster_);
    }

    ivec2 mainSize() const {
        return IREntity::getComponent<C_TriangleCanvasTextures>(main_).size_;
    }

    // The path a denser subdivision takes: the backing of every main-canvas
    // texture grows together, before the bake's frame setup.
    void growMainCanvas() {
        const ivec2 before = mainSize();
        IRRender::setVoxelRenderSubdivisions(2 * IRRender::getVoxelRenderSubdivisions());
        ASSERT_TRUE(IRPrefab::CanvasCoverage::syncMainBacking());
        ASSERT_NE(mainSize(), before);
        IREntity::getComponent<C_TriangleCanvasTextures>(main_).clearDistances();
    }

    // Ids leave the pool first in, first out, and the pool is far larger than
    // anything a case creates, so no id returns: the distance between two
    // probes counts every creation between them, replaced resources included.
    ResourceId probeResourceId() {
        const ResourceId id =
            IRRender::createResource<Buffer>(nullptr, 4, IRRender::BUFFER_STORAGE_DYNAMIC).first;
        IRRender::destroyResource<Buffer>(id);
        return id;
    }

    template <typename Phase> PhaseActivity measure(Phase &&phase) {
        IRRender::RenderDevice *live = IRRender::device();
        CountingDevice counting{*live};
        const int liveBefore = host_->resources_.liveResourceCount();
        const ResourceId before = probeResourceId();
        IRRender::setDevice(&counting);
        phase();
        IRRender::setDevice(live);
        const ResourceId after = probeResourceId();

        PhaseActivity activity;
        activity.created_ = static_cast<int>(after - before) - 1;
        activity.destroyed_ =
            activity.created_ - (host_->resources_.liveResourceCount() - liveBefore);
        activity.dispatches_ = counting.dispatches_;
        return activity;
    }

    void tickMatchingCanvases() {
        for (auto *node : IREntity::queryArchetypeNodesSimple(
                 IREntity::getArchetype<
                     C_TriangleCanvasTextures,
                     C_CanvasSunShadow,
                     C_TrixelCanvasRenderBehavior>()
             )) {
            auto &textures = IREntity::getComponentData<C_TriangleCanvasTextures>(node);
            auto &shadows = IREntity::getComponentData<C_CanvasSunShadow>(node);
            auto &behaviors = IREntity::getComponentData<C_TrixelCanvasRenderBehavior>(node);
            for (int i = 0; i < node->length_; ++i) {
                bake_->tick(node->entities_[i], textures[i], shadows[i], behaviors[i]);
            }
        }
    }

    // Ends in a finish, not a present: the process-wide OpenGL device keeps its
    // frame fences' queries, which die with this test's context.
    template <typename BetweenPhases> FrameActivity runFrame(BetweenPhases &&betweenPhases) {
        FrameActivity activity;
        activity.setup_ = measure([&] { bake_->beginTick(); });
        betweenPhases();
        activity.tick_ = measure([&] { tickMatchingCanvases(); });
        bake_->endTick();
        IRRender::device()->finish();
        return activity;
    }

    FrameActivity runFrame() {
        return runFrame([] {});
    }

    ResolvePair pair() const {
        return {bake_->worldPlacedScratchId_, bake_->worldPlacedResolveDepth_.first};
    }

    // Destroying an id that is not live is rejected and leaves the pool as it was.
    template <typename T> bool isRetired(ResourceId id) {
        const std::size_t freeIds = host_->resources_.freeIdCount();
        IRRender::destroyResource<T>(id);
        return host_->resources_.freeIdCount() == freeIds;
    }

    static std::size_t bufferBytes(const Buffer &buffer) {
#if defined(IR_GRAPHICS_OPENGL)
        GLint bytes = 0;
        ENG_API->glGetNamedBufferParameteriv(buffer.getHandle(), GL_BUFFER_SIZE, &bytes);
        return static_cast<std::size_t>(bytes);
#else
        return static_cast<MTL::Buffer *>(buffer.getNativeBuffer())->length();
#endif
    }

    void expectPairMatchesMainCanvas() {
        const ivec2 size = mainSize();
        ASSERT_NE(bake_->worldPlacedScratch_, nullptr);
        ASSERT_NE(bake_->worldPlacedResolveDepth_.second, nullptr);
        EXPECT_EQ(
            bufferBytes(*bake_->worldPlacedScratch_),
            static_cast<std::size_t>(size.x) * static_cast<std::size_t>(size.y) *
                sizeof(std::int32_t)
        );
        EXPECT_EQ(bake_->worldPlacedResolveDepth_.second->getSize(), IRMath::uvec2(size));
    }

    std::ptrdiff_t occupiedScratchSlots() {
        const ivec2 size = mainSize();
        std::vector<std::int32_t> slots(
            static_cast<std::size_t>(size.x) * static_cast<std::size_t>(size.y)
        );
        IRRender::device()->finish();
        bake_->worldPlacedScratch_
            ->getSubData(0, slots.size() * sizeof(std::int32_t), slots.data());
        return static_cast<std::ptrdiff_t>(slots.size()) -
               std::count(slots.begin(), slots.end(), kEmptyDistance);
    }

    // The caster's one texel resolves to a diamond of two; every other texel was
    // rewritten empty, and the scratch is empty again for the next frame.
    void expectCasterConsumed(const FrameActivity &frame) {
        EXPECT_EQ(frame.tick_.dispatches_, kLegacyBakeDispatches + kOneCasterCastDispatches);
        ASSERT_NE(bake_->worldPlacedScratch_, nullptr);
        EXPECT_EQ(occupiedScratchSlots(), 0);
        std::vector<int> distances;
        IRComponents::detail::readCanvasDistances(
            bake_->worldPlacedResolveDepth_.second,
            mainSize(),
            distances
        );
        EXPECT_EQ(
            static_cast<std::ptrdiff_t>(distances.size()) -
                std::count(distances.begin(), distances.end(), kEmptyDistance),
            2
        );
    }

    void expectNoGrowth(const FrameActivity &frame) {
        EXPECT_EQ(frame.setup_.created_, 0);
        EXPECT_EQ(frame.setup_.destroyed_, 0);
        EXPECT_EQ(frame.tick_.created_, 0);
        EXPECT_EQ(frame.tick_.destroyed_, 0);
    }

    IRTest::HiddenWindow window_;
    std::unique_ptr<RenderHost> host_;
    BakeSystem *bake_ = nullptr;
    IREntity::EntityId main_ = IREntity::kNullEntity;
    IREntity::EntityId caster_ = IREntity::kNullEntity;
    std::filesystem::path previousDirectory_;
    int previousPoolEdge_ = 0;
};

TEST_F(WorldPlacedResolveTest, FrameSetupOwnsGrowthAndTheCanvasTickOnlyConsumes) {
    const FrameActivity first = runFrame();
    EXPECT_EQ(first.setup_.created_, 2);
    EXPECT_EQ(first.setup_.destroyed_, 0);
    EXPECT_EQ(first.setup_.dispatches_, 1) << "one seed";
    EXPECT_EQ(first.tick_.created_, 0);
    expectPairMatchesMainCanvas();
    expectCasterConsumed(first);
    const ResolvePair original = pair();

    const FrameActivity repeat = runFrame();
    EXPECT_EQ(repeat.setup_.dispatches_, 0) << "an unchanged pair is not seeded again";
    expectNoGrowth(repeat);
    EXPECT_EQ(pair(), original);
    expectCasterConsumed(repeat);

    ASSERT_NO_FATAL_FAILURE(growMainCanvas());
    const FrameActivity resized = runFrame();
    EXPECT_EQ(resized.setup_.created_, 2);
    EXPECT_EQ(resized.setup_.destroyed_, 2);
    EXPECT_EQ(resized.setup_.dispatches_, 1) << "one seed";
    EXPECT_EQ(resized.tick_.created_, 0);
    EXPECT_EQ(resized.tick_.destroyed_, 0);
    expectPairMatchesMainCanvas();
    expectCasterConsumed(resized);
    EXPECT_NE(pair().scratch_, original.scratch_);
    EXPECT_NE(pair().depth_, original.depth_);
}

TEST_F(WorldPlacedResolveTest, ReplacedPairIsRetiredAndItsSuccessorSeededBeforeTheCanvasTick) {
    runFrame();
    const ResolvePair original = pair();
    ASSERT_NO_FATAL_FAILURE(growMainCanvas());

    const FrameActivity resized = runFrame([&] {
        EXPECT_TRUE(isRetired<Buffer>(original.scratch_));
        EXPECT_TRUE(isRetired<Texture2D>(original.depth_));
        expectPairMatchesMainCanvas();
        EXPECT_EQ(occupiedScratchSlots(), 0);
    });

    expectCasterConsumed(resized);
}

// A frame that casts nothing neither creates the pair nor drops one it already
// has, and the next casting frame consumes a pair of the current size.
class WorldPlacedResolveAdmissionTest : public WorldPlacedResolveTest {
  protected:
    template <typename Disable, typename Enable>
    void expectInactiveUntilEnabled(Disable &&disable, Enable &&enable) {
        disable();
        expectNoGrowth(runFrame());
        EXPECT_EQ(bake_->worldPlacedScratch_, nullptr);

        enable();
        EXPECT_EQ(runFrame().setup_.created_, 2);
        const ResolvePair retained = pair();

        disable();
        expectNoGrowth(runFrame());
        EXPECT_EQ(pair(), retained);
        enable();
        const FrameActivity reused = runFrame();
        expectNoGrowth(reused);
        EXPECT_EQ(pair(), retained);
        expectCasterConsumed(reused);

        disable();
        ASSERT_NO_FATAL_FAILURE(growMainCanvas());
        expectNoGrowth(runFrame());
        EXPECT_EQ(pair(), retained);
        enable();
        const FrameActivity resized = runFrame();
        EXPECT_EQ(resized.setup_.created_, 2);
        EXPECT_EQ(resized.setup_.destroyed_, 2);
        EXPECT_EQ(resized.tick_.created_, 0);
        expectPairMatchesMainCanvas();
        expectCasterConsumed(resized);
    }
};

TEST_F(WorldPlacedResolveAdmissionTest, NoEligibleCaster) {
    expectInactiveUntilEnabled(
        [&] { casterCanvas().visible_ = false; },
        [&] { casterCanvas().visible_ = true; }
    );
}

TEST_F(WorldPlacedResolveAdmissionTest, ShadowsOff) {
    expectInactiveUntilEnabled(
        [] { IRRender::setSunShadowsEnabled(false); },
        [] { IRRender::setSunShadowsEnabled(true); }
    );
}

TEST_F(WorldPlacedResolveAdmissionTest, FiniteCoverage) {
    expectInactiveUntilEnabled(
        [&] { bake_->voxelFaceCoverage_ = true; },
        [&] { bake_->voxelFaceCoverage_ = false; }
    );
}

TEST_F(WorldPlacedResolveAdmissionTest, MainCanvasWithoutRotation) {
    expectInactiveUntilEnabled(
        [&] { IREntity::removeComponent<C_CanvasLocalRotation>(main_); },
        [&] { IREntity::setComponent(main_, C_CanvasLocalRotation{}); }
    );
}

TEST_F(WorldPlacedResolveAdmissionTest, MainCanvasOutsideTheBakeQuery) {
    expectInactiveUntilEnabled(
        [&] {
            IREntity::getComponent<C_CanvasSunShadow>(main_).onDestroy();
            IREntity::removeComponent<C_CanvasSunShadow>(main_);
        },
        [&] { IREntity::setComponent(main_, C_CanvasSunShadow{mainSize()}); }
    );
}

TEST_F(WorldPlacedResolveAdmissionTest, MainCanvasFixedToTheScreen) {
    const auto followCamera = [&](bool follow) {
        IREntity::getComponent<C_TrixelCanvasRenderBehavior>(main_).useCameraPositionIso_ = follow;
    };
    expectInactiveUntilEnabled([&] { followCamera(false); }, [&] { followCamera(true); });
}

} // namespace
