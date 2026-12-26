#ifndef IR_PREFAB_FOG_OF_WAR_H
#define IR_PREFAB_FOG_OF_WAR_H

// Driver-side API for the render pipeline's FOG_TO_TRIXEL pass. All
// operations apply to the active canvas's `C_CanvasFogOfWar` component
// and silently no-op when no canvas is active or the active canvas
// does not own one — this lets scripts and init code run before the
// canvas is fully wired without crashing.

#include <irreden/ir_entity.hpp>
#include <irreden/ir_job.hpp>
#include <irreden/ir_profile.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/math/sdf.hpp>

#include <irreden/entity/components/component_world_transform.hpp>
#include <irreden/common/static_residents.hpp>
#include <irreden/render/components/component_canvas_fog_of_war.hpp>
#include <irreden/render/components/component_detached_canvas.hpp>
#include <irreden/render/components/component_entity_canvas.hpp>
#include <irreden/render/components/component_fog_exempt.hpp>
#include <irreden/render/components/component_fog_field.hpp>
#include <irreden/render/components/component_fog_ghost.hpp>
#include <irreden/render/components/component_fog_revealed.hpp>
#include <irreden/render/components/component_triangle_canvas_textures.hpp>
#include <irreden/render/components/component_trixel_canvas_render_behavior.hpp>
#include <irreden/render/fog_line_of_sight.hpp>
#include <irreden/system/ir_assert_main_thread.hpp>
#include <irreden/render/components/component_voxel.hpp>
#include <irreden/voxel/components/component_voxel_pool.hpp>
#include <irreden/voxel/components/component_voxel_set.hpp>
#include <irreden/voxel/components/component_shape_descriptor.hpp>
#include <irreden/voxel/voxel_pool_api.hpp>

#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace IRPrefab::Fog {

inline bool anyCeilingEnabled(const IRComponents::FrameDataFogObservers &observers) {
    for (int source = 0; source < observers.visionCircleCount_; ++source) {
        if (observers.ceilingEnabled(source)) {
            return true;
        }
    }
    return false;
}

namespace detail {

/// The explored cell state as the fog pass reads it (`kFogExploredValue`
/// in the shaders): the grid term of an explored cell.
constexpr float kFogExploredStateValue =
    static_cast<float>(IRComponents::kFogStateExplored) / 255.0f;

/// A source's ceiling factor at @p dzUp world units above its observer,
/// from its `visionCircleCeilings_` lane (ceilingHeight, fadeHeight): 1
/// everywhere while disabled, a step at the plane for a hard ceiling, and
/// `1 - smoothstep(ceiling, ceiling + fade, dzUp)` for a soft one. Mirrors
/// `fogCeilingVisibility` in `ir_iso_common.glsl` / `metal/ir_iso_common.metal`.
inline float ceilingVisibility(IRMath::vec4 ceiling, float dzUp) {
    if (ceiling.x < 0.0f) {
        return 1.0f;
    }
    if (ceiling.y <= 0.0f) {
        return dzUp <= ceiling.x ? 1.0f : 0.0f;
    }
    return 1.0f - IRMath::smoothstep(ceiling.x, ceiling.x + ceiling.y, dzUp);
}

/// Source @p source's reveal of @p worldPosition, ignoring line of sight: the
/// radial curve with its additive height terms, scaled by the source's
/// ceiling factor.
inline float evalVisionCircleReveal(
    const IRComponents::FrameDataFogObservers &observers, int source, IRMath::vec3 worldPosition
) {
    const IRMath::vec4 circle = observers.visionCircles_[source];
    const IRMath::vec4 height = observers.visionCircleHeights_[source];
    const IRMath::vec2 delta = IRMath::vec2(worldPosition) - IRMath::vec2(circle);
    const float edge = IRMath::max(circle.w, 0.0f);
    const float keepRadius = circle.z + edge;
    if (IRMath::dot(delta, delta) > keepRadius * keepRadius) {
        return 0.0f;
    }

    const float dzUp = IRMath::max(height.x - worldPosition.z, 0.0f);
    const float dzDown = IRMath::max(worldPosition.z - height.x, 0.0f);
    const float distanceEffective = IRMath::length(delta) +
                                    height.y * IRMath::max(dzUp - height.w, 0.0f) +
                                    height.z * IRMath::max(dzDown - height.w, 0.0f);
    const float ceiling = ceilingVisibility(observers.visionCircleCeilings_[source], dzUp);
    if (edge <= 0.0f) {
        return distanceEffective <= circle.z ? ceiling : 0.0f;
    }
    const float t =
        IRMath::clamp((distanceEffective - (circle.z - edge)) / (2.0f * edge), 0.0f, 1.0f);
    return (1.0f - t * t * (3.0f - 2.0f * t)) * ceiling;
}

/// The per-voxel dissolve key in [0, 1): fixed-width integer xor / multiply
/// steps over the sample's integer world voxel, so every route, yaw, frame
/// and backend reads one value per voxel. Mirrors `fogRevealSurfaceHash01`
/// in `ir_iso_common.glsl` / `metal/ir_iso_common.metal`.
inline float revealSurfaceHash01(IRMath::ivec3 voxel) {
    std::uint32_t hash = static_cast<std::uint32_t>(voxel.x) * 0x8DA6B343u ^
                         static_cast<std::uint32_t>(voxel.y) * 0xD8163841u ^
                         static_cast<std::uint32_t>(voxel.z) * 0xCB1AB31Fu;
    hash ^= hash >> 16;
    hash *= 0x7FEB352Du;
    hash ^= hash >> 15;
    hash *= 0x846CA68Bu;
    hash ^= hash >> 16;
    return static_cast<float>(hash & 0xFFFFFFu) / 16777216.0f;
}

constexpr float kFogCeilingAdmitAa = 0.75f;
constexpr float kFogCeilingFlickerSpan = 2.0f;

inline float ceilingPhaseHeight(IRMath::ivec3 voxel, float phase) {
    if (phase == 0.0f)
        return 0.0f;
    std::uint32_t hash = static_cast<std::uint32_t>(voxel.x) * 0xA24BAED5u ^
                         static_cast<std::uint32_t>(voxel.y) * 0x9FB21C65u ^
                         static_cast<std::uint32_t>(voxel.z) * 0xC13FA9A9u;
    hash ^= hash >> 16u;
    hash *= 0x7FEB352Du;
    hash ^= hash >> 15u;
    const float rate = 0.125f + 0.875f * (static_cast<float>(hash & 0xFFFFFFu) / 16777216.0f);
    return kFogCeilingFlickerSpan *
           (1.0f - 4.0f * IRMath::abs(IRMath::fract(rate * phase + 0.25f) - 0.5f));
}

inline std::uint32_t ceilingSourceMask(
    const IRComponents::FrameDataFogObservers &observers, IRMath::ivec2 column, FogWindowTexel cell
) {
    if (cell.state_ == IRComponents::kFogStateVisible)
        return 0u;
    std::uint32_t admitted = 0u;
    for (int source = 0; source < observers.visionCircleCount_; ++source) {
        if ((observers.channels(source) & cell.channels_) == 0u)
            continue;
        const IRMath::vec4 circle = observers.visionCircles_[source];
        const IRMath::vec2 nearest = IRMath::clamp(
            IRMath::vec2(circle),
            IRMath::vec2(column) - 0.5f,
            IRMath::vec2(column) + 0.5f
        );
        const float aa = IRMath::max(circle.w, kFogCeilingAdmitAa);
        const float reveal = 1.0f - IRMath::smoothstep(
                                        circle.z - aa,
                                        circle.z + aa,
                                        IRMath::length(nearest - IRMath::vec2(circle))
                                    );
        if (reveal > 0.0f)
            admitted |= 1u << static_cast<unsigned>(source);
    }
    return admitted;
}

inline float ceilingPresenceFromMask(
    const IRComponents::FrameDataFogObservers &observers,
    int voxelZ,
    std::uint32_t admitted,
    float heightOffset = 0.0f
) {
    if (admitted == 0u)
        return 1.0f;
    float presence = 0.0f;
    for (int source = 0; source < observers.visionCircleCount_; ++source) {
        if ((admitted & (1u << static_cast<unsigned>(source))) == 0u)
            continue;
        const float dzUp = IRMath::max(
            observers.visionCircleHeights_[source].x - static_cast<float>(voxelZ),
            0.0f
        );
        presence = IRMath::max(
            presence,
            ceilingVisibility(observers.visionCircleCeilings_[source], dzUp + heightOffset)
        );
        if (presence == 1.0f)
            return 1.0f;
    }
    return presence;
}

inline float ceilingPresence(
    const IRComponents::FrameDataFogObservers &observers,
    IRMath::ivec3 voxel,
    FogWindowTexel cell,
    float heightOffset = 0.0f
) {
    return ceilingPresenceFromMask(
        observers,
        voxel.z,
        ceilingSourceMask(observers, IRMath::ivec2(voxel), cell),
        heightOffset
    );
}

inline bool ceilingRetained(
    const IRComponents::FrameDataFogObservers &observers,
    IRMath::ivec3 voxel,
    FogWindowTexel cell,
    float phase
) {
    const bool treated = observers.revealSurfaceTreatmentEnabled();
    const float presence =
        ceilingPresence(observers, voxel, cell, treated ? ceilingPhaseHeight(voxel, phase) : 0.0f);
    if (presence <= 0.0f)
        return false;
    if (presence >= 1.0f || !treated || observers.dissolveDensity() == 0.0f)
        return true;
    return revealSurfaceHash01(voxel) <= IRMath::mix(1.0f, presence, observers.dissolveDensity());
}

/// The sun bake uses the static retained set and the caster's world column cell.
inline bool fieldCastsSunShadow(
    const IRComponents::FrameDataFogObservers &observers,
    IRMath::vec3 worldPosition,
    FogWindowTexel cell,
    bool fogBody = false
) {
    if (fogBody || !anyCeilingEnabled(observers))
        return true;
    return ceilingRetained(observers, IRMath::roundVec3HalfUp(worldPosition), cell, 0.0f);
}

/// The cap tone's blend weight across a partial cut: 0 where the surface
/// factor is 0 or 1, 1 at the midpoint. Mirrors `fogRevealSurfaceBandWeight`.
inline float revealSurfaceBandWeight(float surfaceVisibility) {
    return 4.0f * surfaceVisibility * (1.0f - surfaceVisibility);
}

/// The fog pass's state → colour curve (`fogStateColor`): unexplored colour
/// at 0, the desaturated explored tone at the explored value, the source
/// colour at 1.
inline IRMath::vec3
revealStateColor(float state, IRMath::vec3 sourceColor, IRMath::vec3 unexplored) {
    const float luminance = IRMath::dot(sourceColor, IRMath::vec3(0.299f, 0.587f, 0.114f));
    const IRMath::vec3 exploredColor = IRMath::vec3(luminance) * 0.4f;
    if (state >= kFogExploredStateValue) {
        return IRMath::mix(
            exploredColor,
            sourceColor,
            (state - kFogExploredStateValue) / (1.0f - kFogExploredStateValue)
        );
    }
    return IRMath::mix(unexplored, exploredColor, state / kFogExploredStateValue);
}

/// The cut-cap blend the radial rim cap and the reveal-surface cap share
/// (`fogCutCapBlend`): @p color pulled by @p weight toward the source colour
/// toned by @p tone at state 0 and untoned at state 1.
inline IRMath::vec3
cutCapBlend(IRMath::vec3 color, IRMath::vec3 sourceColor, float tone, float state, float weight) {
    return IRMath::mix(color, IRMath::mix(sourceColor * tone, sourceColor, state), weight);
}

} // namespace detail

