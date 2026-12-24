#ifndef TEST_SUN_POOL_CLEAR_H
#define TEST_SUN_POOL_CLEAR_H

#include <gtest/gtest.h>

#include <irreden/render/sun_face_query_layout.hpp>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace IRTest {

// Seed for pool words a test expects the clear to author or to leave alone.
inline constexpr std::uint32_t kSunPoolStaleWord = 0xDEADBEEFu;

namespace detail {

inline std::size_t countWordsNot(
    const std::vector<std::uint32_t> &words,
    std::size_t first,
    std::size_t count,
    std::uint32_t expected
) {
    std::size_t mismatches = 0;
    for (std::size_t i = first; i < first + count; ++i) {
        mismatches += words[i] != expected;
    }
    return mismatches;
}

} // namespace detail

// The words c_clear_sun_shadow_map authors in a pool laid out as @p layout:
// both depth layers lit, the header and every tail counter zero, every spill
// head empty, and the allocator's capacity word preserved. @p words is the
// pool read back from its first word.
inline void expectSunPoolCleared(
    const std::vector<std::uint32_t> &words, const IRPrefab::SunShadow::SourceFaceLayout &layout
) {
    namespace Shadow = IRPrefab::SunShadow;
    ASSERT_GE(words.size(), layout.bufferWords());
    EXPECT_EQ(
        detail::countWordsNot(words, 0, 2u * Shadow::kSourceFaceFallbackOffset, 0xFFFFFFFFu),
        0u
    ) << "depth layers are lit";
    EXPECT_EQ(words[Shadow::kSourceFaceHeaderOffset], 0u) << "requested-record header";
    EXPECT_EQ(words[Shadow::kSourceFaceCapacityOffset], layout.capacity_)
        << "the clear preserves the allocator's capacity word";
    std::size_t tileCounts = 0;
    for (std::uint32_t tile = 0; tile < Shadow::kSourceFaceTileCount; ++tile) {
        tileCounts +=
            words[Shadow::kSourceFaceTileOffset + tile * (Shadow::kSourceFaceTileCapacity + 1u)] !=
            0u;
    }
    EXPECT_EQ(tileCounts, 0u) << "tile counts";
    EXPECT_EQ(words[layout.spillCounterOffset()], 0u) << "spill counter";
    EXPECT_EQ(
        detail::countWordsNot(
            words,
            layout.spillHeadOffset(),
            Shadow::kSourceFaceTileCount,
            0xFFFFFFFFu
        ),
        0u
    ) << "spill heads";
    EXPECT_EQ(words[layout.hierarchyNeededOffset()], 0u) << "hierarchy request";
    EXPECT_EQ(words[layout.hierarchyReadyOffset()], 0u) << "hierarchy readiness";
    EXPECT_EQ(
        detail::countWordsNot(
            words,
            layout.hierarchyOrderOffset(),
            Shadow::kSourceFaceHierarchyOrderBuckets,
            0u
        ),
        0u
    ) << "leaf-order buckets";
}

// The words the clear must not write in a pool seeded with kSunPoolStaleWord:
// tile lists, records, spill nodes, hierarchy nodes, leaf-order entries, and
// every word past the layout.
inline void expectSunPoolRetainedOutsideTheClear(
    const std::vector<std::uint32_t> &words, const IRPrefab::SunShadow::SourceFaceLayout &layout
) {
    namespace Shadow = IRPrefab::SunShadow;
    ASSERT_GE(words.size(), layout.bufferWords());
    std::size_t tileLists = 0;
    for (std::uint32_t tile = 0; tile < Shadow::kSourceFaceTileCount; ++tile) {
        tileLists += detail::countWordsNot(
            words,
            Shadow::kSourceFaceTileOffset + tile * (Shadow::kSourceFaceTileCapacity + 1u) + 1u,
            Shadow::kSourceFaceTileCapacity,
            kSunPoolStaleWord
        );
    }
    EXPECT_EQ(tileLists, 0u) << "tile lists";
    const auto retained = [&](std::uint32_t first, std::uint32_t end, const char *region) {
        EXPECT_EQ(detail::countWordsNot(words, first, end - first, kSunPoolStaleWord), 0u)
            << region;
    };
    retained(Shadow::kSourceFaceRecordOffset, layout.spillCounterOffset(), "records");
    retained(layout.spillNodeOffset(), layout.hierarchyNeededOffset(), "spill nodes");
    retained(layout.hierarchyOffset(), layout.hierarchyOrderOffset(), "hierarchy nodes");
    retained(layout.hierarchyOrderEntriesOffset(), layout.bufferWords(), "leaf-order entries");
    retained(
        layout.bufferWords(),
        static_cast<std::uint32_t>(words.size()),
        "guard words past the layout"
    );
}

} // namespace IRTest

#endif /* TEST_SUN_POOL_CLEAR_H */
