// Chunk streaming smoke test — exercises the ChunkVoxelDiskPersistence +
// ChunkResidencyManager round-trip against a real voxel pool allocation.
// Run with --auto-screenshot <N> for fleet-standard screenshot capture.

#include <irreden/ir_engine.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_video.hpp>
#include <irreden/ir_window.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/ir_constants.hpp>
#include <irreden/ir_profile.hpp>
#include <irreden/render/camera.hpp>

#include <irreden/world/chunk_persistence.hpp>
#include <irreden/world/chunk_residency.hpp>
#include <irreden/world/chunk_coord.hpp>

// COMPONENTS
#include <irreden/entity/components/component_local_transform.hpp>
#include <irreden/voxel/components/component_voxel_set.hpp>
#include <irreden/voxel/voxel_pool_api.hpp>

// SYSTEMS
#include <irreden/render/pipeline_suite_present.hpp>
#include <irreden/render/pipeline_suite_voxel_update.hpp>
#include <irreden/render/systems/system_voxel_to_trixel.hpp>
#include <irreden/render/systems/system_shapes_to_trixel.hpp>
#include <irreden/render/camera_controls.hpp>
#include <irreden/render/systems/system_render_velocity_2d_iso.hpp>

// COMMAND SUITES
#include <irreden/common/command_suite_capture.hpp>

#include <cstdint>
#include <list>
#include <stdexcept>

namespace {

constexpr IRVideo::AutoScreenshotShot kShots[] = {
    {2.0f, vec2(0, 0), 0.0f, "zoom2_chunk_cube"},
    {4.0f, vec2(0, 0), 0.0f, "zoom4_chunk_cube"},
};

int g_autoWarmupFrames = 0;
int g_smokeFailCount = 0;

} // namespace

void initSystems();
void initCommands();
void initEntities();
void runChunkSmokeTest();
void runVoxelPoolCompatSmokeTest();

int main(int argc, char **argv) {
    IR_LOG_INFO("Starting creation: chunk_streaming_smoke");
    IREngine::init(argc, argv);
    g_autoWarmupFrames = IREngine::args().autoScreenshotWarmupFrames();
    initSystems();
    initCommands();
    // Run smoke test before initEntities so the 32768-voxel allocation is
    // returned to the pool before the visual cube claims its own slice.
    runChunkSmokeTest();
    runVoxelPoolCompatSmokeTest();
    initEntities();
    IREngine::gameLoop();
    return g_smokeFailCount > 0 ? 1 : 0;
}

void initSystems() {
    IRSystem::registerPipeline(IRTime::Events::UPDATE, IRPrefab::Pipeline::voxelUpdate());
    std::list<IRSystem::SystemId> renderPipeline = IRPrefab::Camera::standardControlSystems();
    renderPipeline.insert(
        renderPipeline.end(),
        {
            IRSystem::createSystem<IRSystem::RENDERING_VELOCITY_2D_ISO>(),
            IRSystem::createSystem<IRSystem::VOXEL_TO_TRIXEL_STAGE_1>(),
            IRSystem::createSystem<IRSystem::SHAPES_TO_TRIXEL>(),
        }
    );
    renderPipeline.splice(renderPipeline.end(), IRPrefab::Pipeline::present());

    IRVideo::appendAutoScreenshotIfRequested(renderPipeline, g_autoWarmupFrames, kShots);

    IRSystem::registerPipeline(IRTime::Events::RENDER, renderPipeline);
}

void initCommands() {
    IRPrefab::Camera::registerStandardKeyboardCommands();
    IRCommand::registerCaptureCommands();
}