/// CPU mirror of the shader's analytic reveal curve, cost terms only: this
/// overload reads no line-of-sight field and ignores `losSourceMask_`. Screen-
/// space antialiasing remains a pixel concern; gameplay uses the authored
/// world-space edge.
inline float evalVisionReveal(
    const IRComponents::FrameDataFogObservers &observers,
    IRMath::vec3 worldPosition,
    std::uint32_t channels = IRComponents::kFogChannelDefault
) {
    float reveal = 0.0f;
    for (int i = 0; i < observers.visionCircleCount_; ++i) {
        if ((observers.channels(i) & channels) == 0u) {
            continue;
        }
        reveal = IRMath::max(reveal, detail::evalVisionCircleReveal(observers, i, worldPosition));
    }
    return reveal;
}

namespace detail {

/// The gated reveal composition over the sources on @p channels, with
/// @p visibilityOf(source) supplying each gated source's line-of-sight
/// factor at @p worldPosition.
template <typename VisibilityFn>
inline float evalGatedVisionReveal(
    const IRComponents::FrameDataFogObservers &observers,
    IRMath::vec3 worldPosition,
    std::uint32_t channels,
    VisibilityFn &&visibilityOf
) {
    float reveal = 0.0f;
    float pending[IRComponents::kMaxFogVisionCircles] = {};
    for (int i = 0; i < observers.visionCircleCount_; ++i) {
        if ((observers.channels(i) & channels) == 0u) {
            continue;
        }
        const float circleReveal = detail::evalVisionCircleReveal(observers, i, worldPosition);
        if (observers.losGated(i)) {
            pending[i] = circleReveal;
        } else {
            reveal = IRMath::max(reveal, circleReveal);
        }
    }
    for (;;) {
        int strongest = -1;
        for (int i = 0; i < observers.visionCircleCount_; ++i) {
            if (pending[i] > reveal && (strongest < 0 || pending[i] > pending[strongest])) {
                strongest = i;
            }
        }
        if (strongest < 0) {
            return reveal;
        }
        reveal = IRMath::max(reveal, visibilityOf(strongest) * pending[strongest]);
        pending[strongest] = 0.0f;
    }
}

} // namespace detail

/// The authoritative reveal: the cost curve above, each source gated in
/// @p observers' `losSourceMask_` scaled by its line-of-sight factor at
/// @p worldPosition over @p los (`losVisibility`). @p observers and @p los
/// must come from one publication (`C_CanvasFogOfWar::losPublishedObservers_`
/// + `losField()`); an unpublished field reveals nothing through a gated
/// source. The march is the cost, so gated sources are marched strongest
/// curve first and only while one could still raise the maximum: a source
/// whose ungated reveal is already covered cannot change it.
inline float evalVisionReveal(
    const IRComponents::FrameDataFogObservers &observers,
    const IRComponents::FogLosColumnField &los,
    IRMath::vec3 worldPosition,
    std::uint32_t channels = IRComponents::kFogChannelDefault
) {
    return detail::evalGatedVisionReveal(observers, worldPosition, channels, [&](int source) {
        return losVisibility(los, observers, source, worldPosition);
    });
}

/// A FIELD sample's paint verdict under the reveal-surface treatment: the
/// composed state the fog pass paints by, and the band weight of the
/// contribution that styles the sample (0 when nothing does: the treatment is
/// off, the grid or a fully visible source decides the sample, or the winning
/// voxel was dissolved).
struct RevealSurfaceSample {
    float state_ = 0.0f;
    float styledBand_ = 0.0f;
};

namespace detail {

/// The fog pass's FIELD composition (`fogRevealSample`) in its slot order:
/// each source's contribution is `shapeReveal * ceilingVisibility *
/// losVisibility`. Under treatment, analytic samples dissolve by that product;
/// voxel samples dissolve only by line of sight because selection already
/// handles their ceiling. The maximum over the grid term and surviving
/// contributions is the state. The band of the
/// contribution that establishes the state is kept; equal contributions keep
/// the larger band. @p visibilityOf(source) is a gated source's
/// line-of-sight factor at @p worldPosition.
template <typename VisibilityFn>
inline RevealSurfaceSample evalRevealSurfaceComposition(
    const IRComponents::FrameDataFogObservers &observers,
    float gridState,
    IRMath::vec3 worldPosition,
    std::uint32_t channels,
    VisibilityFn &&visibilityOf,
    bool analyticSurface = true
) {
    RevealSurfaceSample sample{gridState, 0.0f};
    const bool treated = observers.revealSurfaceTreatmentEnabled();
    const float density = observers.dissolveDensity();
    float hash01 = -1.0f;
    for (int i = 0; i < observers.visionCircleCount_; ++i) {
        if (sample.state_ >= 1.0f) {
            break;
        }
        if ((observers.channels(i) & channels) == 0u) {
            continue;
        }
        const float ceilingReveal = evalVisionCircleReveal(observers, i, worldPosition);
        if (ceilingReveal <= 0.0f) {
            continue;
        }
        const float dzUp = IRMath::max(observers.visionCircleHeights_[i].x - worldPosition.z, 0.0f);
        const float ceiling = ceilingVisibility(observers.visionCircleCeilings_[i], dzUp);
        float losVisibility = 1.0f;
        if (observers.losGated(i)) {
            // The pass's exact skip: a march that cannot raise the state is
            // paid only where its rim distance is read (a hard disc over an
            // unexplored cell).
            const bool softDisc = observers.visionCircles_[i].w != 0.0f;
            if (ceilingReveal <= sample.state_ &&
                (softDisc || gridState >= kFogExploredStateValue)) {
                continue;
            }
            losVisibility = visibilityOf(i);
            if (losVisibility <= 0.0f) {
                continue;
            }
        }
        const float surfaceVisibility = ceiling * losVisibility;
        const float contribution = losVisibility * ceilingReveal;
        const float dissolveVisibility = analyticSurface ? surfaceVisibility : losVisibility;
        float bandWeight = 0.0f;
        if (treated && dissolveVisibility > 0.0f && dissolveVisibility < 1.0f) {
            if (hash01 < 0.0f) {
                hash01 = revealSurfaceHash01(IRMath::roundVec3HalfUp(worldPosition));
            }
            if (hash01 > IRMath::mix(1.0f, dissolveVisibility, density)) {
                continue;
            }
        }
        if (treated && surfaceVisibility > 0.0f && surfaceVisibility < 1.0f) {
            bandWeight = revealSurfaceBandWeight(surfaceVisibility);
        }
        if (contribution > sample.state_) {
            sample.state_ = contribution;
            sample.styledBand_ = bandWeight;
        } else if (contribution == sample.state_ && bandWeight > sample.styledBand_) {
            sample.styledBand_ = bandWeight;
        }
    }
    return sample;
}

} // namespace detail

/// The FIELD paint verdict at @p worldPosition over the stored cell state
/// @p gridCellState (the fog pass's grid term, `state / 255`) and the
/// @p observers + @p los snapshot: what `fogRevealSample` composes for a
/// painted FIELD sample, treatment included. The BODY verdict is `evalReveal`.
inline RevealSurfaceSample evalRevealSurface(
    const IRComponents::FrameDataFogObservers &observers,
    const IRComponents::FogLosColumnField &los,
    std::uint8_t gridCellState,
    IRMath::vec3 worldPosition,
    std::uint32_t channels = IRComponents::kFogChannelDefault
) {
    return detail::evalRevealSurfaceComposition(
        observers,
        static_cast<float>(gridCellState) / 255.0f,
        worldPosition,
        channels,
        [&](int source) { return losVisibility(los, observers, source, worldPosition); }
    );
}

namespace detail {

/// The column-top term of a painted sample on a vertical face
/// (`fogColumnTopState`): the larger of @p state and the gated reveal at the
/// point of the top plane over @p columnPoint, the top plane being that of
/// the column @p columnPoint lies in. @p state when @p los is unpublished or
/// the column has no top plane above the sample. `losVisibility` evaluates a
/// point on its own column's top plane as a body standing there, so the term
/// is that body's verdict.
inline float columnTopState(
    const IRComponents::FrameDataFogObservers &observers,
    const IRComponents::FogLosColumnField &los,
    IRMath::vec3 columnPoint,
    std::uint32_t channels,
    float state
) {
    using IRComponents::FogLosColumnField;
    if (!los.published()) {
        return state;
    }
    const float topZ = los.topPlane(
        FogLosColumnField::halfCellOf(columnPoint.x),
        FogLosColumnField::halfCellOf(columnPoint.y)
    );
    if (topZ == IRComponents::kFogLosColumnEmpty ||
        topZ >= columnPoint.z - IRComponents::kFogLosClearanceTolerance) {
        return state;
    }
    const IRMath::vec3 top(columnPoint.x, columnPoint.y, topZ);
    return IRMath::max(state, evalVisionReveal(observers, los, top, channels));
}

} // namespace detail

/// The FIELD paint verdict of a sample on face @p face: the position-only
/// verdict at @p worldPosition, raised to the reveal of its own column's top
/// plane when the face is vertical and the column field is published. @p columnPoint is the
/// sample's `losColumnPoint`. A sample the column top raises carries no styled band; a top or
/// bottom face takes the position-only verdict.
inline RevealSurfaceSample evalRevealSurface(
    const IRComponents::FrameDataFogObservers &observers,
    const IRComponents::FogLosColumnField &los,
    std::uint8_t gridCellState,
    IRMath::vec3 worldPosition,
    IRMath::vec3 columnPoint,
    IRMath::FaceId face,
    std::uint32_t channels = IRComponents::kFogChannelDefault
) {
    RevealSurfaceSample sample =
        evalRevealSurface(observers, los, gridCellState, worldPosition, channels);
    if (sample.state_ >= 1.0f || IRMath::faceAxis(face) == 2) {
        return sample;
    }
    const float topState =
        detail::columnTopState(observers, los, columnPoint, channels, sample.state_);
    if (topState > sample.state_) {
        sample.state_ = topState;
        sample.styledBand_ = 0.0f;
    }
    return sample;
}

/// The hard-gated sources' route summaries (`LosHardRoute`) for one tick of
/// one continuous reveal evaluator, shared by every worker of its fan-out:
/// many bodies sharing an exact XY (a stacked column) read one route built
/// once. Each hard-gated source has a lane, an open-addressed table keyed by
/// the exact float bits of the target XY, so two samples share a route only
/// when the march would walk the same cells. The first lookup of a key
/// claims its slot and builds the route; a lookup that finds the key still
/// building waits for it. A full lane, an unpublished field, a soft or
/// ungated source and a rise the route leaves undecided all take
/// `losVisibility` instead, so every answer is the march's.
///
/// `begin` runs on one thread before the fan-out and is the only call that
/// allocates: it forgets the last tick's routes and sizes each live lane
/// from the last tick's demand (at least `kInitialLaneCapacity`).
/// `visibility` may then run on any number of threads until the next
/// `begin`.
class LosHardRouteCache {
  public:
    static constexpr std::uint32_t kInitialLaneCapacity = 1024;
    /// Slots a lookup probes before it marches instead.
    static constexpr std::uint32_t kMaxProbes = 32;
    /// Coordinates past this magnitude are never keyed; they march.
    static constexpr float kMaxKeyedCoordinate = 1.0e9f;

