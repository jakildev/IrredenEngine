// Ownership and lifetime of the heap block behind `C_VoxelSetNew`'s staging and
// GRID-rotation data. The accessors return an empty span both for a set without
// a block and for one whose block was only emptied, so the lifetime cases read
// `ownsColdBlock()`.
//
// Headless: `C_VoxelPool` lives on a bare canvas entity and each set targets it
// explicitly, so no RenderManager is needed.

#include <gtest/gtest.h>

#include <irreden/ir_entity.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/voxel/components/component_voxel_pool.hpp>
#include <irreden/voxel/components/component_voxel_set.hpp>
#include <irreden/voxel/systems/system_rebuild_grid_voxels.hpp>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

using IRComponents::C_RotationMode;
using IRComponents::C_Voxel;
using IRComponents::C_VoxelPool;
using IRComponents::C_VoxelSetNew;
using IRComponents::C_WorldTransform;
using IRComponents::EntityAnchor;
using IRMath::Color;
using IRMath::ivec3;
using IRMath::vec3;
using Rebuild = IRSystem::System<IRSystem::REBUILD_GRID_VOXELS>;

static_assert(std::is_nothrow_move_constructible_v<C_VoxelSetNew>);
static_assert(std::is_nothrow_move_assignable_v<C_VoxelSetNew>);

const ivec3 kSize{2, 3, 4};
constexpr int kVoxels = 24;
const ivec3 kOrigin{-5, 6, 7};
const Color kAuthored{200, 100, 50, 255};
const Color kEdited{11, 22, 33, 255};

std::vector<C_Voxel> authoredVoxels() {
    return std::vector<C_Voxel>(kVoxels, C_Voxel{kAuthored});
}

C_VoxelSetNew stagedSet() {
    return C_VoxelSetNew{
        C_VoxelSetNew::StagedInit{},
        kSize,
        kOrigin,
        authoredVoxels(),
        IREntity::kNullEntity
    };
}

std::uint32_t packed(const C_Voxel &voxel) {
    return voxel.color_.toPackedRGBA();
}

class VoxelSetColdBlock : public testing::Test {
  protected:
    static IREntity::EntityId makeCanvas(int slots) {
        return IREntity::createEntity(C_VoxelPool{ivec3(slots, 1, 1)});
    }

    static C_VoxelSetNew &setOf(IREntity::EntityId entity) {
        return IREntity::getComponent<C_VoxelSetNew>(entity);
    }

    void rebuildAtYaw(C_VoxelSetNew &set, float radians) {
        C_WorldTransform transform;
        transform.rotation_ = IRMath::quatAxisAngle(vec3(0.0f, 0.0f, 1.0f), radians);
        m_rebuild.tick(set, transform, C_RotationMode{});
    }

    IREntity::EntityManager m_entities;
    Rebuild m_rebuild;
};

using ConstSet = const C_VoxelSetNew &;
using ConstPositions = std::span<const IRRender::VoxelGpuPosition>;
static_assert(std::is_same_v<decltype(std::declval<ConstSet>().positions()), ConstPositions>);
static_assert(std::is_same_v<decltype(std::declval<ConstSet>().globalPositions()), ConstPositions>);
static_assert(
    std::is_same_v<decltype(std::declval<ConstSet>().positionOffsets()), std::span<const vec3>>
);
static_assert(
    std::is_same_v<decltype(std::declval<ConstSet>().voxels()), std::span<const C_Voxel>>
);

void expectEmptyViews(const C_VoxelSetNew &set) {
    EXPECT_TRUE(set.positions().empty());
    EXPECT_TRUE(set.positionOffsets().empty());
    EXPECT_TRUE(set.globalPositions().empty());
    EXPECT_TRUE(set.voxels().empty());
}