// Exercises ChunkVoxelDiskPersistence + ChunkResidencyManager against the real
// voxel pool. Two test cases:
//   1. Color round-trip: write → evict (saves) → reload → verify colors.
//   2. Clean (never-dirtied) chunk must not produce a file on evict.
void runChunkSmokeTest() {
    constexpr unsigned int kVolumeSize =
        IRConstants::kChunkSize.x * IRConstants::kChunkSize.y * IRConstants::kChunkSize.z;
    const std::string saveRoot = "save_files/chunk_smoke";

    IRWorld::ChunkVoxelDiskPersistence persistence(saveRoot);

    IRWorld::ChunkResidencyManager::Config cfg{};
    cfg.voxelsPerChunk_ = kVolumeSize;
    cfg.poolAllocator_ = [](unsigned int size) -> IRRender::VoxelPoolAllocation {
        return IRPrefab::VoxelPool::allocate(size, "main");
    };
    cfg.poolDeallocator_ = [](const IRRender::VoxelPoolAllocation &alloc) {
        IRPrefab::VoxelPool::deallocate(alloc.startIndex_, alloc.voxels_.size(), "main");
    };
    cfg.persistence_ = &persistence;

    IRWorld::ChunkResidencyManager mgr(std::move(cfg));

    // --- Test 1: color round-trip ---
    auto originKey = IRWorld::Chunk::pack(IRMath::ivec3{0, 0, 0});
    mgr.requestResident(originKey, IRWorld::RequestPriority::FORCED);

    auto *slot = mgr.slot(originKey);
    if (slot == nullptr) {
        IR_LOG_ERROR("[chunk_smoke] FAIL: slot null after requestResident");
        ++g_smokeFailCount;
    } else {
        // Write a distinctive color to every voxel in the allocated slice.
        constexpr IRMath::Color kTestColor{200, 150, 80, 255};
        for (std::size_t i = 0; i < kVolumeSize; ++i) {
            slot->poolAllocation_.voxels_[i].color_ = kTestColor;
        }
        mgr.markChunkDirty(originKey);
        mgr.requestEvict(originKey);

        if (!persistence.chunkExists(originKey)) {
            IR_LOG_ERROR("[chunk_smoke] FAIL: chunk file missing after dirty evict");
            ++g_smokeFailCount;
        } else {
            IR_LOG_INFO("[chunk_smoke] PASS: dirty chunk written to disk");
        }

        // Re-request and verify the colors survived the serialization round-trip.
        mgr.requestResident(originKey, IRWorld::RequestPriority::FORCED);
        slot = mgr.slot(originKey);
        if (slot == nullptr) {
            IR_LOG_ERROR("[chunk_smoke] FAIL: slot null after reload");
            ++g_smokeFailCount;
        } else {
            bool ok = true;
            for (std::size_t i = 0; i < kVolumeSize && ok; ++i) {
                const auto &c = slot->poolAllocation_.voxels_[i].color_;
                if (c.red_ != kTestColor.red_ || c.green_ != kTestColor.green_ ||
                    c.blue_ != kTestColor.blue_ || c.alpha_ != kTestColor.alpha_) {
                    IR_LOG_ERROR(
                        "[chunk_smoke] FAIL: color mismatch at voxel {}: "
                        "expected ({},{},{},{}) got ({},{},{},{})",
                        i,
                        kTestColor.red_,
                        kTestColor.green_,
                        kTestColor.blue_,
                        kTestColor.alpha_,
                        c.red_,
                        c.green_,
                        c.blue_,
                        c.alpha_
                    );
                    ++g_smokeFailCount;
                    ok = false;
                }
            }
            if (ok) {
                IR_LOG_INFO(
                    "[chunk_smoke] PASS: color round-trip verified for {} voxels",
                    kVolumeSize
                );
            }
        }
        mgr.requestEvict(originKey);
    }

    // --- Test 2: clean (non-dirty) chunk must not produce a file ---
    auto cleanKey = IRWorld::Chunk::pack(IRMath::ivec3{99, 99, 99});
    IR_ASSERT(
        !persistence.chunkExists(cleanKey),
        "Pre-condition: clean chunk coord should have no file"
    );
    mgr.requestResident(cleanKey, IRWorld::RequestPriority::FORCED);
    // Intentionally omit markChunkDirty — eviction must skip the save.
    mgr.requestEvict(cleanKey);
    if (persistence.chunkExists(cleanKey)) {
        IR_LOG_ERROR("[chunk_smoke] FAIL: clean (non-dirty) chunk was saved to disk");
        ++g_smokeFailCount;
    } else {
        IR_LOG_INFO("[chunk_smoke] PASS: clean chunk not written to disk");
    }

    if (g_smokeFailCount == 0) {
        IR_LOG_INFO("[chunk_smoke] All smoke tests PASSED");
    } else {
        IR_LOG_ERROR("[chunk_smoke] {} smoke test(s) FAILED", g_smokeFailCount);
    }
}