    struct Stats {
        /// Routes built since `begin`: one per distinct (source, exact XY).
        std::uint32_t builds_ = 0;
        /// Lookups that found a route still being built and waited for it.
        std::uint32_t waits_ = 0;
        /// Lookups that marched because their lane's probe ran out.
        std::uint32_t capacityFallbacks_ = 0;
        /// Lookups that marched because the rise fell inside a band.
        std::uint32_t bandFallbacks_ = 0;
    };

    LosHardRouteCache() = default;
    LosHardRouteCache(const LosHardRouteCache &) = delete;
    LosHardRouteCache &operator=(const LosHardRouteCache &) = delete;

    /// Forget every route and serve @p observers' hard-gated sources over
    /// @p field, one publication, until the next call.
    void begin(
        const IRComponents::FrameDataFogObservers &observers,
        const IRComponents::FogLosColumnField &field
    ) {
        const std::size_t workers = static_cast<std::size_t>(IRJob::workerCount()) + 1u;
        std::uint32_t demand[IRComponents::kMaxFogVisionCircles] = {};
        for (std::size_t worker = 0; worker < m_workerCount; ++worker) {
            for (int source = 0; source < IRComponents::kMaxFogVisionCircles; ++source) {
                demand[source] +=
                    m_buildsByWorker[worker].lanes_[source].exchange(0u, std::memory_order_relaxed);
            }
        }
        if (m_workerCount < workers) {
            m_buildsByWorker = std::make_unique<WorkerBuilds[]>(workers);
            m_workerCount = workers;
        }
        // A slot is filled only when its stamp carries the current
        // generation; before the stamp could wrap, every slot is reset.
        if (++m_generation == kGenerationLimit) {
            for (Lane &lane : m_lanes) {
                for (std::uint32_t i = 0; i < lane.capacity_; ++i) {
                    lane.slot(i).stamp_.store(0u, std::memory_order_relaxed);
                }
            }
            m_generation = 1u;
        }
        for (int source = 0; source < IRComponents::kMaxFogVisionCircles; ++source) {
            Lane &lane = m_lanes[source];
            // Every overflowed lookup may have been a route of its own.
            const std::uint32_t overflow = lane.capacityFallbacks_.load(std::memory_order_relaxed);
            demand[source] += overflow;
            lane.waits_.store(0u, std::memory_order_relaxed);
            lane.capacityFallbacks_.store(0u, std::memory_order_relaxed);
            lane.bandFallbacks_.store(0u, std::memory_order_relaxed);
            lane.live_ = field.published() && source < observers.visionCircleCount_ &&
                         observers.losGated(source) &&
                         observers.losSoftness(source) <= IRComponents::kFogLosHardGate;
            if (!lane.live_) {
                continue;
            }
            lane.eyeZ_ = losEye(observers, source).z;
            std::uint32_t capacity = IRMath::max(kInitialLaneCapacity, lane.capacity_);
            capacity = IRMath::max(capacity, IRMath::nextPowerOfTwo(2u * demand[source]));
            if (overflow != 0u && capacity == lane.capacity_) {
                capacity *= 2u;
            }
            if (capacity != lane.capacity_) {
                lane.buckets_ = std::make_unique<Bucket[]>(capacity / kSlotsPerBucket);
                lane.capacity_ = capacity;
                lane.bucketShift_ = 64 - std::countr_zero(capacity / kSlotsPerBucket);
            }
        }
    }

    /// `losVisibility(field, observers, source, position)`; @p observers and
    /// @p field must be the publication the last `begin` bound.
    float visibility(
        const IRComponents::FrameDataFogObservers &observers,
        const IRComponents::FogLosColumnField &field,
        int source,
        IRMath::vec3 position
    ) {
        Lane &lane = m_lanes[source];
        if (!lane.live_ || !(IRMath::abs(position.x) < kMaxKeyedCoordinate) ||
            !(IRMath::abs(position.y) < kMaxKeyedCoordinate)) {
            return losVisibility(field, observers, source, position);
        }
        const Slot *slot = findOrBuild(lane, observers, field, source, IRMath::vec2(position));
        if (slot == nullptr) {
            lane.capacityFallbacks_.fetch_add(1u, std::memory_order_relaxed);
            return losVisibility(field, observers, source, position);
        }
        const int verdict = losHardRouteVerdict(slot->route_, lane.eyeZ_, position.z);
        if (verdict < 0) {
            lane.bandFallbacks_.fetch_add(1u, std::memory_order_relaxed);
            return losVisibility(field, observers, source, position);
        }
        return static_cast<float>(verdict);
    }

    /// The counts since the last `begin`; any thread, at any time.
    Stats stats() const {
        Stats stats;
        for (std::size_t worker = 0; worker < m_workerCount; ++worker) {
            for (const std::atomic<std::uint32_t> &lane : m_buildsByWorker[worker].lanes_) {
                stats.builds_ += lane.load(std::memory_order_relaxed);
            }
        }
        for (const Lane &lane : m_lanes) {
            stats.waits_ += lane.waits_.load(std::memory_order_relaxed);
            stats.capacityFallbacks_ += lane.capacityFallbacks_.load(std::memory_order_relaxed);
            stats.bandFallbacks_ += lane.bandFallbacks_.load(std::memory_order_relaxed);
        }
        return stats;
    }

    /// Slots source @p source's lane holds; 0 until `begin` first finds the
    /// source hard-gated over a published field.
    std::uint32_t laneCapacity(int source) const {
        return m_lanes[source].capacity_;
    }

    /// Test seam: every elected builder calls @p hook(@p context) after it
    /// claims its slot and before it builds, so a test can hold a build
    /// open. Null clears it.
    void setBuildHookForTesting(void (*hook)(void *), void *context) {
        m_buildHook = hook;
        m_buildHookContext = context;
    }

  private:
    static constexpr std::uint32_t kGenerationLimit = 1u << 30;
    /// A bucket of consecutive slots holds keys from consecutive integer X
    /// cells of one row, so the neighbours a worker visits in turn share a
    /// cache line.
    static constexpr std::uint32_t kSlotsPerBucket = 4;

    /// `stamp_` is `2 * generation + ready`: claimed for the current
    /// generation by the builder's compare-exchange, ready once the release
    /// store sets the low bit. `key_` and `route_` are read only after an
    /// acquire load sees it ready.
    struct alignas(32) Slot {
        std::atomic<std::uint32_t> stamp_{0u};
        std::uint64_t key_ = 0u;
        LosHardRoute route_{};
    };

    struct alignas(128) Bucket {
        Slot slots_[kSlotsPerBucket];
    };

    struct Lane {
        std::unique_ptr<Bucket[]> buckets_;
        std::uint32_t capacity_ = 0u;
        int bucketShift_ = 64;
        float eyeZ_ = 0.0f;
        bool live_ = false;
        std::atomic<std::uint32_t> waits_{0u};
        std::atomic<std::uint32_t> capacityFallbacks_{0u};
        std::atomic<std::uint32_t> bandFallbacks_{0u};

        Slot &slot(std::uint32_t index) {
            return buckets_[index / kSlotsPerBucket].slots_[index % kSlotsPerBucket];
        }
    };

    /// Each worker counts its own builds on its own cache line.
    struct alignas(128) WorkerBuilds {
        std::atomic<std::uint32_t> lanes_[IRComponents::kMaxFogVisionCircles] = {};
    };

    const Slot *findOrBuild(
        Lane &lane,
        const IRComponents::FrameDataFogObservers &observers,
        const IRComponents::FogLosColumnField &field,
        int source,
        IRMath::vec2 target
    ) {
        const std::uint64_t key =
            (static_cast<std::uint64_t>(std::bit_cast<std::uint32_t>(target.x)) << 32) |
            std::bit_cast<std::uint32_t>(target.y);
        const auto cellX =
            static_cast<std::uint32_t>(static_cast<std::int32_t>(IRMath::floor(target.x)));
        const auto cellY =
            static_cast<std::uint32_t>(static_cast<std::int32_t>(IRMath::floor(target.y)));
        const std::uint64_t tile =
            (static_cast<std::uint64_t>(cellX / kSlotsPerBucket) << 32) | cellY;
        const std::uint32_t mask = lane.capacity_ - 1u;
        std::uint32_t index =
            static_cast<std::uint32_t>((tile * 0x9E3779B97F4A7C15ull) >> lane.bucketShift_) *
                kSlotsPerBucket +
            cellX % kSlotsPerBucket;
        const std::uint32_t filled = 2u * m_generation;
        const std::uint32_t probes = IRMath::min(kMaxProbes, lane.capacity_);
        for (std::uint32_t probe = 0; probe < probes; ++probe, index = (index + 1u) & mask) {
            Slot &slot = lane.slot(index);
            std::uint32_t stamp = slot.stamp_.load(std::memory_order_acquire);
            if ((stamp & ~1u) != filled && slot.stamp_.compare_exchange_strong(
                                               stamp,
                                               filled,
                                               std::memory_order_acquire,
                                               std::memory_order_acquire
                                           )) {
                slot.key_ = key;
                m_buildsByWorker[static_cast<std::size_t>(IRJob::workerId())]
                    .lanes_[source]
                    .fetch_add(1u, std::memory_order_relaxed);
                if (m_buildHook != nullptr) {
                    m_buildHook(m_buildHookContext);
                }
                slot.route_ = buildLosHardRoute(field, observers, source, target);
                slot.stamp_.store(filled | 1u, std::memory_order_release);
                return &slot;
            }
            if (stamp == filled) {
                lane.waits_.fetch_add(1u, std::memory_order_relaxed);
                do {
                    std::this_thread::yield();
                    stamp = slot.stamp_.load(std::memory_order_acquire);
                } while (stamp == filled);
            }
            if (slot.key_ == key) {
                return &slot;
            }
        }
        return nullptr;
    }

    Lane m_lanes[IRComponents::kMaxFogVisionCircles];
    std::unique_ptr<WorkerBuilds[]> m_buildsByWorker;
    std::size_t m_workerCount = 0u;
    std::uint32_t m_generation = 0u;
    void (*m_buildHook)(void *) = nullptr;
    void *m_buildHookContext = nullptr;
};

/// `evalVisionReveal(observers, los, worldPosition, channels)` with every
/// hard-gated source's march served from @p routes, which `begin` bound to
/// this @p observers + @p los publication. The same reveal, bit for bit.
inline float evalVisionReveal(
    const IRComponents::FrameDataFogObservers &observers,
    const IRComponents::FogLosColumnField &los,
    LosHardRouteCache &routes,
    IRMath::vec3 worldPosition,
    std::uint32_t channels = IRComponents::kFogChannelDefault
) {
    return detail::evalGatedVisionReveal(observers, worldPosition, channels, [&](int source) {
        return routes.visibility(observers, los, source, worldPosition);
    });
}