TEST_F(VoxelSetColdBlock, ResidentCopiesAliasSlotsAndPoolCopiesOwnTheirArrays) {
    expectEmptyViews(C_VoxelSetNew{});
    auto set = stagedSet();
    expectEmptyViews(set);
    const auto canvas = makeCanvas(128);
    auto &pool = IREntity::getComponent<C_VoxelPool>(canvas);
    pool.allocateVoxels(5);
    ASSERT_TRUE(set.attachToCanvas(canvas));
    C_VoxelSetNew copy = set;
    C_VoxelSetNew moved = std::move(copy);
    EXPECT_FALSE(moved.ownsColdBlock());
    moved.positions()[2].pos_ = vec3(11);
    moved.positionOffsets()[2] = vec3(12);
    moved.globalPositions()[2].pos_ = vec3(13);
    moved.voxels()[2].color_ = kEdited;
    EXPECT_EQ(pool.getPositions()[7].pos_, vec3(11));
    EXPECT_EQ(pool.getPositionOffsets()[7], vec3(12));
    EXPECT_EQ(pool.getPositionGlobals()[7].pos_, vec3(13));
    EXPECT_EQ(packed(pool.getColors()[7]), kEdited.toPackedRGBA());
    EXPECT_EQ(set.voxels().data(), moved.voxels().data());

    C_VoxelPool independent = pool;
    const auto &view = independent.arrayView();
    EXPECT_EQ(view.positions_.data(), independent.getPositions().data());
    EXPECT_EQ(view.positionOffsets_.data(), independent.getPositionOffsets().data());
    EXPECT_EQ(view.positionGlobals_.data(), independent.getPositionGlobals().data());
    EXPECT_EQ(view.voxels_.data(), independent.getColors().data());
    EXPECT_NE(view.voxels_.data(), pool.getColors().data());

    set.captureRotationSource(set.voxels());
    C_VoxelSetNew rotated = set;
    EXPECT_NE(rotated.rotationSourceVoxels().data(), set.rotationSourceVoxels().data());
    EXPECT_EQ(rotated.voxels().data(), moved.voxels().data());
    rotated.clearRotationSource();
    EXPECT_FALSE(rotated.ownsColdBlock());
    EXPECT_EQ(rotated.voxels().data(), moved.voxels().data());
    set.detachToStaged();
    expectEmptyViews(set);
    ASSERT_TRUE(set.attachToCanvas(canvas));
    EXPECT_EQ(set.voxels().data(), pool.getColors().data() + 5 + kVoxels);
    EXPECT_EQ(packed(set.voxels()[2]), kEdited.toPackedRGBA());
}

TEST_F(VoxelSetColdBlock, CopiesOfAStagedSetKeepTheirOwnRecords) {
    C_VoxelSetNew source = stagedSet();
    const C_VoxelSetNew constructed{source};
    C_VoxelSetNew assigned;
    assigned = source;

    source.pendingVoxels()[3].color_ = kEdited;

    ASSERT_EQ(packed(source.pendingVoxels()[3]), kEdited.toPackedRGBA());
    for (const C_VoxelSetNew &copy : {std::cref(constructed), std::cref(assigned)}) {
        ASSERT_EQ(copy.pendingVoxels().size(), static_cast<std::size_t>(kVoxels));
        EXPECT_EQ(packed(copy.pendingVoxels()[3]), kAuthored.toPackedRGBA());
        EXPECT_EQ(copy.pendingBoundsMin(), kOrigin);
    }
}

TEST_F(VoxelSetColdBlock, CopiesOfARotatedSetKeepTheirOwnSnapshot) {
    C_VoxelSetNew source;
    source.captureRotationSource(authoredVoxels());
    const C_VoxelSetNew constructed{source};
    C_VoxelSetNew assigned;
    assigned = source;

    source.rotationSourceVoxels()[3].color_ = kEdited;

    ASSERT_EQ(packed(source.rotationSourceVoxels()[3]), kEdited.toPackedRGBA());
    for (const C_VoxelSetNew &copy : {std::cref(constructed), std::cref(assigned)}) {
        ASSERT_EQ(copy.rotationSourceVoxels().size(), static_cast<std::size_t>(kVoxels));
        EXPECT_EQ(packed(copy.rotationSourceVoxels()[3]), kAuthored.toPackedRGBA());
    }
}

TEST_F(VoxelSetColdBlock, AssigningASetWithoutABlockDropsTheTargetsBlock) {
    C_VoxelSetNew target = stagedSet();
    const C_VoxelSetNew empty;
    target = empty;
    EXPECT_FALSE(target.ownsColdBlock());
    EXPECT_EQ(target.recordCount(), 0u);
}

TEST_F(VoxelSetColdBlock, MovingASetKeepsTheAddressOfItsRecords) {
    C_VoxelSetNew source = stagedSet();
    source.captureRotationSource(authoredVoxels());
    const C_Voxel *staged = source.pendingVoxels().data();
    const C_Voxel *snapshot = source.rotationSourceVoxels().data();

    C_VoxelSetNew constructed{std::move(source)};
    EXPECT_EQ(constructed.pendingVoxels().data(), staged);
    EXPECT_EQ(constructed.rotationSourceVoxels().data(), snapshot);

    C_VoxelSetNew assigned;
    assigned = std::move(constructed);
    EXPECT_EQ(assigned.pendingVoxels().data(), staged);
    EXPECT_EQ(assigned.rotationSourceVoxels().data(), snapshot);
}

