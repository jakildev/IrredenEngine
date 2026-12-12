// The CPU bound on per-axis overflow sort entries: three per admitted voxel
// slot, clamped to the live voxel count and the buffer capacity.

#include <gtest/gtest.h>

#if defined(IR_GRAPHICS_OPENGL) || defined(IR_GRAPHICS_METAL)

#include <irreden/render/systems/system_voxel_to_trixel.hpp>

#include <cstdint>

namespace {

TEST(OverflowSortBoundTest, UsesAdmittedVoxelSlotsAndClampsToLiveCountAndCapacity) {
    constexpr std::uint32_t cap = 1u << 23;
    EXPECT_EQ(IRSystem::detail::overflowSortEntryBound(0u, 0u, cap), 0u);
    EXPECT_EQ(IRSystem::detail::overflowSortEntryBound(1u, 1u, cap), 3u);
    EXPECT_EQ(IRSystem::detail::overflowSortEntryBound(1u, 256u, cap), 768u);
    EXPECT_EQ(IRSystem::detail::overflowSortEntryBound(2u, 257u, cap), 771u);
    EXPECT_EQ(IRSystem::detail::overflowSortEntryBound(8u, 17u, cap), 51u);
    EXPECT_EQ(IRSystem::detail::overflowSortEntryBound(8u, 2048u, 4096u), 4096u);
}

} // namespace

#endif // IR_GRAPHICS_OPENGL || IR_GRAPHICS_METAL