/// The observers and field a reveal evaluates. With a gated live source: the
/// last FOG_LOS_BUILD publication — sources and columns together, one RENDER
/// frame old — so a slot re-authored since then never pairs with another
/// frame's columns; before the first publication, the live set with an
/// unpublished field (gated sources reveal nothing). Without one: the live set,
/// and the field is never read.
inline void selectRevealSnapshot(
    const IRComponents::FrameDataFogObservers &live,
    const IRComponents::FrameDataFogObservers &published,
    IRComponents::FogLosColumnField publishedField,
    IRComponents::FrameDataFogObservers &observers,
    IRComponents::FogLosColumnField &los
) {
    if (live.losSourceMask_ != 0 && publishedField.published()) {
        observers = published;
        los = publishedField;
        return;
    }
    observers = live;
    los = {};
}

/// `selectRevealSnapshot` over @p fog's own live and published state.
inline void selectRevealSnapshot(
    const IRComponents::C_CanvasFogOfWar &fog,
    IRComponents::FrameDataFogObservers &observers,
    IRComponents::FogLosColumnField &los
) {
    selectRevealSnapshot(
        fog.observers_,
        fog.losPublishedObservers_,
        fog.losField(),
        observers,
        los
    );
}

/// The three fog subject classes. BODY is the default: an untagged voxel set
/// on a fogged canvas is adopted by FOG_SUBJECT_ADOPT within one frame. FIELD
/// (terrain, painted per sample) and EXEMPT (never fogged) are explicit tags.
enum class FogSubjectClass : std::uint8_t { FIELD = 0, BODY = 1, EXEMPT = 2 };

template <typename GhostVerdictFn>
inline void stepGhostLifecycle(
    IRComponents::C_FogRevealed &revealed,
    IRComponents::C_FogGhost &ghost,
    const IRComponents::C_WorldTransform &worldTransform,
    bool wasShown,
    bool evaluated,
    float showThreshold,
    GhostVerdictFn &&ghostVerdict
) {
    if (revealed.override_ == IRComponents::FogOverride::FORCE_HIDDEN) {
        revealed.ghostHeld_ = false;
        ghost.valid_ = false;
        return;
    }
    if (revealed.shown_) {
        revealed.ghostHeld_ = false;
        ghost.pose_ = worldTransform;
        ghost.valid_ = true;
        return;
    }
    if (wasShown && ghost.valid_) {
        revealed.ghostHeld_ = true;
    }
    if (revealed.ghostHeld_ && evaluated && revealed.override_ == IRComponents::FogOverride::NONE &&
        ghostVerdict(ghost.pose_.translation_, revealed.channels_) >= showThreshold) {
        revealed.ghostHeld_ = false;
        ghost.valid_ = false;
    }
}

/// Whether a held ghost pose is exactly the subject's own pose.
inline bool
samePose(const IRComponents::C_WorldTransform &a, const IRComponents::C_WorldTransform &b) {
    return a.translation_ == b.translation_ && a.rotation_ == b.rotation_ && a.scale_ == b.scale_;
}

/// The 8-bit carrier form of a BODY reveal factor: round half up of
/// `factor * 255`, so 1.0 pins 255 and 0.0 pins 0.
inline std::uint8_t quantizeRevealFactor(float factor) {
    return static_cast<std::uint8_t>(
        IRMath::roundHalfUp(IRMath::clamp(factor, 0.0f, 1.0f) * 255.0f)
    );
}

/// Whether @p voxelSet is subject to @p activeCanvas's fog: a set names that
/// canvas or none. The subject systems' ticks and their residency pre-pass
/// share it, so the pre-pass touches only regions a tick reads.
inline bool
isOnFogCanvas(const IRComponents::C_VoxelSetNew &voxelSet, IREntity::EntityId activeCanvas) {
    return voxelSet.canvasEntity_ == IREntity::kNullEntity ||
           voxelSet.canvasEntity_ == activeCanvas;
}

inline bool
isOnFogCanvas(const IRComponents::C_ShapeDescriptor &shape, IREntity::EntityId activeCanvas) {
    return shape.canvasEntity_ == IREntity::kNullEntity || shape.canvasEntity_ == activeCanvas;
}

/// The pool records @p voxelSet owns, addressed through the live @p pool by
/// index rather than the set's cached span: a canvas migration copies the
/// pool component and relocates its storage, so the span a set captured at
/// allocation is not a per-frame handle. `[voxelStartIdx_, +allocatedVoxels_)`
/// is; it includes a GRID set's rotated destination tail, which carries the
/// same carrier as the authored records.
inline std::span<IRComponents::C_Voxel>
poolRecords(IRComponents::C_VoxelPool &pool, const IRComponents::C_VoxelSetNew &voxelSet) {
    std::vector<IRComponents::C_Voxel> &records = pool.getColors();
    const std::size_t count = static_cast<std::size_t>(voxelSet.allocatedVoxels_);
    if (voxelSet.numVoxels_ <= 0 || voxelSet.voxelStartIdx_ + count > records.size()) {
        return {};
    }
    return std::span<IRComponents::C_Voxel>{records.data() + voxelSet.voxelStartIdx_, count};
}

/// The BODY carrier currently stamped on @p voxelSet's first record, or 0
/// when the set is neither BODY nor EXEMPT. Every record of a set carries the
/// same bits, so the first one is the set's stamp.
inline std::uint32_t
bodyCarrierBits(IRComponents::C_VoxelPool &pool, const IRComponents::C_VoxelSetNew &voxelSet) {
    const std::span<IRComponents::C_Voxel> records = poolRecords(pool, voxelSet);
    if (records.empty()) {
        return 0u;
    }
    return records[0].reserved_ & IRComponents::VoxelReserved::kFogCarrierMask;
}

inline void
stampBodyCarrierRecords(std::span<IRComponents::C_Voxel> records, bool body, std::uint8_t factor) {
    for (IRComponents::C_Voxel &voxel : records) {
        IRComponents::VoxelReserved::setFogCarrier(voxel, body, factor);
    }
}

/// Pool record slots a carrier stamp rewrote, for a `PARALLEL_FOR` caller to
/// stage per worker and queue on the main thread with `queueStamped`.
struct StampedRecords {
    IRComponents::C_VoxelPool *pool_ = nullptr;
    std::size_t start_ = 0;
    std::size_t count_ = 0;
};

inline void queueStamped(const StampedRecords &stamped) {
    if (stamped.pool_ != nullptr) {
        stamped.pool_->queueRecordRange(stamped.start_, stamped.count_);
    }
}

/// Write the BODY class bit and the quantized factor into every record of
/// @p voxelSet in @p pool and into the rotation-source mirror, so a rotated
/// re-voxelization carries the same verdict. `body == false` clears both
/// fields (the FIELD form). Worker-thread safe for disjoint sets: the pool's
/// upload queue is not touched, so the caller owes `queueStamped` on the
/// returned range from the main thread.
[[nodiscard]] inline StampedRecords stampBodyCarrierStaged(
    IRComponents::C_VoxelPool &pool,
    IRComponents::C_VoxelSetNew &voxelSet,
    bool body,
    std::uint8_t factor = 0
) {
    const std::span<IRComponents::C_Voxel> records = poolRecords(pool, voxelSet);
    stampBodyCarrierRecords(records, body, factor);
    stampBodyCarrierRecords(voxelSet.rotationSourceVoxels(), body, factor);
    if (records.empty()) {
        return {};
    }
    return {&pool, voxelSet.voxelStartIdx_, records.size()};
}

/// Main-thread form of `stampBodyCarrierStaged`: stamps and queues the range.
inline void stampBodyCarrier(
    IRComponents::C_VoxelPool &pool,
    IRComponents::C_VoxelSetNew &voxelSet,
    bool body,
    std::uint8_t factor = 0
) {
    queueStamped(stampBodyCarrierStaged(pool, voxelSet, body, factor));
}

inline void stampCanvasBodyCarrier(
    const IRComponents::C_EntityCanvas &entityCanvas, bool body, std::uint8_t factor = 0
) {
    IRPrefab::VoxelPool::withPoolByEntity(
        entityCanvas.canvasEntity_,
        [body, factor](IRComponents::C_VoxelPool &pool) {
            pool.setFogCarrierPolicy(
                body ? IRComponents::C_VoxelPool::FogCarrierPolicy::BODY
                     : IRComponents::C_VoxelPool::FogCarrierPolicy::FIELD,
                factor
            );
        }
    );
}

inline void initializeCanvasBodyCarrier(IRComponents::C_VoxelPool &pool, std::uint8_t factor) {
    if (pool.fogCarrierPolicy() != IRComponents::C_VoxelPool::FogCarrierPolicy::UNMANAGED) {
        return;
    }
    pool.setFogCarrierPolicy(IRComponents::C_VoxelPool::FogCarrierPolicy::BODY, factor);
}

/// The BODY verdict kernel: the larger of the grid term and the circle term.
/// @p gridCellState is the stored state of the cell under @p worldPosition
/// (the round-half-up column, the same cell the fog pass taps); a VISIBLE
/// cell reveals fully, an EXPLORED cell reveals nothing on its own. The
/// circle term is the line-of-sight gated `evalVisionReveal` on one snapshot
/// (@p observers + @p los, see `selectRevealSnapshot`). @p channels is
/// applied to analytic sources; the stored grid term is channel-blind.
inline float evalReveal(
    const IRComponents::FrameDataFogObservers &observers,
    const IRComponents::FogLosColumnField &los,
    std::uint8_t gridCellState,
    IRMath::vec3 worldPosition,
    std::uint32_t channels = IRComponents::kFogChannelDefault
) {
    if (gridCellState == IRComponents::kFogStateVisible) {
        return 1.0f;
    }
    return evalVisionReveal(observers, los, worldPosition, channels);
}

/// The kernel above with every hard-gated source's march served from
/// @p routes, which `begin` bound to this @p observers + @p los publication.
/// The same verdict, bit for bit.
inline float evalReveal(
    const IRComponents::FrameDataFogObservers &observers,
    const IRComponents::FogLosColumnField &los,
    LosHardRouteCache &routes,
    std::uint8_t gridCellState,
    IRMath::vec3 worldPosition,
    std::uint32_t channels = IRComponents::kFogChannelDefault
) {
    if (gridCellState == IRComponents::kFogStateVisible) {
        return 1.0f;
    }
    return evalVisionReveal(observers, los, routes, worldPosition, channels);
}

/// The BODY verdict at @p worldPosition against @p fog's world field and the
/// @p observers + @p los snapshot a caller captured once per frame: the
/// parallel reveal ticks' overload. The grid term reads the field's resident
/// state for any column through the non-loading `peekCell`, with no window
/// test; the caller's `beginTick` made the anchor's region resident
/// (`touchAnchorRegions`, fog-of-war-world-field.md D13).
inline float evalReveal(
    const IRComponents::C_CanvasFogOfWar &fog,
    const IRComponents::FrameDataFogObservers &observers,
    const IRComponents::FogLosColumnField &los,
    IRMath::vec3 worldPosition,
    std::uint32_t channels = IRComponents::kFogChannelDefault
) {
    const IRMath::ivec3 column = IRMath::roundVec3HalfUp(worldPosition);
    return evalReveal(observers, los, fog.peekCell(column.x, column.y), worldPosition, channels);
}