namespace {

void checkSmoke(bool ok, const char *what) {
    if (ok) {
        IR_LOG_INFO("[chunk_smoke] PASS: {}", what);
    } else {
        IR_LOG_ERROR("[chunk_smoke] FAIL: {}", what);
        ++g_smokeFailCount;
    }
}

IRComponents::C_VoxelPool *namedPool(const std::string &canvasName) {
    if (!IRRender::hasCanvas(canvasName)) {
        return nullptr;
    }
    auto poolOpt =
        IREntity::getComponentOptional<IRComponents::C_VoxelPool>(IRRender::getCanvas(canvasName));
    return poolOpt.has_value() ? poolOpt.value() : nullptr;
}

bool activeBit(const IRComponents::C_VoxelPool &pool, std::size_t index) {
    const std::uint32_t word = pool.getActiveMask()[index / IRComponents::kVoxelActiveMaskBits];
    return ((word >> (index % IRComponents::kVoxelActiveMaskBits)) & 1u) != 0;
}

std::size_t countActive(const IRComponents::C_VoxelPool &pool, std::size_t start, std::size_t n) {
    std::size_t active = 0;
    for (std::size_t i = start; i < start + n; ++i) {
        active += activeBit(pool, i) ? 1 : 0;
    }
    return active;
}

// The pool ops through one API surface, so the members and the free functions
// run the same checks.
struct PoolOps {
    IRRender::VoxelPoolAllocation (*allocate_)(unsigned int, std::string);
    void (*deallocate_)(size_t, size_t, std::string);
    void (*markRangeActive_)(size_t, size_t, std::string);
    void (*markRangeInactive_)(size_t, size_t, std::string);
    void (*markVoxelActive_)(size_t, bool, std::string);
    void (*resyncRangeFromColors_)(size_t, size_t, std::string);
};

void checkPoolOps(const PoolOps &ops, const std::string &canvasName, const char *surface) {
    constexpr unsigned int kSpan = 8;
    IR_LOG_INFO("[chunk_smoke] voxel-pool ops through {}", surface);
    auto *pool = namedPool(canvasName);
    if (pool == nullptr) {
        checkSmoke(false, "pool ops: canvas owns a pool");
        return;
    }

    IRRender::VoxelPoolAllocation alloc = ops.allocate_(kSpan, canvasName);
    checkSmoke(alloc.voxels_.size() == kSpan, "allocate returns the requested span");
    const std::size_t start = alloc.startIndex_;

    ops.markRangeActive_(start, kSpan, canvasName);
    checkSmoke(countActive(*pool, start, kSpan) == kSpan, "markRangeActive sets every bit");

    ops.markRangeInactive_(start, kSpan, canvasName);
    checkSmoke(countActive(*pool, start, kSpan) == 0, "markRangeInactive clears every bit");

    ops.markVoxelActive_(start + 3, true, canvasName);
    checkSmoke(
        activeBit(*pool, start + 3) && countActive(*pool, start, kSpan) == 1,
        "markVoxelActive sets one bit by pool index"
    );

    for (std::size_t i = 0; i < kSpan; ++i) {
        alloc.voxels_[i].color_ =
            IRMath::Color{10, 20, 30, i == 5 ? std::uint8_t{255} : std::uint8_t{0}};
    }
    ops.resyncRangeFromColors_(start, kSpan, canvasName);
    checkSmoke(
        activeBit(*pool, start + 5) && countActive(*pool, start, kSpan) == 1,
        "resyncRangeFromColors follows voxel alpha"
    );

    ops.deallocate_(start, kSpan, canvasName);
    checkSmoke(countActive(*pool, start, kSpan) == 0, "deallocate clears the span's bits");
    IRRender::VoxelPoolAllocation reused = ops.allocate_(kSpan, canvasName);
    checkSmoke(reused.startIndex_ == start, "deallocate returns the span for reuse");
    ops.deallocate_(reused.startIndex_, kSpan, canvasName);
}

template <typename Fn> bool throwsRuntimeError(Fn &&fn) {
    try {
        fn();
    } catch (const std::runtime_error &) {
        return true;
    }
    return false;
}

} // namespace

