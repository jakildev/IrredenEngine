#ifndef IR_MATH_RANDOM_H
#define IR_MATH_RANDOM_H

#include <cstdint>
#include <random>
#include <vector>

#include <irreden/math/ir_math_types.hpp>

namespace IRMath {

// Gameplay randomness only. Results depend on which thread ran the call and on
// the standard library's distribution implementation, so nothing here
// reproduces across platforms or worker counts; byte-identical sampling uses
// the explicitly seeded `IRMath::Pcg32` (irreden/math/rng_pcg32.hpp).

/// Per-thread `std::mt19937` used by every `IRMath::random*` call.
///
/// Each OS thread holds its own RNG state (`thread_local`), so concurrent
/// calls from IRJob workers never race. Threads default to a seed of `0`;
/// `IRJob::JobManager` calls @ref seedThreadRng on the main thread at
/// construction and on each worker the first time it enters a task body,
/// so worker N's RNG is deterministically seeded from `N`. Outside the
/// job system, callers can call @ref seedThreadRng directly (mirrors
/// `std::srand` but per-thread).
std::mt19937 &threadRng();

/// Seeds the calling thread's RNG (see @ref threadRng). Idempotent —
/// the most recent call wins.
void seedThreadRng(uint32_t seed);

/// Returns a uniformly random bool.
const bool randomBool();
/// Returns a uniformly random integer in [min, max].
const int randomInt(const int min, const int max);
/// Returns a uniformly random float in [min, max) — the upper bound is
/// excluded (`std::uniform_real_distribution`).
const float randomFloat(const float min, const float max);
/// Returns a random RGBA color with fully-opaque alpha.
const Color randomColor();
/// Returns a random color sampled from @p colorPalette; an empty palette
/// falls back to @ref randomColor().
const Color randomColor(const std::vector<Color> &colorPalette);

/// Returns a random vec3 with each component drawn by @ref randomFloat.
const vec3 randomVec(const vec3 min, const vec3 max);

} // namespace IRMath

#endif /* IR_MATH_RANDOM_H */