/// The parallel overload above with every hard-gated source's march served
/// from @p routes (FOG_REVEAL_EVAL's per-tick `LosHardRouteCache`).
inline float evalReveal(
    const IRComponents::C_CanvasFogOfWar &fog,
    const IRComponents::FrameDataFogObservers &observers,
    const IRComponents::FogLosColumnField &los,
    LosHardRouteCache &routes,
    IRMath::vec3 worldPosition,
    std::uint32_t channels = IRComponents::kFogChannelDefault
) {
    const IRMath::ivec3 column = IRMath::roundVec3HalfUp(worldPosition);
    return evalReveal(
        observers,
        los,
        routes,
        fog.peekCell(column.x, column.y),
        worldPosition,
        channels
    );
}

/// One frame's reveal snapshot and the BODY verdict on it, shared by
/// FOG_REVEAL_EVAL and FOG_REVEAL_EVAL_GHOST. The systems derive from it, so
/// tests seed these members by name on the system object.
struct RevealFrameSnapshot {
    // Grid taps for the verdict. Null with `fogAttached_` set is the
    // circle-only verdict over `observers_` + `los_` a test seeded.
    const IRComponents::C_CanvasFogOfWar *fog_ = nullptr;
    IRComponents::FrameDataFogObservers observers_{};
    IRComponents::FogLosColumnField los_{};
    LosHardRouteCache losRoutes_;
    bool fogAttached_ = false;

    /// Selects this frame's snapshot from @p fog (null: no fog attached, an
    /// empty snapshot) and binds the hard-gated routes to it.
    void begin(const IRComponents::C_CanvasFogOfWar *fog) {
        fog_ = fog;
        fogAttached_ = fog != nullptr;
        if (fog != nullptr) {
            selectRevealSnapshot(*fog, observers_, los_);
        } else {
            observers_ = {};
            los_ = {};
        }
        losRoutes_.begin(observers_, los_);
    }

    /// The ground-anchor verdict: fully revealed with no fog attached, else
    /// the grid term when a fog component is set, else the circle term.
    float verdict(IRMath::vec3 worldPosition, std::uint32_t channels) {
        if (!fogAttached_) {
            return 1.0f;
        }
        if (fog_ != nullptr) {
            return evalReveal(*fog_, observers_, los_, losRoutes_, worldPosition, channels);
        }
        return evalVisionReveal(observers_, los_, losRoutes_, worldPosition, channels);
    }
};

/// The BODY verdict at @p worldPosition against @p fog, on the snapshot the
/// reveal systems read. Serial: selects that snapshot per call and reads the
/// grid term through the loading `getCell`.
inline float evalReveal(
    const IRComponents::C_CanvasFogOfWar &fog,
    IRMath::vec3 worldPosition,
    std::uint32_t channels = IRComponents::kFogChannelDefault
) {
    IRComponents::FrameDataFogObservers observers;
    IRComponents::FogLosColumnField los;
    selectRevealSnapshot(fog, observers, los);
    const IRMath::ivec3 column = IRMath::roundVec3HalfUp(worldPosition);
    return evalReveal(observers, los, fog.getCell(column.x, column.y), worldPosition, channels);
}

/// The FIELD paint verdict at @p worldPosition against @p fog, on the
/// snapshot the reveal systems read. Serial, like the BODY overload above.
inline RevealSurfaceSample evalRevealSurface(
    const IRComponents::C_CanvasFogOfWar &fog,
    IRMath::vec3 worldPosition,
    std::uint32_t channels = IRComponents::kFogChannelDefault
) {
    IRComponents::FrameDataFogObservers observers;
    IRComponents::FogLosColumnField los;
    selectRevealSnapshot(fog, observers, los);
    const IRMath::ivec3 column = IRMath::roundVec3HalfUp(worldPosition);
    return evalRevealSurface(
        observers,
        los,
        fog.getCell(column.x, column.y),
        worldPosition,
        channels
    );
}

/// The FIELD paint verdict of a sample on face @p face at @p worldPosition
/// against @p fog, column-top term included (@p columnPoint is its
/// `losColumnPoint`). Serial, like the position-only overload.
inline RevealSurfaceSample evalRevealSurface(
    const IRComponents::C_CanvasFogOfWar &fog,
    IRMath::vec3 worldPosition,
    IRMath::vec3 columnPoint,
    IRMath::FaceId face,
    std::uint32_t channels = IRComponents::kFogChannelDefault
) {
    IRComponents::FrameDataFogObservers observers;
    IRComponents::FogLosColumnField los;
    selectRevealSnapshot(fog, observers, los);
    const IRMath::ivec3 column = IRMath::roundVec3HalfUp(worldPosition);
    return evalRevealSurface(
        observers,
        los,
        fog.getCell(column.x, column.y),
        worldPosition,
        columnPoint,
        face,
        channels
    );
}

namespace detail {

template <typename Subject>
inline void touchAnchorRegionsFor(
    IRComponents::C_CanvasFogOfWar &fog,
    IREntity::EntityId activeCanvas,
    const std::vector<IREntity::ArchetypeNode *> &nodes
) {
    if (!fog.hasPersistence()) {
        return;
    }
    bool touched = false;
    IRMath::ivec2 lastRegion{};
    for (IREntity::ArchetypeNode *node : nodes) {
        const auto &transforms = IREntity::getComponentData<IRComponents::C_WorldTransform>(node);
        const auto &subjects = IREntity::getComponentData<Subject>(node);
        for (int i = 0; i < node->length_; ++i) {
            if (!isOnFogCanvas(subjects[i], activeCanvas)) {
                continue;
            }
            const IRMath::ivec3 column = IRMath::roundVec3HalfUp(transforms[i].translation_);
            const IRMath::ivec2 region = WorldField::regionOfCell({column.x, column.y});
            if (touched && region == lastRegion) {
                continue;
            }
            fog.touchCell(column.x, column.y);
            lastRegion = region;
            touched = true;
        }
    }
}

} // namespace detail

/// The residency pre-pass of fog-of-war-world-field.md D13, run from the
/// `beginTick` of a `PARALLEL_FOR` system whose tick takes the verdict
/// through the snapshot overload above: touches the region of every anchor
/// in @p nodes (each carrying `C_WorldTransform` and `C_VoxelSetNew`) whose
/// set is on @p activeCanvas's fog, so the tick reads it resident. A set on
/// another canvas is skipped, as the tick skips it. Consecutive anchors in
/// one region cost one touch. Without persistence nothing can load, so the
/// walk is skipped.
inline void touchAnchorRegions(
    IRComponents::C_CanvasFogOfWar &fog,
    IREntity::EntityId activeCanvas,
    const std::vector<IREntity::ArchetypeNode *> &nodes
) {
    detail::touchAnchorRegionsFor<IRComponents::C_VoxelSetNew>(fog, activeCanvas, nodes);
}

inline void touchShapeAnchorRegions(
    IRComponents::C_CanvasFogOfWar &fog,
    IREntity::EntityId activeCanvas,
    const std::vector<IREntity::ArchetypeNode *> &nodes
) {
    detail::touchAnchorRegionsFor<IRComponents::C_ShapeDescriptor>(fog, activeCanvas, nodes);
}

namespace detail {

inline IRComponents::C_CanvasFogOfWar *activeFogComponent() {
    const IREntity::EntityId canvas = IRRender::getActiveCanvasEntityOrNull();
    if (canvas == IREntity::kNullEntity)
        return nullptr;
    auto opt = IREntity::getComponentOptional<IRComponents::C_CanvasFogOfWar>(canvas);
    if (!opt.has_value())
        return nullptr;
    return *opt;
}

} // namespace detail

/// Evaluate the active canvas's analytic vision sources at @p worldPosition.
/// An absent fog attachment leaves gameplay unrestricted; an attached fog
/// component with no sources reveals nothing. Gated sources read the snapshot
/// `FOG_REVEAL_EVAL` reads (`selectRevealSnapshot`).
inline float evalActiveVisionReveal(IRMath::vec3 worldPosition) {
    if (auto *fog = detail::activeFogComponent()) {
        IRComponents::FrameDataFogObservers observers;
        IRComponents::FogLosColumnField los;
        selectRevealSnapshot(*fog, observers, los);
        return evalVisionReveal(observers, los, worldPosition);
    }
    return 1.0f;
}

/// The BODY verdict the reveal systems compute, at @p worldPosition on the
/// active canvas: grid VISIBLE cell or circle term, whichever is larger. An
/// absent fog attachment leaves gameplay unrestricted.
inline float evalActiveReveal(
    IRMath::vec3 worldPosition, std::uint32_t channels = IRComponents::kFogChannelDefault
) {
    if (auto *fog = detail::activeFogComponent()) {
        return evalReveal(*fog, worldPosition, channels);
    }
    return 1.0f;
}

/// The position-only FIELD paint verdict at @p worldPosition on the active
/// canvas (the term-off arm). An absent fog attachment leaves gameplay
/// unrestricted: fully revealed, no styled band.
inline RevealSurfaceSample evalActiveRevealSurface(
    IRMath::vec3 worldPosition, std::uint32_t channels = IRComponents::kFogChannelDefault
) {
    if (auto *fog = detail::activeFogComponent()) {
        return evalRevealSurface(*fog, worldPosition, channels);
    }
    return RevealSurfaceSample{1.0f, 0.0f};
}

/// The FIELD paint verdict of a sample on face @p face whose point on the face
/// plane is @p facePoint, column-top term included, on the active canvas. The
/// sample marches from @p facePoint stepped `kFogLosFaceBias` outward and
/// takes its column point (`losColumnPoint`, the route-free form) inward.
inline RevealSurfaceSample evalActiveRevealFace(
    IRMath::vec3 facePoint,
    IRMath::FaceId face,
    std::uint32_t channels = IRComponents::kFogChannelDefault
) {
    if (auto *fog = detail::activeFogComponent()) {
        const IRMath::vec3 sample = facePoint + IRMath::faceOutwardNormal(face) * kFogLosFaceBias;
        return evalRevealSurface(*fog, sample, losColumnPoint(facePoint, face), face, channels);
    }
    return RevealSurfaceSample{1.0f, 0.0f};
}

/// Read the last reveal verdict stored for @p entity. Entities without the
/// governance component are unrestricted.
inline float getEntityReveal(IREntity::EntityId entity) {
    auto revealed = IREntity::getComponentOptional<IRComponents::C_FogRevealed>(entity);
    return revealed.has_value() ? (*revealed)->revealFactor_ : 1.0f;
}

/// Set a single fog cell at world-space voxel column @p (worldX, worldY), any
/// representable column. State values: 0 = unexplored, 128 = explored,
/// 255 = visible.
inline void setCell(int worldX, int worldY, std::uint8_t state) {
    if (auto *fog = detail::activeFogComponent()) {
        fog->setCell(worldX, worldY, state);
    }
}

/// Read the fog state at @p (worldX, worldY): the written state, raised to
/// visible under a live field-tier vision disc. Returns `kFogStateUnexplored`
/// if the active canvas has no fog component or neither applies.
inline std::uint8_t getCell(int worldX, int worldY) {
    if (auto *fog = detail::activeFogComponent()) {
        return fog->getCell(worldX, worldY);
    }
    return IRComponents::kFogStateUnexplored;
}