// The voxel-pool names kept through the module-layering deprecation window:
// the six `RenderManager` members, the six `IRRender::` functions forwarding
// to them, and the constructor and `createCanvas` building pool canvases in
// engine/world. Each must behave as the `IRPrefab::VoxelPool` function it
// forwards to, asserts included.
void runVoxelPoolCompatSmokeTest() {
    checkSmoke(namedPool("main") != nullptr, "the constructor's main canvas owns a pool");

    const std::string kCanvas = "chunk_smoke_pool";
    IRRender::createCanvas(kCanvas, IRMath::ivec3{4, 4, 4}, IRMath::ivec2{16, 16});
    checkSmoke(namedPool(kCanvas) != nullptr, "createCanvas builds a canvas that owns a pool");

    checkPoolOps(
        PoolOps{
            [](unsigned int size, std::string name) {
                return IRRender::getRenderManager().allocateVoxels(size, name);
            },
            [](size_t start, size_t size, std::string name) {
                IRRender::getRenderManager().deallocateVoxels(start, size, name);
            },
            [](size_t start, size_t count, std::string name) {
                IRRender::getRenderManager().markVoxelPoolRangeActive(start, count, name);
            },
            [](size_t start, size_t count, std::string name) {
                IRRender::getRenderManager().markVoxelPoolRangeInactive(start, count, name);
            },
            [](size_t index, bool active, std::string name) {
                IRRender::getRenderManager().markVoxelPoolVoxelActive(index, active, name);
            },
            [](size_t start, size_t count, std::string name) {
                IRRender::getRenderManager().resyncVoxelPoolRangeFromColors(start, count, name);
            },
        },
        kCanvas,
        "the RenderManager members"
    );

    // Taken by address so the census of qualified `IRRender::` pool calls,
    // which proves no first-party code still calls them, stays empty.
    checkPoolOps(
        PoolOps{
            &IRRender::allocateVoxels,
            &IRRender::deallocateVoxels,
            &IRRender::markVoxelPoolRangeActive,
            &IRRender::markVoxelPoolRangeInactive,
            &IRRender::markVoxelPoolVoxelActive,
            &IRRender::resyncVoxelPoolRangeFromColors,
        },
        kCanvas,
        "the IRRender functions"
    );

#ifndef IR_RELEASE
    const std::string kUnknown = "chunk_smoke_no_such_canvas";
    checkSmoke(
        throwsRuntimeError([&] { IRRender::getRenderManager().allocateVoxels(1, kUnknown); }),
        "allocate asserts on an unknown canvas"
    );
    checkSmoke(!IRRender::hasCanvas(kUnknown), "allocate does not insert an unknown canvas name");
    checkSmoke(
        throwsRuntimeError([] { IRRender::getRenderManager().allocateVoxels(1, "gui"); }),
        "allocate asserts on a canvas with no pool"
    );
#endif
}

void initEntities() {
    // Simple visual cube — confirms the render pipeline is healthy after
    // the smoke test completes.
    IREntity::createEntity(
        C_LocalTransform{IRMath::vec3{0.0f, 0.0f, 0.0f}},
        C_VoxelSetNew{IRMath::ivec3{5, 5, 5}, IRMath::Color{100, 200, 220, 255}, true}
    );
}
