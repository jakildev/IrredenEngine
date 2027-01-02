#ifndef IR_TEST_POOL_UPLOAD_COVERAGE_H
#define IR_TEST_POOL_UPLOAD_COVERAGE_H

// PURPOSE: Compares a voxel pool's records and active mask with an earlier
//   snapshot, and requires every changed element to fall inside a queued upload
//   range — the predicate the upload stage's assert-build audit applies.

#include <gtest/gtest.h>

#include <irreden/render/components/component_voxel.hpp>
#include <irreden/render/voxel_pool_upload.hpp>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace IRTest {

struct PoolSnapshot {
    std::vector<IRComponents::C_Voxel> records_;
    std::vector<std::uint32_t> mask_;
};

template <typename T>
std::size_t changedCount(const std::vector<T> &before, const std::vector<T> &after) {
    std::size_t changed = 0;
    for (std::size_t i = 0; i < before.size(); ++i) {
        changed += std::memcmp(&before[i], &after[i], sizeof(T)) != 0 ? 1 : 0;
    }
    return changed;
}

template <typename T>
void expectCovered(
    const std::vector<T> &before,
    const std::vector<T> &after,
    IRSystem::detail::PendingRanges queued,
    std::size_t live,
    std::string_view what
) {
    IRSystem::detail::coalesceRanges(queued, live, 0);
    const std::optional<std::size_t> unqueued = IRSystem::detail::firstUnqueuedChange<T>(
        std::span<const T>(after.data(), live),
        std::span<const T>(before.data(), live),
        queued
    );
    EXPECT_FALSE(unqueued.has_value())
        << what << " element " << unqueued.value_or(0) << " changed without a queued range";
}

} // namespace IRTest

#endif /* IR_TEST_POOL_UPLOAD_COVERAGE_H */