/// Mark every cell within @p radius (Euclidean distance) of @p (cx, cy) whose
/// mask intersects @p channels as visible. See
/// `C_CanvasFogOfWar::revealRadius` for the contract around the cells that
/// are NOT downgraded.
inline void revealRadius(
    int cx, int cy, int radius, std::uint32_t channels = IRComponents::kFogChannelDefault
) {
    if (auto *fog = detail::activeFogComponent()) {
        fog->revealRadius(cx, cy, radius, channels);
    }
}

/// Author explored memory over the disc of @p radius around @p (cx, cy):
/// every non-VISIBLE cell whose mask intersects @p channels becomes EXPLORED
/// and its exploration time is refreshed; VISIBLE cells are retained. Returns
/// the changed-cell count; 0 without an active fog canvas.
inline int exploreRadius(
    int cx, int cy, int radius, std::uint32_t channels = IRComponents::kFogChannelDefault
) {
    if (auto *fog = detail::activeFogComponent()) {
        return fog->exploreRadius(cx, cy, radius, channels);
    }
    return 0;
}

/// The channel mask of column @p (worldX, worldY); `kFogChannelDefault` for
/// an unset cell and without an active fog canvas.
inline std::uint32_t getCellChannels(int worldX, int worldY) {
    if (auto *fog = detail::activeFogComponent()) {
        return fog->getCellChannels(worldX, worldY);
    }
    return IRComponents::kFogChannelDefault;
}

/// Replace column @p (worldX, worldY)'s channel mask (zero admits no source);
/// the state and its exploration time stand. No-op without an active fog
/// canvas.
inline void setCellChannels(int worldX, int worldY, std::uint32_t channels) {
    if (auto *fog = detail::activeFogComponent()) {
        fog->setCellChannels(worldX, worldY, channels);
    }
}

/// Select the explored-state policy of the active canvas's fog: PERSISTENT
/// keeps EXPLORED memory forever; DECAY returns an EXPLORED cell whose mask
/// intersects @p channels to UNEXPLORED once `now - explored >= durationMs`
/// on the clock `setExploredTimeMs` advances. Initialization-only: accepted
/// before the field holds a cell (or after `clear`), repeating the current
/// settings is harmless, a change after use is refused. A creation restores
/// the same policy when it reopens a save. False and unchanged when refused
/// or without an active fog canvas.
inline bool setExploredPolicy(
    ExploredPolicy policy,
    std::uint64_t durationMs,
    std::uint32_t channels = IRComponents::kFogChannelDefault
) {
    if (auto *fog = detail::activeFogComponent()) {
        return fog->setExploredPolicy(policy, durationMs, channels);
    }
    return false;
}

/// The active canvas's explored-state policy; the defaults without one.
inline ExploredPolicySettings getExploredPolicy() {
    if (auto *fog = detail::activeFogComponent()) {
        return fog->getExploredPolicy();
    }
    return {};
}

/// Advance the fog's monotonic simulation clock (milliseconds, exact integers
/// in `[0, kFogTimeMsMax]`) from a serial phase before the frame's fog readers;
/// DECAY expiry runs here. Equal time is a no-op; a backwards or out-of-range
/// time is refused without mutation. A creation restores its saved epoch
/// before loading cells. False when refused or without an active fog canvas.
inline bool setExploredTimeMs(std::uint64_t nowMs) {
    if (auto *fog = detail::activeFogComponent()) {
        return fog->setExploredTimeMs(nowMs);
    }
    return false;
}

/// The fog's simulation clock; 0 without an active fog canvas.
inline std::uint64_t getExploredTimeMs() {
    if (auto *fog = detail::activeFogComponent()) {
        return fog->getExploredTimeMs();
    }
    return 0;
}

/// Replace the live vision set with a single analytic disc centered at the
/// (fractional) world column @p (cx, cy), @p radius world units. This is the
/// SMOOTH, render-resolution reveal: evaluated per pixel in the fog shader, so
/// the edge is crisp at game resolution, tracks sub-voxel observer motion
/// without grid quantization, and reveals partial voxels at the boundary —
/// distinct from the voxel-grid `revealRadius`. @p edge is the edge softness
/// in world units (default reads as antialiasing). @p observerZ + @p zCostUp
/// + @p zCostDown + @p freeBand add an
/// asymmetric, penalty-free-banded height penalty — see
/// `C_CanvasFogOfWar::addVisionCircle` for the exact effective-distance
/// formula. @p zCostDown < 0 (the default) mirrors @p zCostUp; all-defaults
/// (@p zCostUp 0, @p freeBand 0) is the plain 2D disc. For multiple sources,
/// call `clearVisionCircles` then `addVisionCircle` per source. Combines
/// (with the grid and other circles) via max. Returns the circle's slot (0) or
/// -1 when it was rejected; the slot starts with line of sight off.
inline int setVisionCircle(
    float cx,
    float cy,
    float radius,
    float edge = IRComponents::kFogVisionEdgeDefault,
    float observerZ = 0.0f,
    float zCostUp = 0.0f,
    float zCostDown = IRComponents::kFogVisionZCostMirrorUp,
    float freeBand = 0.0f,
    std::uint32_t channels = IRComponents::kFogChannelDefault
) {
    if (auto *fog = detail::activeFogComponent()) {
        fog->clearVisionCircles();
        return fog->addVisionCircle(
            cx,
            cy,
            radius,
            edge,
            observerZ,
            zCostUp,
            zCostDown,
            freeBand,
            channels
        );
    }
    return -1;
}

/// Append one vision source to the live set. See `setVisionCircle` for disc
/// semantics (including the @p observerZ / @p zCostUp / @p zCostDown /
/// @p freeBand height penalty); use this after `clearVisionCircles` to drive
/// several vision sources in one frame, highest priority first: the first
/// `kMaxFogVisionCircles` are analytic, every later one is field-tier — an XY
/// disc stamped into the world field with no edge softness, height cost, line
/// of sight, channels or explored memory (the contract is at
/// `C_CanvasFogOfWar::addVisionCircle`). Returns the analytic slot — the index
/// `setVisionCircleLineOfSight` takes — or -1 when the source took none
/// (dropped, field-tier, or no active fog canvas).
inline int addVisionCircle(
    float cx,
    float cy,
    float radius,
    float edge = IRComponents::kFogVisionEdgeDefault,
    float observerZ = 0.0f,
    float zCostUp = 0.0f,
    float zCostDown = IRComponents::kFogVisionZCostMirrorUp,
    float freeBand = 0.0f,
    std::uint32_t channels = IRComponents::kFogChannelDefault
) {
    if (auto *fog = detail::activeFogComponent()) {
        return fog->addVisionCircle(
            cx,
            cy,
            radius,
            edge,
            observerZ,
            zCostUp,
            zCostDown,
            freeBand,
            channels
        );
    }
    return -1;
}

/// Gate vision circle @p source by line of sight, the eye @p losEyeHeight world
/// units above its `observerZ`; `kFogVisionLosOff` (any negative height)
/// ungates it. @p losSoftness > 0 grades the verdict over that many world
/// units of clearance above an occluder; `kFogLosHardGate` keeps a step. See
/// `C_CanvasFogOfWar::setVisionCircleLineOfSight` for the slot contract and
/// the occluder model; the RENDER pipeline must carry `FOG_LOS_BUILD`. The
/// per-frame clear-then-add pattern re-enables it every frame.
inline void setVisionCircleLineOfSight(
    int source, float losEyeHeight, float losSoftness = IRComponents::kFogLosHardGate
) {
    if (auto *fog = detail::activeFogComponent()) {
        fog->setVisionCircleLineOfSight(source, losEyeHeight, losSoftness);
    }
}

/// Cap vision circle @p source by an upward ceiling @p ceilingHeight world
/// units above its `observerZ`, graded over @p fadeHeight units; a negative
/// height (`kFogVisionCeilingOff`) disables it. The slot contract and the
/// composition are at `C_CanvasFogOfWar::setVisionCircleCeiling`; the
/// per-frame clear-then-add pattern re-authors it every frame.
inline void setVisionCircleCeiling(int source, float ceilingHeight, float fadeHeight = 0.0f) {
    if (auto *fog = detail::activeFogComponent()) {
        fog->setVisionCircleCeiling(source, ceilingHeight, fadeHeight);
    }
}

/// The stored ceiling of vision circle @p source; disabled without an active
/// fog canvas.
inline IRComponents::FogVisionCeiling visionCircleCeiling(int source) {
    if (auto *fog = detail::activeFogComponent()) {
        return fog->visionCircleCeiling(source);
    }
    return {};
}

/// Enable the active canvas's reveal-surface treatment (the dissolve and
/// cap tone of a partial ceiling or line-of-sight cut on FIELD samples);
/// `C_CanvasFogOfWar::setRevealSurfaceTreatment` has the contract.
inline void
setRevealSurfaceTreatment(float dissolveDensity, float capTone = IRComponents::kFogCutTone) {
    if (auto *fog = detail::activeFogComponent()) {
        fog->setRevealSurfaceTreatment(dissolveDensity, capTone);
    }
}

inline void clearRevealSurfaceTreatment() {
    if (auto *fog = detail::activeFogComponent()) {
        fog->clearRevealSurfaceTreatment();
    }
}

/// The active canvas's stored treatment; disabled without an active fog canvas.
inline IRComponents::FogRevealSurfaceTreatment revealSurfaceTreatment() {
    if (auto *fog = detail::activeFogComponent()) {
        return fog->revealSurfaceTreatment();
    }
    return {};
}

inline void setRevealSurfacePhase(float phase) {
    if (auto *fog = detail::activeFogComponent()) {
        fog->setRevealSurfacePhase(phase);
    }
}

inline float revealSurfacePhase() {
    if (auto *fog = detail::activeFogComponent()) {
        return fog->revealSurfacePhase();
    }
    return 0.0f;
}

/// Whether @p to is visible from the eye @p from under the line-of-sight model
/// (the exact segment march of `component_canvas_fog_of_war.hpp`, with @p to
/// lifted onto its column's top plane when it sits below it), over the active
/// canvas's current occluders at the frame's raster lattice. The query's
/// field is anchored with the fog window the last gather uploaded, as
/// `FOG_LOS_BUILD` anchors the built one. True without an active fog canvas,
/// when @p to shares @p from's half-cell, and when @p to lies outside that
/// field.
///
/// Cost: rebuilds a 2 MiB column view from every live pool voxel and flagged
/// shape on each call, then one lattice walk. A caller issuing many queries
/// against the same occluders captures a `LineOfSightView` once
/// (`captureLineOfSight`) and queries that instead. Needs no registered vision
/// circle, and agrees with the built field and with a view captured on the
/// same occluders.
inline bool lineOfSight(IRMath::vec3 from, IRMath::vec3 to) {
    using IRComponents::FogLosColumnField;
    auto *fog = detail::activeFogComponent();
    if (fog == nullptr) {
        return true;
    }
    const IRMath::ivec2 fieldMin = fog->losFieldMinForLiveWindow();
    if (!FogLosColumnField::cellInField(
            IRMath::ivec2(FogLosColumnField::halfCellOf(to.x), FogLosColumnField::halfCellOf(to.y)),
            fieldMin
        )) {
        return true;
    }
    const IREntity::EntityId canvas = IRRender::getActiveCanvasEntity();
    auto pool = IREntity::getComponentOptional<IRComponents::C_VoxelPool>(canvas);
    if (!pool.has_value()) {
        return true;
    }
    if (fog->losQueryColumnTops_.size() != IRComponents::kFogLosFieldFloatCount) {
        fog->losQueryColumnTops_.assign(
            IRComponents::kFogLosFieldFloatCount,
            IRComponents::kFogLosColumnEmpty
        );
    }
    rasterizeLosColumns(**pool, canvas, activeLosRasterFrame(), fieldMin, fog->losQueryColumnTops_);
    return losPointVisible(FogLosColumnField{fog->losQueryColumnTops_.data(), fieldMin}, from, to);
}