TEST_F(VoxelSetColdBlock, OnlyAStagedSetOwnsABlockAndAttachReleasesIt) {
    const IREntity::EntityId canvas = makeCanvas(64);
    const IREntity::EntityId built =
        IREntity::createEntity(C_VoxelSetNew{kSize, kAuthored, EntityAnchor::CENTER, canvas});
    EXPECT_FALSE(setOf(built).ownsColdBlock());

    const IREntity::EntityId staged = IREntity::createEntity(stagedSet());
    ASSERT_TRUE(setOf(staged).ownsColdBlock());
    ASSERT_TRUE(setOf(staged).attachToCanvas(canvas));
    EXPECT_FALSE(setOf(staged).ownsColdBlock());
    EXPECT_EQ(setOf(staged).numVoxels_, kVoxels);
    EXPECT_EQ(setOf(staged).localOriginMin(), kOrigin);
    EXPECT_EQ(packed(setOf(staged).voxels()[3]), kAuthored.toPackedRGBA());
}

TEST_F(VoxelSetColdBlock, AGridSetOwnsABlockOnlyWhileItIsRotated) {
    const IREntity::EntityId canvas = makeCanvas(1024);
    const IREntity::EntityId entity =
        IREntity::createEntity(C_VoxelSetNew{kSize, kAuthored, EntityAnchor::CENTER, canvas});
    C_VoxelSetNew &set = setOf(entity);

    rebuildAtYaw(set, 0.0f);
    EXPECT_FALSE(set.ownsColdBlock());

    rebuildAtYaw(set, IRMath::kQuarterPi);
    EXPECT_TRUE(set.ownsColdBlock());
    EXPECT_EQ(set.rotationSourceVoxels().size(), static_cast<std::size_t>(kVoxels));

    rebuildAtYaw(set, 0.0f);
    EXPECT_FALSE(set.ownsColdBlock());
}

TEST_F(VoxelSetColdBlock, BulkMutatorsReachEveryRecordOfARotatedSetsSnapshot) {
    const IREntity::EntityId canvas = makeCanvas(1024);
    const IREntity::EntityId entity =
        IREntity::createEntity(C_VoxelSetNew{kSize, kAuthored, EntityAnchor::CENTER, canvas});
    C_VoxelSetNew &set = setOf(entity);
    rebuildAtYaw(set, IRMath::kQuarterPi);
    ASSERT_EQ(set.rotationSourceVoxels().size(), static_cast<std::size_t>(kVoxels));

    set.changeVoxelColorAll(kEdited);
    set.changeVoxelPriorityAll(2);
    for (const C_Voxel &voxel : set.rotationSourceVoxels()) {
        EXPECT_EQ(packed(voxel), kEdited.toPackedRGBA());
        EXPECT_EQ(voxel.reserved_ & IRComponents::VoxelReserved::kPriorityMask, 2u);
    }

    set.deactivateAll();
    for (const C_Voxel &voxel : set.rotationSourceVoxels()) {
        EXPECT_EQ(voxel.color_.alpha_, 0);
    }
    set.activateAll();
    for (const C_Voxel &voxel : set.rotationSourceVoxels()) {
        EXPECT_NE(voxel.color_.alpha_, 0);
    }
}

// A rotated set's authored records live in the block the re-stage replaces.
TEST_F(VoxelSetColdBlock, RestagingARotatedSetKeepsItsAuthoredRecords) {
    const IREntity::EntityId canvas = makeCanvas(1024);
    const IREntity::EntityId entity =
        IREntity::createEntity(C_VoxelSetNew{kSize, kAuthored, EntityAnchor::CENTER, canvas});
    C_VoxelSetNew &set = setOf(entity);
    rebuildAtYaw(set, IRMath::kQuarterPi);
    set.rotationSourceVoxels()[3].color_ = kEdited;

    set.detachToStaged();

    ASSERT_EQ(set.pendingVoxels().size(), static_cast<std::size_t>(kVoxels));
    EXPECT_EQ(packed(set.pendingVoxels()[3]), kEdited.toPackedRGBA());
    EXPECT_EQ(packed(set.pendingVoxels()[4]), kAuthored.toPackedRGBA());
    EXPECT_TRUE(set.rotationSourceVoxels().empty());
}

// An exhausted pool asserts, which a Release build strips: there the seed
// returns with nothing allocated. The staged origin survives either way.
TEST_F(VoxelSetColdBlock, ASeedThatFindsNoPoolSpaceKeepsTheStagedOrigin) {
    const IREntity::EntityId canvas = makeCanvas(kVoxels - 1);
    const IREntity::EntityId entity = IREntity::createEntity(stagedSet());
    C_VoxelSetNew &set = setOf(entity);

#ifdef IR_RELEASE
    EXPECT_FALSE(set.attachToCanvas(canvas));
#else
    EXPECT_THROW(set.attachToCanvas(canvas), std::runtime_error);
#endif

    expectEmptyViews(set);
    EXPECT_EQ(set.numVoxels_, 0);
    EXPECT_EQ(set.recordCount(), 0u);
    EXPECT_EQ(set.localOriginMin(), kOrigin);
}

} // namespace