/// Capture the active canvas's current occluders into @p view at the frame's
/// raster lattice and the field `lineOfSight` would anchor now, resolving the
/// canvas, fog and pool once; `LineOfSightView::visible` then answers with
/// `lineOfSight`'s verdicts for those occluders at one lattice walk per query.
/// Without an active fog canvas or a voxel pool the view is reset to empty and
/// answers true. The snapshot answers for the canvas active at capture even
/// after the active canvas switches. Main thread only: the rasterize traverses
/// the pool and the archetype graph.
inline void captureLineOfSight(LineOfSightView &view) {
    IR_ASSERT_MAIN_THREAD();
    auto *fog = detail::activeFogComponent();
    if (fog == nullptr) {
        view.reset();
        return;
    }
    const IREntity::EntityId canvas = IRRender::getActiveCanvasEntity();
    auto pool = IREntity::getComponentOptional<IRComponents::C_VoxelPool>(canvas);
    if (!pool.has_value()) {
        view.reset();
        return;
    }
    view.capture(**pool, canvas, activeLosRasterFrame(), fog->losFieldMinForLiveWindow());
}

/// Drop every live vision source, analytic and field-tier → grid-only fog.
inline void clearVisionCircles() {
    if (auto *fog = detail::activeFogComponent()) {
        fog->clearVisionCircles();
    }
}

/// Write @p color, normalized per channel, into @p observers as the unexplored
/// anchor FOG_TO_TRIXEL reads. Every other member of the payload is untouched.
inline void
setUnexploredColor(IRComponents::FrameDataFogObservers &observers, IRMath::Color color) {
    observers.unexploredColor_ = IRMath::colorToVec4(color);
}

/// Set the colour FOG_TO_TRIXEL paints fully unexplored matter with (default
/// opaque black). Partially revealed pixels and the rim fade blend from it, so
/// a non-black value separates painted-hidden matter from an empty background.
inline void setUnexploredColor(IRMath::Color color) {
    if (auto *fog = detail::activeFogComponent()) {
        setUnexploredColor(fog->observers_, color);
    }
}

/// Reset every cell to `kFogStateUnexplored`. With a persistence root set,
/// this also deletes the saved fog files under it.
inline void clear() {
    if (auto *fog = detail::activeFogComponent()) {
        fog->clearAll();
    }
}

/// Persist the active canvas's fog under @p saveRoot (one region file per
/// 512×512 columns; docs/design/fog-of-war-world-field.md D4): cells, channel
/// masks and exploration times load on first touch and save through
/// `flushToDisk`. False without an active fog canvas, for an empty root, or
/// once the field holds any cell — set it after `attachToCanvas(canvas, 0)`,
/// `setExploredPolicy` and the restored `setExploredTimeMs`, before the first
/// reveal. Accepting a root makes the next gather re-upload the whole window,
/// so saved state reaches the texture even when frames rendered first.
/// Destruction never saves.
inline bool setPersistenceRoot(std::string saveRoot) {
    auto *fog = detail::activeFogComponent();
    if (fog == nullptr) {
        return false;
    }
    std::optional<IRWorld::FieldChunkDiskPersistence> persistence =
        createFieldPersistence(std::move(saveRoot));
    if (!persistence.has_value() || !fog->field_->setPersistence(std::move(*persistence))) {
        return false;
    }
    fog->windowOrigin_.reset();
    return true;
}

/// Save every changed region of the active canvas's persisted fog; returns
/// the number of region files written. 0 without an active fog canvas or a
/// persistence root.
inline int flushToDisk() {
    if (auto *fog = detail::activeFogComponent()) {
        return fog->field_->flush();
    }
    return 0;
}

/// Resident counts, plus region probes, loads, saves and evictions since the
/// previous call. Empty without an active fog canvas.
inline WorldFieldStats fieldStats() {
    if (auto *fog = detail::activeFogComponent()) {
        return fog->field_->stats();
    }
    return {};
}

/// Edge of the active canvas's fog window texture in columns; 0 without an
/// active fog canvas.
inline int windowEdge() {
    if (auto *fog = detail::activeFogComponent()) {
        return fog->windowEdge_;
    }
    return 0;
}

/// The window texel @p fog's texture currently holds for world column
/// @p cell, read back from the GPU; nullopt before the first gather or when
/// the column is outside the window. One single-texel readback: for probes
/// and tests, never per frame.
inline std::optional<FogWindowTexel>
readWindowTexel(const IRComponents::C_CanvasFogOfWar &fog, IRMath::ivec2 cell) {
    if (!fog.windowOrigin_.has_value()) {
        return std::nullopt;
    }
    const IRMath::ivec2 relative = cell - *fog.windowOrigin_;
    if (relative.x < 0 || relative.x >= fog.windowEdge_ || relative.y < 0 ||
        relative.y >= fog.windowEdge_) {
        return std::nullopt;
    }
    FogWindowTexel texel{};
    const IRMath::ivec2 address = detail::windowTexel(cell, fog.windowEdge_);
    fog.getTexture()->getSubImage2D(
        address.x,
        address.y,
        1,
        1,
        IRRender::PixelDataFormat::RG_INTEGER,
        IRRender::PixelDataType::UINT32,
        &texel
    );
    return texel;
}

/// The field column at texel (0, 0) of the window the active canvas's fog
/// texture currently shows; nullopt without an active fog canvas or before
/// the first gather.
inline std::optional<IRMath::ivec2> windowOrigin() {
    if (auto *fog = detail::activeFogComponent()) {
        return fog->windowOrigin_;
    }
    return std::nullopt;
}

/// Attach both components FOG_TO_TRIXEL's archetype requires to @p canvas:
/// C_TrixelCanvasRenderBehavior (added only if absent, preserving any prior
/// customized behavior component) and a fresh C_CanvasFogOfWar whose window
/// is sized for @p canvas's trixel footprint (logged once as `FOG-WINDOW`,
/// with a warning when the cap leaves the periphery over-fogged).
/// FOG_TO_TRIXEL silently no-ops on a canvas missing either, so co-attaching
/// here removes that footgun from call sites. @p revealRadius > 0 also reveals
/// an origin-centered disc of that radius on @p canvas (up to
/// `kFogRevealRadiusMax`); 0 (default) attaches only, leaving the grid
/// unexplored. A persistent creation attaches with 0, calls
/// `setPersistenceRoot`, then reveals: a reveal here would make the root
/// refuse.
inline void attachToCanvas(IREntity::EntityId canvas, int revealRadius = 0) {
    if (!IREntity::getComponentOptional<IRComponents::C_TrixelCanvasRenderBehavior>(canvas)
             .has_value())
        IREntity::setComponent(canvas, IRComponents::C_TrixelCanvasRenderBehavior{});
    IRMath::ivec2 canvasSize(IRRender::getMainCanvasSizeTrixels());
    if (auto textures =
            IREntity::getComponentOptional<IRComponents::C_TriangleCanvasTextures>(canvas)) {
        canvasSize = (*textures)->size_;
    }
    const int edge = detail::windowEdgeForCanvas(canvasSize);
    const int uncapped = detail::windowEdgeUncapped(canvasSize);
    IR_LOG_INFO(
        "FOG-WINDOW edge={} canvas={}x{} coveredRadius={}",
        edge,
        canvasSize.x,
        canvasSize.y,
        detail::windowCoveredRadius(edge)
    );
    if (uncapped > edge) {
        IR_LOG_WARN(
            "Fog window for a {}x{} canvas wants edge {} but is capped at {}: columns beyond "
            "a Chebyshev radius of {} from the view centre read unexplored",
            canvasSize.x,
            canvasSize.y,
            uncapped,
            edge,
            detail::windowCoveredRadius(edge)
        );
    }
    IREntity::setComponent(canvas, IRComponents::C_CanvasFogOfWar{canvasSize});
    if (revealRadius > 0) {
        if (auto opt = IREntity::getComponentOptional<IRComponents::C_CanvasFogOfWar>(canvas))
            (*opt)->revealRadius(0, 0, revealRadius);
    }
}

/// Whole-body fog governance is restricted to the active grid canvas.
inline bool entityRevealGovernanceSupportsActiveCanvas(IREntity::EntityId entity) {
    auto setOpt = IREntity::getComponentOptional<IRComponents::C_VoxelSetNew>(entity);
    const IREntity::EntityId activeCanvas = IRRender::getActiveCanvasEntityOrNull();
    if (setOpt.has_value()) {
        const IREntity::EntityId canvas = (*setOpt)->canvasEntity_ == IREntity::kNullEntity
                                              ? activeCanvas
                                              : (*setOpt)->canvasEntity_;
        if (activeCanvas != IREntity::kNullEntity && canvas != activeCanvas) {
            return false;
        }
    }
    auto shapeOpt = IREntity::getComponentOptional<IRComponents::C_ShapeDescriptor>(entity);
    if (shapeOpt.has_value()) {
        const IREntity::EntityId canvas = (*shapeOpt)->canvasEntity_ == IREntity::kNullEntity
                                              ? activeCanvas
                                              : (*shapeOpt)->canvasEntity_;
        if (activeCanvas != IREntity::kNullEntity && canvas != activeCanvas) {
            return false;
        }
    }
    return true;
}

/// The class @p entity currently reads as. EXEMPT and FIELD are their
/// markers; everything else is BODY, which is also the class an untagged
/// set becomes once adopted.
inline FogSubjectClass subjectClass(IREntity::EntityId entity) {
    if (IREntity::getComponentOptional<IRComponents::C_FogExempt>(entity).has_value()) {
        return FogSubjectClass::EXEMPT;
    }
    if (IREntity::getComponentOptional<IRComponents::C_FogField>(entity).has_value()) {
        return FogSubjectClass::FIELD;
    }
    return FogSubjectClass::BODY;
}

inline void
restoreHideRouteState(IREntity::EntityId entity, IRComponents::C_FogRevealed &revealed) {
    revealed.ghostHeld_ = false;
    if (auto voxelSet = IREntity::getComponentOptional<IRComponents::C_VoxelSetNew>(entity)) {
        (*voxelSet)->ghostHeld_ = false;
        const IREntity::EntityId activeCanvas = IRRender::getActiveCanvasEntityOrNull();
        const IREntity::EntityId canvas = (*voxelSet)->canvasEntity_ == IREntity::kNullEntity
                                              ? activeCanvas
                                              : (*voxelSet)->canvasEntity_;
        if (IRComponents::C_VoxelPool *pool = IRPrefab::VoxelPool::detail::poolForCanvas(canvas)) {
            const std::size_t start = (*voxelSet)->voxelStartIdx_;
            const std::size_t count = static_cast<std::size_t>((*voxelSet)->allocatedVoxels_);
            if ((*voxelSet)->masksActive()) {
                pool->resyncActiveMaskFromColors(start, count);
            } else {
                pool->clearActiveMaskRange(start, count);
            }
        }
    }
    if (auto shape = IREntity::getComponentOptional<IRComponents::C_ShapeDescriptor>(entity)) {
        (*shape)->flags_ &= ~IRMath::SDF::SHAPE_FLAG_FOG_GHOST;
        if (revealed.shown_) {
            (*shape)->flags_ &= ~IRRender::SHAPE_FLAG_FOG_HIDDEN;
        } else {
            (*shape)->flags_ |= IRRender::SHAPE_FLAG_FOG_HIDDEN;
        }
        (*shape)->fogBodyFactor_ = quantizeRevealFactor(revealed.revealFactor_);
    }
    if (auto canvas = IREntity::getComponentOptional<IRComponents::C_EntityCanvas>(entity)) {
        (*canvas)->fogGhost_ = false;
        (*canvas)->fogHidden_ = !revealed.shown_;
        (*canvas)->fogRevealFactor_ = revealed.revealFactor_;
    }
}

inline bool setHiddenPolicy(IREntity::EntityId entity, IRComponents::FogHiddenPolicy policy) {
    auto revealed = IREntity::getComponentOptional<IRComponents::C_FogRevealed>(entity);
    if (!revealed.has_value()) {
        return false;
    }
    // The subject's own fog inputs arm no gated pass; a static subject is
    // evaluated again as a settling row.
    IRPrefab::Static::resettle(entity);
    if (policy == IRComponents::FogHiddenPolicy::GHOST) {
        if (!IREntity::getComponentOptional<IRComponents::C_FogGhost>(entity).has_value()) {
            IREntity::setComponent(entity, IRComponents::C_FogGhost{});
        }
        return true;
    }
    restoreHideRouteState(entity, **revealed);
    IREntity::removeComponent<IRComponents::C_FogGhost>(entity);
    return true;
}

/// Force or release a subject's reveal verdict. Returns false when the entity
/// is not a BODY subject. Assigning `C_FogRevealed::override_` directly on a
/// settled static entity is only read by the next armed fog pass.
inline bool setOverride(IREntity::EntityId entity, IRComponents::FogOverride override) {
    auto revealed = IREntity::getComponentOptional<IRComponents::C_FogRevealed>(entity);
    if (!revealed.has_value()) {
        return false;
    }
    (*revealed)->override_ = override;
    IRPrefab::Static::resettle(entity);
    return true;
}

/// Set the vision channels a subject is revealed on. Returns false when the
/// entity is not a BODY subject. The same raw-write caveat as `setOverride`.
inline bool setChannels(IREntity::EntityId entity, std::uint32_t channels) {
    auto revealed = IREntity::getComponentOptional<IRComponents::C_FogRevealed>(entity);
    if (!revealed.has_value()) {
        return false;
    }
    (*revealed)->channels_ = channels;
    IRPrefab::Static::resettle(entity);
    return true;
}

inline IRComponents::FogHiddenPolicy hiddenPolicy(IREntity::EntityId entity) {
    return IREntity::getComponentOptional<IRComponents::C_FogGhost>(entity).has_value()
               ? IRComponents::FogHiddenPolicy::GHOST
               : IRComponents::FogHiddenPolicy::HIDE;
}

/// Classify @p entity synchronously. BODY stamps the carrier with factor 0,
/// hides the subject and attaches `C_FogRevealed`, so an entity outside every
/// source cannot flash before its first eval. FIELD clears the BODY carrier
/// and restores rendering. EXEMPT pins every raster carrier at 255. Each class removes
/// the other two classes' markers and state, so a call on an already-classed
/// entity is a reclassification.
inline void setSubjectClass(IREntity::EntityId entity, FogSubjectClass subjectClass) {
    using IRComponents::C_FogExempt;
    // Queued before the class change so every return path below is covered.
    IRPrefab::Static::resettle(entity);
    using IRComponents::C_FogField;
    using IRComponents::C_FogGhost;
    using IRComponents::C_FogRevealed;
    auto setOpt = IREntity::getComponentOptional<IRComponents::C_VoxelSetNew>(entity);
    auto shapeOpt = IREntity::getComponentOptional<IRComponents::C_ShapeDescriptor>(entity);
    auto canvasOpt = IREntity::getComponentOptional<IRComponents::C_EntityCanvas>(entity);
    IREntity::EntityId canvas = IREntity::kNullEntity;
    std::size_t rangeStart = 0;
    std::size_t rangeCount = 0;
    bool setRenders = false;
    const bool combinedCanvasOwner = setOpt.has_value() && canvasOpt.has_value() &&
                                     (*setOpt)->canvasEntity_ == (*canvasOpt)->canvasEntity_;
    if (setOpt.has_value()) {
        IRComponents::C_VoxelSetNew *voxelSet = *setOpt;
        voxelSet->ghostHeld_ = false;
        const IREntity::EntityId activeCanvas = IRRender::getActiveCanvasEntityOrNull();
        canvas = voxelSet->canvasEntity_ == IREntity::kNullEntity ? activeCanvas
                                                                  : voxelSet->canvasEntity_;
        IR_ASSERT(
            combinedCanvasOwner || activeCanvas == IREntity::kNullEntity || canvas == activeCanvas,
            "fog subject classes support the active grid canvas or its detached owner"
        );
        IRComponents::C_VoxelPool *pool = IRPrefab::VoxelPool::detail::poolForCanvas(canvas);
        if (pool != nullptr && !combinedCanvasOwner) {
            rangeStart = voxelSet->voxelStartIdx_;
            rangeCount = static_cast<std::size_t>(voxelSet->allocatedVoxels_);
            switch (subjectClass) {
            case FogSubjectClass::BODY:
                stampBodyCarrier(*pool, *voxelSet, true, 0);
                break;
            case FogSubjectClass::FIELD:
                stampBodyCarrier(*pool, *voxelSet, false);
                break;
            case FogSubjectClass::EXEMPT:
                stampBodyCarrier(*pool, *voxelSet, true, 255);
                break;
            }
            voxelSet->visible_ = subjectClass != FogSubjectClass::BODY;
            setRenders = voxelSet->masksActive();
        }
    }
    if (shapeOpt.has_value()) {
        IRComponents::C_ShapeDescriptor &shape = **shapeOpt;
        const IREntity::EntityId activeCanvas = IRRender::getActiveCanvasEntityOrNull();
        const IREntity::EntityId shapeCanvas =
            shape.canvasEntity_ == IREntity::kNullEntity ? activeCanvas : shape.canvasEntity_;
        IR_ASSERT(
            activeCanvas == IREntity::kNullEntity || shapeCanvas == activeCanvas,
            "fog subject classes currently support only the active grid canvas"
        );
        shape.flags_ &= ~IRRender::SHAPE_FLAG_FOG_HIDDEN;
        shape.flags_ &= ~IRRender::SHAPE_FLAG_FOG_BODY;
        shape.flags_ &= ~IRMath::SDF::SHAPE_FLAG_FOG_GHOST;
        if (subjectClass == FogSubjectClass::BODY) {
            shape.flags_ |= IRRender::SHAPE_FLAG_FOG_BODY;
            shape.flags_ |= IRRender::SHAPE_FLAG_FOG_HIDDEN;
            shape.fogBodyFactor_ = 0;
        } else if (subjectClass == FogSubjectClass::EXEMPT) {
            shape.flags_ |= IRRender::SHAPE_FLAG_FOG_BODY;
            shape.fogBodyFactor_ = 255;
        } else {
            shape.fogBodyFactor_ = 0;
        }
    }
    if (canvasOpt.has_value()) {
        IRComponents::C_EntityCanvas &entityCanvas = **canvasOpt;
        const bool detached = IREntity::getComponentOptional<IRComponents::C_DetachedCanvas>(
                                  entityCanvas.canvasEntity_
        )
                                  .has_value();
        if (!entityCanvas.screenLocked_ && detached) {
            entityCanvas.fogRevealFactor_ = subjectClass == FogSubjectClass::BODY ? 0.0f : 1.0f;
            entityCanvas.fogHidden_ = subjectClass == FogSubjectClass::BODY;
            entityCanvas.fogGhost_ = false;
            stampCanvasBodyCarrier(
                entityCanvas,
                subjectClass != FogSubjectClass::FIELD,
                subjectClass == FogSubjectClass::EXEMPT ? 255u : 0u
            );
        }
    } else if (
        !setOpt.has_value() && !shapeOpt.has_value() && subjectClass == FogSubjectClass::BODY
    ) {
        return;
    }

    // Structural component changes migrate the entity's archetype, so they
    // stay last: every access through the voxel-set pointer is above.
    C_FogRevealed freshRevealed{};
    bool hadRevealed = false;
    const bool hadGhost = IREntity::getComponentOptional<C_FogGhost>(entity).has_value();
    if (const auto revealed = IREntity::getComponentOptional<C_FogRevealed>(entity);
        revealed.has_value()) {
        hadRevealed = true;
        freshRevealed.override_ = (*revealed)->override_;
        freshRevealed.channels_ = (*revealed)->channels_;
    }
    if (subjectClass == FogSubjectClass::BODY) {
        if (rangeCount > 0) {
            IRPrefab::VoxelPool::markRangeInactive(rangeStart, rangeCount, canvas);
        }
        IREntity::removeComponent<C_FogField>(entity);
        IREntity::removeComponent<C_FogExempt>(entity);
        IREntity::setComponent(entity, freshRevealed);
        if (hadGhost) {
            IREntity::setComponent(entity, C_FogGhost{});
        }
        return;
    }
    // A set its LOD band hides stays masked off; the LOD gate restores it.
    if (hadRevealed && setRenders && rangeCount > 0) {
        IRPrefab::VoxelPool::resyncRangeFromColors(rangeStart, rangeCount, canvas);
    }
    IREntity::removeComponent<C_FogGhost>(entity);
    IREntity::removeComponent<C_FogRevealed>(entity);
    if (subjectClass == FogSubjectClass::FIELD) {
        IREntity::removeComponent<C_FogExempt>(entity);
        IREntity::setComponent(entity, C_FogField{});
        return;
    }
    IREntity::removeComponent<C_FogField>(entity);
    IREntity::setComponent(entity, C_FogExempt{});
}

/// Synchronous BODY adoption (`governed`), or the explicit FIELD tag
/// (`!governed`). A missing voxel set and shape makes the BODY form a no-op.
inline void setEntityRevealGoverned(IREntity::EntityId entity, bool governed = true) {
    setSubjectClass(entity, governed ? FogSubjectClass::BODY : FogSubjectClass::FIELD);
}

} // namespace IRPrefab::Fog

#endif /* IR_PREFAB_FOG_OF_WAR_H */
