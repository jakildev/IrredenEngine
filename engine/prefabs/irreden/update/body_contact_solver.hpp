#ifndef IR_PREFAB_BODY_CONTACT_SOLVER_H
#define IR_PREFAB_BODY_CONTACT_SOLVER_H

// IRPrefab::Collision::BodyContactSolver — one tick of body-against-body
// response (docs/design/collision-body-response.md). Plain data in, plain
// data out: COLLISION_RESPONSE gathers the bodies and writes them back.
// +z is down, so a body's support is below it at a larger z.

#include <irreden/ir_entity.hpp>
#include <irreden/ir_job.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/spatial/collider_grid.hpp>
#include <irreden/update/collision_tolerance.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <numeric>
#include <tuple>
#include <vector>

namespace IRPrefab::Collision {

// One body for one tick. Translations are world-space.
struct ContactBody {
    IREntity::EntityId entity_ = IREntity::kNullEntity;
    // Where the tick started, where integration put the body, and where the
    // floor and the solids then let it go.
    IRMath::vec3 start_{0.0f};
    IRMath::vec3 integrated_{0.0f};
    IRMath::vec3 end_{0.0f};
    // The velocity that integrated the body, and its velocity after the floor
    // and the solids.
    IRMath::vec3 integratedVelocity_{0.0f};
    IRMath::vec3 velocity_{0.0f};
    IRMath::vec3 halfExtents_{0.5f};
    IRMath::vec3 centerOffset_{0.0f};
    std::uint32_t layer_ = 0u;
    std::uint32_t mask_ = 0u;
    float restitution_ = 0.0f;
    float friction_ = 0.0f;
    float restSpeed_ = 0.0f;
    bool restOnSupport_ = true;
    bool resting_ = false;
    // Held up by the floor, a solid or a supported body: nothing pushes it
    // further down this tick.
    bool supported_ = false;
    // Not integrated this tick: asleep, or of a cadence class that is not due.
    // It takes velocity from a hit and is never moved.
    bool fixed_ = false;
    // Its path to `end_` may not be clear of the floor and the solids.
    bool checkObstacles_ = false;
    // The caller's own index of the body.
    std::uint32_t row_ = 0u;

    // Result.
    IRMath::vec3 position_{0.0f};
    bool repaired_ = false;
};

enum class BodyContactKind : std::uint8_t {
    NONE,
    // Open overlap at the start of the tick; placed by the repair if it
    // still overlaps at the end.
    OPEN,
    // Faces meet while closing.
    HIT,
    // Faces touch at the final positions without closing.
    HELD,
    // The repair put one body on a face of the other.
    REPAIR,
};

// Two eligible bodies, `a_ < b_` in the solver's canonical order.
struct BodyPair {
    std::uint32_t a_ = 0u;
    std::uint32_t b_ = 0u;
    BodyContactKind kind_ = BodyContactKind::NONE;
    int axis_ = 0;
    // The side of `a_` that `b_` is on along `axis_`.
    int side_ = 0;
    // First contact, as a fraction of the tick, and how far the pair closes
    // along `axis_` over the whole tick. Set on a HIT.
    float time_ = 0.0f;
    float closing_ = 0.0f;
    float tol_ = 0.0f;
    // A HIT met at the pair's shared stopping point, so it exchanges velocity.
    bool active_ = false;
};

struct BodyContactCounts {
    std::uint64_t bodies_ = 0;
    // Swept pair evaluations, one per nearby eligible pair.
    std::uint64_t pairs_ = 0;
    std::uint64_t hits_ = 0;
    std::uint64_t repairs_ = 0;
    // Placed bodies the repair tested a body against.
    std::uint64_t repairTests_ = 0;
};

// The world around the bodies, for a caller with neither floor nor solids.
struct NoBodyObstacles {
    // Sends `body` along its integrated x and y again with its z held at
    // `z`, writing `end_`, `velocity_` and `checkObstacles_`.
    void resolveHeldAt(ContactBody &body, float z) {
        body.end_ = IRMath::vec3(body.integrated_.x, body.integrated_.y, z);
        body.velocity_ = IRMath::vec3(body.integratedVelocity_.x, body.integratedVelocity_.y, 0.0f);
    }
    // The nearest z at or above `z` where `body`, at its position's x and y,
    // is clear of every obstacle.
    float clearZ(const ContactBody &, float z) {
        return z;
    }
};

// A pair responds when each mask selects the other's layer. The caller passes
// only solid bodies that opted in.
inline bool bodiesEligible(
    std::uint32_t layerA, std::uint32_t maskA, std::uint32_t layerB, std::uint32_t maskB
) {
    return (maskA & layerB) != 0u && (maskB & layerA) != 0u;
}

class BodyContactSolver {
  public:
    float tolUlps_ = IRSystem::kCollisionContactTolUlps;
    IRJob::ParallelTuning tuning_{
        .minItemsToParallelize_ = 512, .minChunk_ = 128, .tasksPerWorker_ = 4
    };

    // Resolves `bodies` against each other for one tick and reorders them
    // canonically: `pairs()` indexes the reordered vector. Main thread only.
    template <typename Obstacles>
    void solve(std::vector<ContactBody> &bodies, Obstacles &obstacles) {
        m_counts = BodyContactCounts{};
        m_counts.bodies_ = bodies.size();
        m_bodies = &bodies;
        sortCanonically();
        findPairs();
        linkPairs();
        holdSupported(obstacles);
        classifyPairs();
        alignHeldFaces();
        advance();
        exchangeVelocities();
        repair(obstacles);
        markHeld();
        m_bodies = nullptr;
    }

    const std::vector<BodyPair> &pairs() const {
        return m_pairs;
    }

    const BodyContactCounts &counts() const {
        return m_counts;
    }

    // Whether the boxes of `a` and `b` overlap by more than the rounding
    // allowance at their final positions.
    bool overlapAtEnd(const ContactBody &a, const ContactBody &b) const {
        return openOverlap(boxAt(a, a.position_), boxAt(b, b.position_), pairTolerance(a, b));
    }

  private:
    using Box = IRPrefab::Spatial::ColliderBox;

    static constexpr int kAxisOrder[3] = {2, 0, 1};
    static constexpr std::uint32_t kNoComponent = std::numeric_limits<std::uint32_t>::max();

    struct Delta {
        IRMath::vec3 velocity_{0.0f};
        // Contacts on each face (axis * 2, +1 for the positive side), and all.
        std::uint32_t faces_[6] = {};
        std::uint32_t contacts_ = 0u;
        std::uint32_t restContacts_ = 0u;
        // The support a soft landing came to rest on.
        std::uint32_t restPair_ = 0u;
    };

    struct PairWorker {
        std::vector<IRPrefab::Spatial::ColliderHit> hits_;
        std::vector<BodyPair> pairs_;
    };

    struct Blocker {
        float top_;
        float bottom_;
        std::uint32_t body_;
    };

    std::vector<ContactBody> *m_bodies = nullptr;
    std::vector<BodyPair> m_pairs;
    // Pairs of body `i`: m_links[m_linkStarts[i] .. m_linkStarts[i + 1]).
    std::vector<std::uint32_t> m_linkStarts;
    std::vector<std::uint32_t> m_links;
    std::vector<std::uint32_t> m_cursors;
    std::vector<std::uint32_t> m_parents;
    std::vector<float> m_times;
    std::vector<Delta> m_deltas;
    std::vector<std::uint32_t> m_held;
    std::vector<std::uint32_t> m_order;
    std::vector<ContactBody> m_sorted;
    std::vector<std::uint8_t> m_isPlaced;
    std::vector<std::uint32_t> m_tested;
    std::vector<Blocker> m_blockers;
    std::vector<PairWorker> m_workers;
    IRPrefab::Spatial::ColliderGrid m_grid;
    // The bodies a repair places, filed by x and y alone.
    IRPrefab::Spatial::ColliderGrid m_columns;
    std::vector<IRPrefab::Spatial::ColliderHit> m_columnHits;
    BodyContactCounts m_counts;

    static Box boxAt(const ContactBody &body, IRMath::vec3 translation) {
        const IRMath::vec3 center = translation + body.centerOffset_;
        return Box{center - body.halfExtents_, center + body.halfExtents_};
    }

    static Box joined(const Box &a, const Box &b) {
        return Box{IRMath::min(a.min_, b.min_), IRMath::max(a.max_, b.max_)};
    }

    static float nearOffsetZ(const ContactBody &body) {
        return (body.centerOffset_ + body.halfExtents_).z;
    }

    static float magnitudeOf(const ContactBody &body) {
        using IRSystem::detail::maxAbsComponent;
        return IRMath::max(
                   maxAbsComponent(body.start_),
                   IRMath::max(maxAbsComponent(body.integrated_), maxAbsComponent(body.end_))
               ) +
               maxAbsComponent(body.centerOffset_) + maxAbsComponent(body.halfExtents_);
    }

    float pairTolerance(const ContactBody &a, const ContactBody &b) const {
        return IRSystem::detail::collisionContactTolerance(
            IRMath::max(
                IRMath::max(magnitudeOf(a), magnitudeOf(b)),
                IRMath::max(
                    IRSystem::detail::maxAbsComponent(a.position_),
                    IRSystem::detail::maxAbsComponent(b.position_)
                )
            ),
            tolUlps_
        );
    }

    // Distance between the boxes along `axis`: negative is how deep they
    // overlap on it.
    static float gapOn(const Box &a, const Box &b, int axis) {
        return IRMath::max(b.min_[axis] - a.max_[axis], a.min_[axis] - b.max_[axis]);
    }

    static bool openOverlap(const Box &a, const Box &b, float tol) {
        return gapOn(a, b, 0) < -tol && gapOn(a, b, 1) < -tol && gapOn(a, b, 2) < -tol;
    }

    static bool overlapsAcross(const Box &a, const Box &b, int axis, float tol) {
        return gapOn(a, b, (axis + 1) % 3) < -tol && gapOn(a, b, (axis + 2) % 3) < -tol;
    }

    static bool stationary(const ContactBody &body) {
        return body.start_ == body.end_;
    }

    // Orders the bodies by what they are and where they are, lowest first, so
    // nothing after this depends on entity or archetype order. The entity id
    // splits only bodies that are equal in every other way.
    void sortCanonically() {
        std::vector<ContactBody> &bodies = *m_bodies;
        m_order.resize(bodies.size());
        std::iota(m_order.begin(), m_order.end(), 0u);
        std::sort(m_order.begin(), m_order.end(), [&](std::uint32_t left, std::uint32_t right) {
            const ContactBody &a = bodies[left];
            const ContactBody &b = bodies[right];
            const float bottomA = a.start_.z + nearOffsetZ(a);
            const float bottomB = b.start_.z + nearOffsetZ(b);
            if (bottomA != bottomB) {
                return bottomA > bottomB;
            }
            const auto less = [](IRMath::vec3 first, IRMath::vec3 second, bool &decided) {
                for (int axis = 0; axis < 3; ++axis) {
                    if (first[axis] != second[axis]) {
                        decided = true;
                        return first[axis] < second[axis];
                    }
                }
                return false;
            };
            bool decided = false;
            for (const auto member :
                 {&ContactBody::start_,
                  &ContactBody::integrated_,
                  &ContactBody::end_,
                  &ContactBody::integratedVelocity_,
                  &ContactBody::velocity_,
                  &ContactBody::halfExtents_,
                  &ContactBody::centerOffset_}) {
                const bool before = less(a.*member, b.*member, decided);
                if (decided) {
                    return before;
                }
            }
            const auto settings = [](const ContactBody &body) {
                return std::tie(
                    body.restitution_,
                    body.friction_,
                    body.restSpeed_,
                    body.layer_,
                    body.mask_,
                    body.restOnSupport_,
                    body.resting_,
                    body.supported_,
                    body.fixed_,
                    body.entity_
                );
            };
            return settings(a) < settings(b);
        });
        m_sorted.clear();
        for (const std::uint32_t index : m_order) {
            m_sorted.push_back(bodies[index]);
        }
        bodies.swap(m_sorted);
        for (ContactBody &body : bodies) {
            body.repaired_ = false;
            body.position_ = body.end_;
            // A body pressed onto its support each tick is not falling: its
            // start is off the face only by the rounding of the integration.
            if (body.supported_ &&
                IRMath::abs(body.start_.z - body.end_.z) <=
                    IRSystem::detail::collisionContactTolerance(magnitudeOf(body), tolUlps_)) {
                body.start_.z = body.end_.z;
            }
        }
    }

    void findPairs() {
        std::vector<ContactBody> &bodies = *m_bodies;
        m_pairs.clear();
        m_grid.clearMovers();
        for (std::uint32_t i = 0; i < bodies.size(); ++i) {
            m_grid.insertMover(reachRecord(i), IRMath::vec3(0.0f), i);
        }
        m_grid.build();
        const std::size_t slots = static_cast<std::size_t>(IRJob::workerCount()) + 1u;
        if (m_workers.size() < slots) {
            m_workers.resize(slots);
        }
        for (PairWorker &worker : m_workers) {
            worker.pairs_.clear();
        }
        IRJob::parallelForAutoGrain(
            static_cast<int>(bodies.size()),
            [this](int begin, int end) {
                PairWorker &worker = m_workers[static_cast<std::size_t>(IRJob::workerId())];
                for (int i = begin; i < end; ++i) {
                    findPairsOf(static_cast<std::uint32_t>(i), worker);
                }
            },
            tuning_
        );
        for (const PairWorker &worker : m_workers) {
            m_pairs.insert(m_pairs.end(), worker.pairs_.begin(), worker.pairs_.end());
        }
        std::sort(m_pairs.begin(), m_pairs.end(), [](const BodyPair &a, const BodyPair &b) {
            return a.a_ != b.a_ ? a.a_ < b.a_ : a.b_ < b.b_;
        });
        m_counts.pairs_ = m_pairs.size();
    }

    // Everywhere the body can be this tick, short of a repair.
    IRPrefab::Spatial::ColliderRecord reachRecord(std::uint32_t index) const {
        const ContactBody &body = (*m_bodies)[index];
        Box reach = joined(
            joined(boxAt(body, body.start_), boxAt(body, body.integrated_)),
            boxAt(body, body.end_)
        );
        const IRMath::vec3 pad(
            2.0f * IRSystem::detail::collisionContactTolerance(magnitudeOf(body), tolUlps_)
        );
        reach.min_ -= pad;
        reach.max_ += pad;
        return IRPrefab::Spatial::ColliderRecord{
            static_cast<IREntity::EntityId>(index) + 1u,
            reach,
            body.layer_,
            body.mask_,
            0u
        };
    }

    void findPairsOf(std::uint32_t index, PairWorker &worker) const {
        const ContactBody &body = (*m_bodies)[index];
        m_grid.query(IRPrefab::Spatial::ColliderHit{reachRecord(index)}, worker.hits_);
        for (const IRPrefab::Spatial::ColliderHit &hit : worker.hits_) {
            const ContactBody &other = (*m_bodies)[hit.moverIndex_];
            if (hit.moverIndex_ <= index || (other.mask_ & body.layer_) == 0u ||
                (body.fixed_ && other.fixed_)) {
                continue;
            }
            BodyPair pair;
            pair.a_ = index;
            pair.b_ = hit.moverIndex_;
            pair.tol_ = pairTolerance(body, other);
            worker.pairs_.push_back(pair);
        }
    }

    void linkPairs() {
        const std::size_t count = m_bodies->size();
        m_linkStarts.assign(count + 1u, 0u);
        for (const BodyPair &pair : m_pairs) {
            ++m_linkStarts[pair.a_ + 1u];
            ++m_linkStarts[pair.b_ + 1u];
        }
        std::partial_sum(m_linkStarts.begin(), m_linkStarts.end(), m_linkStarts.begin());
        m_links.resize(2u * m_pairs.size());
        m_cursors.assign(m_linkStarts.begin(), m_linkStarts.end());
        for (std::uint32_t index = 0; index < m_pairs.size(); ++index) {
            m_links[m_cursors[m_pairs[index].a_]++] = index;
            m_links[m_cursors[m_pairs[index].b_]++] = index;
        }
    }

    std::uint32_t otherOf(const BodyPair &pair, std::uint32_t body) const {
        return pair.a_ == body ? pair.b_ : pair.a_;
    }

    // Bottom-up, stops each body pressed slowly onto a supported body on that
    // body's top face, as the solid response does on a solid. The canonical
    // order visits a support before whatever stands on it.
    template <typename Obstacles> void holdSupported(Obstacles &obstacles) {
        std::vector<ContactBody> &bodies = *m_bodies;
        for (std::uint32_t index = 0; index < bodies.size(); ++index) {
            ContactBody &body = bodies[index];
            if (body.fixed_ || body.end_.z <= body.start_.z) {
                continue;
            }
            const Box start = boxAt(body, body.start_);
            const ContactBody *support = nullptr;
            float held = 0.0f;
            for (std::uint32_t link = m_linkStarts[index]; link < m_linkStarts[index + 1u];
                 ++link) {
                const BodyPair &pair = m_pairs[m_links[link]];
                const ContactBody &other = bodies[otherOf(pair, index)];
                const Box otherStart = boxAt(other, other.start_);
                if (!other.supported_ ||
                    IRMath::abs(otherStart.min_.z - start.max_.z) > pair.tol_ ||
                    !overlapsAcross(start, otherStart, 2, pair.tol_)) {
                    continue;
                }
                const float face = boxAt(other, other.end_).min_.z - nearOffsetZ(body);
                const float approach = body.integratedVelocity_.z - other.velocity_.z;
                if (body.end_.z < face || approach < 0.0f || approach >= body.restSpeed_) {
                    continue;
                }
                if (support == nullptr || face < held) {
                    support = &other;
                    held = face;
                }
            }
            if (support == nullptr) {
                continue;
            }
            const float approach = body.integratedVelocity_.z - support->velocity_.z;
            const float tol =
                IRSystem::detail::collisionContactTolerance(magnitudeOf(body), tolUlps_);
            obstacles.resolveHeldAt(body, held);
            if (IRMath::abs(body.start_.z - held) <= tol) {
                body.start_.z = held;
            }
            settleOn(body, *support, approach);
            body.position_ = body.end_;
        }
    }

    static float pairRestitution(const ContactBody &a, const ContactBody &b) {
        return IRMath::max(a.restitution_, b.restitution_);
    }

    static float pairFriction(const ContactBody &a, const ContactBody &b) {
        return IRMath::sqrt(
            IRMath::clamp(a.friction_, 0.0f, 1.0f) * IRMath::clamp(b.friction_, 0.0f, 1.0f)
        );
    }

    // A slow contact with a support, measured against the support's velocity.
    static void settleOn(ContactBody &body, const ContactBody &support, float approach) {
        body.supported_ = true;
        IRMath::vec2 slip(
            body.velocity_.x - support.velocity_.x,
            body.velocity_.y - support.velocity_.y
        );
        slip *= 1.0f - pairFriction(body, support);
        if (body.restOnSupport_) {
            body.resting_ = true;
            body.velocity_.z = support.velocity_.z;
            if (IRMath::length(slip) < body.restSpeed_) {
                slip = IRMath::vec2(0.0f);
            }
        } else {
            body.velocity_.z = support.velocity_.z - pairRestitution(body, support) * approach;
        }
        body.velocity_.x = support.velocity_.x + slip.x;
        body.velocity_.y = support.velocity_.y + slip.y;
    }

    void classifyPairs() {
        IRJob::parallelForAutoGrain(
            static_cast<int>(m_pairs.size()),
            [this](int begin, int end) {
                for (int i = begin; i < end; ++i) {
                    classify(m_pairs[static_cast<std::size_t>(i)]);
                }
            },
            tuning_
        );
    }

    // The stretch of the tick during which the pair overlaps by more than the
    // tolerance on every axis at once, if there is one.
    void classify(BodyPair &pair) const {
        const ContactBody &a = (*m_bodies)[pair.a_];
        const ContactBody &b = (*m_bodies)[pair.b_];
        const Box boxA = boxAt(a, a.start_);
        const Box boxB = boxAt(b, b.start_);
        if (openOverlap(boxA, boxB, pair.tol_)) {
            pair.kind_ = BodyContactKind::OPEN;
            return;
        }
        constexpr float kNever = std::numeric_limits<float>::infinity();
        const IRMath::vec3 motion = (b.end_ - b.start_) - (a.end_ - a.start_);
        IRMath::vec3 touch(-kNever);
        float enter = 0.0f;
        float exit = 1.0f;
        for (int axis = 0; axis < 3; ++axis) {
            const float above = boxB.min_[axis] - boxA.max_[axis];
            const float below = boxA.min_[axis] - boxB.max_[axis];
            const float speed = IRMath::abs(motion[axis]);
            if (speed == 0.0f) {
                if (IRMath::max(above, below) >= -pair.tol_) {
                    return;
                }
                continue;
            }
            const float ahead = motion[axis] < 0.0f ? above : below;
            const float behind = motion[axis] < 0.0f ? below : above;
            touch[axis] = ahead / speed;
            enter = IRMath::max(enter, (ahead + pair.tol_) / speed);
            exit = IRMath::min(exit, (-pair.tol_ - behind) / speed);
        }
        if (enter >= exit) {
            return;
        }
        const float first = IRMath::max(touch.x, IRMath::max(touch.y, touch.z));
        for (const int axis : kAxisOrder) {
            const float speed = IRMath::abs(motion[axis]);
            if (speed == 0.0f || (first - touch[axis]) * speed > pair.tol_) {
                continue;
            }
            pair.kind_ = BodyContactKind::HIT;
            pair.axis_ = axis;
            pair.side_ = motion[axis] < 0.0f ? 1 : -1;
            pair.time_ = IRMath::clamp(first, 0.0f, 1.0f);
            pair.closing_ = speed;
            return;
        }
    }

    // Two bodies that travel face to face round their positions separately.
    // Puts the faces of such a pair back together at the end of the tick, so
    // the rounding never adds up to an overlap. The move is at most the
    // tolerance.
    void alignHeldFaces() {
        for (const int axis : kAxisOrder) {
            m_held.clear();
            for (std::uint32_t index = 0; index < m_pairs.size(); ++index) {
                BodyPair &pair = m_pairs[index];
                if (pair.kind_ != BodyContactKind::NONE) {
                    continue;
                }
                const ContactBody &a = (*m_bodies)[pair.a_];
                const ContactBody &b = (*m_bodies)[pair.b_];
                const Box boxA = boxAt(a, a.end_);
                const Box boxB = boxAt(b, b.end_);
                const float gap = gapOn(boxA, boxB, axis);
                if (gap < 0.0f && gap >= -pair.tol_ &&
                    overlapsAcross(boxA, boxB, axis, pair.tol_)) {
                    m_held.push_back(index);
                }
            }
            const auto lowerOf = [this, axis](const BodyPair &pair) {
                const bool aFirst = centerOn(pair.a_, axis) <= centerOn(pair.b_, axis);
                return aFirst ? pair.a_ : pair.b_;
            };
            // Away from the anchored side: down a row in x and y, and up a
            // stack in z.
            std::sort(m_held.begin(), m_held.end(), [&](std::uint32_t left, std::uint32_t right) {
                const std::uint32_t lowLeft = lowerOf(m_pairs[left]);
                const std::uint32_t lowRight = lowerOf(m_pairs[right]);
                const std::uint32_t fromLeft =
                    axis == 2 ? otherOf(m_pairs[left], lowLeft) : lowLeft;
                const std::uint32_t fromRight =
                    axis == 2 ? otherOf(m_pairs[right], lowRight) : lowRight;
                const float centerLeft = centerOn(fromLeft, axis);
                const float centerRight = centerOn(fromRight, axis);
                if (centerLeft != centerRight) {
                    return axis == 2 ? centerLeft > centerRight : centerLeft < centerRight;
                }
                return left < right;
            });
            for (const std::uint32_t index : m_held) {
                const std::uint32_t low = lowerOf(m_pairs[index]);
                const std::uint32_t high = otherOf(m_pairs[index], low);
                const bool moveHigh =
                    axis != 2 ? !(*m_bodies)[high].fixed_ : (*m_bodies)[low].fixed_;
                alignFace(moveHigh ? high : low, moveHigh ? low : high, axis, moveHigh);
            }
        }
    }

    float centerOn(std::uint32_t index, int axis) const {
        const ContactBody &body = (*m_bodies)[index];
        return (body.end_ + body.centerOffset_)[axis];
    }

    void alignFace(std::uint32_t moved, std::uint32_t anchor, int axis, bool movedIsHigher) {
        ContactBody &body = (*m_bodies)[moved];
        const Box face = boxAt((*m_bodies)[anchor], (*m_bodies)[anchor].end_);
        if (body.fixed_ || gapOn(boxAt(body, body.end_), face, axis) >= 0.0f) {
            return;
        }
        const bool still = body.start_[axis] == body.end_[axis];
        body.end_[axis] = movedIsHigher
                              ? face.max_[axis] - (body.centerOffset_ - body.halfExtents_)[axis]
                              : face.min_[axis] - (body.centerOffset_ + body.halfExtents_)[axis];
        if (still) {
            body.start_[axis] = body.end_[axis];
        }
        body.position_ = body.end_;
    }

    std::uint32_t rootOf(std::uint32_t body) {
        while (m_parents[body] != body) {
            m_parents[body] = m_parents[m_parents[body]];
            body = m_parents[body];
        }
        return body;
    }

    // Moves every body to the first contact of its component: the moving
    // bodies whose paths may cross, joined transitively. A body that does not
    // move joins none, because its place is the same at every moment.
    void advance() {
        std::vector<ContactBody> &bodies = *m_bodies;
        const bool anyHit = std::any_of(m_pairs.begin(), m_pairs.end(), [](const BodyPair &pair) {
            return pair.kind_ == BodyContactKind::HIT;
        });
        if (!anyHit) {
            return;
        }
        m_parents.resize(bodies.size());
        std::iota(m_parents.begin(), m_parents.end(), 0u);
        for (const BodyPair &pair : m_pairs) {
            const ContactBody &a = bodies[pair.a_];
            const ContactBody &b = bodies[pair.b_];
            if (stationary(a) || stationary(b)) {
                continue;
            }
            const Box pathA = joined(boxAt(a, a.start_), boxAt(a, a.end_));
            const Box pathB = joined(boxAt(b, b.start_), boxAt(b, b.end_));
            if (gapOn(pathA, pathB, 0) > pair.tol_ || gapOn(pathA, pathB, 1) > pair.tol_ ||
                gapOn(pathA, pathB, 2) > pair.tol_) {
                continue;
            }
            const std::uint32_t rootA = rootOf(pair.a_);
            const std::uint32_t rootB = rootOf(pair.b_);
            m_parents[IRMath::max(rootA, rootB)] = IRMath::min(rootA, rootB);
        }
        m_times.assign(bodies.size(), 1.0f);
        for (const BodyPair &pair : m_pairs) {
            if (pair.kind_ != BodyContactKind::HIT) {
                continue;
            }
            const std::uint32_t root = componentOf(pair);
            m_times[root] = IRMath::min(m_times[root], pair.time_);
        }
        for (std::uint32_t index = 0; index < bodies.size(); ++index) {
            ContactBody &body = bodies[index];
            const float time = m_times[rootOf(index)];
            if (time >= 1.0f || stationary(body)) {
                continue;
            }
            body.position_ = body.start_ + time * (body.end_ - body.start_);
            // A straight line may cut a corner the solid response went around.
            body.checkObstacles_ = body.checkObstacles_ || time > 0.0f;
        }
        for (BodyPair &pair : m_pairs) {
            if (pair.kind_ == BodyContactKind::HIT) {
                const float time = m_times[componentOf(pair)];
                pair.active_ = (pair.time_ - time) * pair.closing_ <= pair.tol_;
            }
        }
    }

    std::uint32_t componentOf(const BodyPair &hit) {
        return rootOf(stationary((*m_bodies)[hit.a_]) ? hit.b_ : hit.a_);
    }

    static int faceSlot(int axis, int side) {
        return axis * 2 + (side > 0 ? 1 : 0);
    }

    // The upper body of a z contact with a supported lower one, or null.
    static const ContactBody *landingOn(
        const BodyPair &pair,
        const ContactBody &a,
        const ContactBody &b,
        const ContactBody *&support
    ) {
        if (pair.axis_ != 2) {
            return nullptr;
        }
        const ContactBody &upper = pair.side_ > 0 ? a : b;
        support = pair.side_ > 0 ? &b : &a;
        return support->supported_ ? &upper : nullptr;
    }

    static float approachOf(const BodyPair &pair, const ContactBody &a, const ContactBody &b) {
        return (a.velocity_[pair.axis_] - b.velocity_[pair.axis_]) * static_cast<float>(pair.side_);
    }

    // Every active hit reads the velocities from before any of them and they
    // apply together. Sharing a face, or a body, splits a contact's impulse by
    // the number of contacts, which keeps the total energy from rising.
    void exchangeVelocities() {
        std::vector<ContactBody> &bodies = *m_bodies;
        m_deltas.assign(bodies.size(), Delta{});
        for (std::uint32_t index = 0; index < m_pairs.size(); ++index) {
            const BodyPair &pair = m_pairs[index];
            if (!pair.active_) {
                continue;
            }
            ++m_counts.hits_;
            const ContactBody &a = bodies[pair.a_];
            const ContactBody &b = bodies[pair.b_];
            const float approach = approachOf(pair, a, b);
            if (approach <= 0.0f) {
                continue;
            }
            Delta &deltaA = m_deltas[pair.a_];
            Delta &deltaB = m_deltas[pair.b_];
            ++deltaA.faces_[faceSlot(pair.axis_, pair.side_)];
            ++deltaB.faces_[faceSlot(pair.axis_, -pair.side_)];
            ++deltaA.contacts_;
            ++deltaB.contacts_;
            const ContactBody *support = nullptr;
            const ContactBody *upper = landingOn(pair, a, b, support);
            if (upper != nullptr && upper->restOnSupport_ && approach < upper->restSpeed_) {
                Delta &landing = upper == &a ? deltaA : deltaB;
                ++landing.restContacts_;
                landing.restPair_ = index;
            }
        }
        for (const BodyPair &pair : m_pairs) {
            if (pair.active_) {
                addImpulse(pair);
            }
        }
        // A body whose only contacts are slow landings takes its support's
        // velocity exactly instead of a rounded exchange.
        for (std::uint32_t index = 0; index < bodies.size(); ++index) {
            const Delta &delta = m_deltas[index];
            if (delta.contacts_ == 0u || delta.contacts_ == delta.restContacts_) {
                continue;
            }
            bodies[index].velocity_ += delta.velocity_;
        }
        for (std::uint32_t index = 0; index < bodies.size(); ++index) {
            const Delta &delta = m_deltas[index];
            if (delta.contacts_ == 0u || delta.contacts_ != delta.restContacts_) {
                continue;
            }
            const ContactBody &support = bodies[otherOf(m_pairs[delta.restPair_], index)];
            settleOn(bodies[index], support, bodies[index].velocity_.z - support.velocity_.z);
        }
    }

    void addImpulse(const BodyPair &pair) {
        const ContactBody &a = (*m_bodies)[pair.a_];
        const ContactBody &b = (*m_bodies)[pair.b_];
        const float approach = approachOf(pair, a, b);
        if (approach <= 0.0f) {
            return;
        }
        Delta &deltaA = m_deltas[pair.a_];
        Delta &deltaB = m_deltas[pair.b_];
        const bool holdsA = pair.axis_ == 2 && pair.side_ < 0 && a.supported_;
        const bool holdsB = pair.axis_ == 2 && pair.side_ > 0 && b.supported_;
        const float shares = holdsA || holdsB ? 1.0f : 2.0f;
        const float faceCount = static_cast<float>(IRMath::max(
            deltaA.faces_[faceSlot(pair.axis_, pair.side_)],
            deltaB.faces_[faceSlot(pair.axis_, -pair.side_)]
        ));
        const float normal = static_cast<float>(pair.side_) * (1.0f + pairRestitution(a, b)) *
                             approach / (shares * faceCount);
        const float contactCount =
            static_cast<float>(IRMath::max(deltaA.contacts_, deltaB.contacts_));
        IRMath::vec3 slip =
            (b.velocity_ - a.velocity_) * (0.5f * pairFriction(a, b) / contactCount);
        slip[pair.axis_] = 0.0f;
        deltaA.velocity_ += slip;
        deltaB.velocity_ -= slip;
        if (!holdsA) {
            deltaA.velocity_[pair.axis_] -= normal;
        }
        if (!holdsB) {
            deltaB.velocity_[pair.axis_] += normal;
        }
    }

    // Places each body once, lowest first. One that still overlaps a body
    // placed before it, or an obstacle, moves straight up to the first place
    // that clears them all, so no placed body ever moves again.
    template <typename Obstacles> void repair(Obstacles &obstacles) {
        std::vector<ContactBody> &bodies = *m_bodies;
        const bool anyOverlap =
            std::any_of(m_pairs.begin(), m_pairs.end(), [&](const BodyPair &pair) {
                return openAtPositions(pair);
            });
        bool anyBlocked = false;
        for (ContactBody &body : bodies) {
            if (body.fixed_ || !body.checkObstacles_) {
                continue;
            }
            body.checkObstacles_ = obstacles.clearZ(body, body.position_.z) < body.position_.z;
            anyBlocked = anyBlocked || body.checkObstacles_;
        }
        if (!anyOverlap && !anyBlocked) {
            return;
        }
        m_order.resize(bodies.size());
        std::iota(m_order.begin(), m_order.end(), 0u);
        std::sort(m_order.begin(), m_order.end(), [&](std::uint32_t left, std::uint32_t right) {
            const ContactBody &a = bodies[left];
            const ContactBody &b = bodies[right];
            if (a.fixed_ != b.fixed_) {
                return a.fixed_;
            }
            const float bottomA = a.position_.z + nearOffsetZ(a);
            const float bottomB = b.position_.z + nearOffsetZ(b);
            return bottomA != bottomB ? bottomA > bottomB : left < right;
        });
        m_isPlaced.assign(bodies.size(), 0u);
        m_tested.assign(bodies.size(), kNoComponent);
        fileColumns();
        for (const std::uint32_t index : m_order) {
            m_blockers.clear();
            if (!bodies[index].fixed_ &&
                (bodies[index].checkObstacles_ || blockedByPlaced(index))) {
                lift(index, obstacles);
            }
            m_isPlaced[index] = 1u;
        }
        std::sort(m_pairs.begin(), m_pairs.end(), [](const BodyPair &a, const BodyPair &b) {
            return a.a_ != b.a_ ? a.a_ < b.a_ : a.b_ < b.b_;
        });
    }

    bool openAtPositions(const BodyPair &pair) const {
        const ContactBody &a = (*m_bodies)[pair.a_];
        const ContactBody &b = (*m_bodies)[pair.b_];
        return openOverlap(boxAt(a, a.position_), boxAt(b, b.position_), pair.tol_);
    }

    // A repair only moves a body in z, so its column is fixed for the tick.
    void fileColumns() {
        m_columns.clearMovers();
        for (std::uint32_t index = 0; index < m_bodies->size(); ++index) {
            m_columns.insertMover(columnRecord(index), IRMath::vec3(0.0f), index);
        }
        m_columns.build();
    }

    IRPrefab::Spatial::ColliderRecord columnRecord(std::uint32_t index) const {
        const ContactBody &body = (*m_bodies)[index];
        Box column = boxAt(body, body.position_);
        column.min_.z = 0.0f;
        column.max_.z = 0.0f;
        return IRPrefab::Spatial::ColliderRecord{
            static_cast<IREntity::EntityId>(index) + 1u,
            column,
            body.layer_,
            body.mask_,
            0u
        };
    }

    // A placed body is either where its path allowed, so near this one only
    // if they are a pair, or lifted.
    bool blockedByPlaced(std::uint32_t index) {
        for (std::uint32_t link = m_linkStarts[index]; link < m_linkStarts[index + 1u]; ++link) {
            const std::uint32_t other = otherOf(m_pairs[m_links[link]], index);
            if (m_isPlaced[other] == 0u) {
                continue;
            }
            if (testPlaced(index, other)) {
                return true;
            }
        }
        return m_counts.repairs_ > 0u && testColumn(index);
    }

    // Tests every body placed in this one's column.
    bool testColumn(std::uint32_t index) {
        bool blocked = false;
        m_columns.query(IRPrefab::Spatial::ColliderHit{columnRecord(index)}, m_columnHits);
        for (const IRPrefab::Spatial::ColliderHit &hit : m_columnHits) {
            if (m_isPlaced[hit.moverIndex_] != 0u && testPlaced(index, hit.moverIndex_)) {
                blocked = true;
            }
        }
        return blocked;
    }

    // Whether the body overlaps the placed one where it is now. Notes a placed
    // body in its column as a blocker, and tests each placed body once.
    bool testPlaced(std::uint32_t index, std::uint32_t other) {
        if (m_tested[other] == index || !eligible(index, other)) {
            return false;
        }
        m_tested[other] = index;
        ++m_counts.repairTests_;
        const ContactBody &body = (*m_bodies)[index];
        const ContactBody &placed = (*m_bodies)[other];
        const Box column = boxAt(body, body.position_);
        const Box box = boxAt(placed, placed.position_);
        const float tol = pairTolerance(body, placed);
        if (!overlapsAcross(column, box, 2, tol)) {
            return false;
        }
        m_blockers.push_back(Blocker{box.min_.z, box.max_.z, other});
        return gapOn(column, box, 2) < -tol;
    }

    bool eligible(std::uint32_t left, std::uint32_t right) const {
        const ContactBody &a = (*m_bodies)[left];
        const ContactBody &b = (*m_bodies)[right];
        return bodiesEligible(a.layer_, a.mask_, b.layer_, b.mask_);
    }

    template <typename Obstacles> void lift(std::uint32_t index, Obstacles &obstacles) {
        ContactBody &body = (*m_bodies)[index];
        testColumn(index);
        // Lowest top first: once above one blocker the body stays above every
        // blocker already passed.
        std::sort(m_blockers.begin(), m_blockers.end(), [](const Blocker &a, const Blocker &b) {
            return a.top_ != b.top_ ? a.top_ > b.top_ : a.body_ < b.body_;
        });
        std::uint32_t last = kNoComponent;
        for (bool moved = true; moved;) {
            moved = false;
            for (const Blocker &blocker : m_blockers) {
                const Box box = boxAt(body, body.position_);
                const float tol = pairTolerance(body, (*m_bodies)[blocker.body_]);
                if (box.max_.z > blocker.top_ + tol && box.min_.z < blocker.bottom_ - tol) {
                    body.position_.z = blocker.top_ - nearOffsetZ(body);
                    last = blocker.body_;
                }
            }
            const float clear = obstacles.clearZ(body, body.position_.z);
            if (clear < body.position_.z) {
                body.position_.z = clear;
                last = kNoComponent;
                moved = !m_blockers.empty();
            }
        }
        body.repaired_ = true;
        ++m_counts.repairs_;
        if (last != kNoComponent) {
            recordRepair(index, last);
        }
    }

    void recordRepair(std::uint32_t lifted, std::uint32_t blocker) {
        BodyPair *pair = nullptr;
        for (std::uint32_t link = m_linkStarts[lifted]; link < m_linkStarts[lifted + 1u]; ++link) {
            if (otherOf(m_pairs[m_links[link]], lifted) == blocker) {
                pair = &m_pairs[m_links[link]];
            }
        }
        if (pair == nullptr) {
            BodyPair added;
            added.a_ = IRMath::min(lifted, blocker);
            added.b_ = IRMath::max(lifted, blocker);
            added.tol_ = pairTolerance((*m_bodies)[lifted], (*m_bodies)[blocker]);
            m_pairs.push_back(added);
            pair = &m_pairs.back();
        }
        pair->kind_ = BodyContactKind::REPAIR;
        pair->axis_ = 2;
        pair->side_ = pair->a_ == lifted ? 1 : -1;
    }

    // Touching at the final positions is what a held contact is, whatever the
    // pair did on the way there.
    void markHeld() {
        for (BodyPair &pair : m_pairs) {
            if (pair.active_ || pair.kind_ == BodyContactKind::REPAIR) {
                continue;
            }
            pair.kind_ = BodyContactKind::NONE;
            const ContactBody &a = (*m_bodies)[pair.a_];
            const ContactBody &b = (*m_bodies)[pair.b_];
            const Box boxA = boxAt(a, a.position_);
            const Box boxB = boxAt(b, b.position_);
            for (const int axis : kAxisOrder) {
                if (IRMath::abs(gapOn(boxA, boxB, axis)) <= pair.tol_ &&
                    overlapsAcross(boxA, boxB, axis, pair.tol_)) {
                    pair.kind_ = BodyContactKind::HELD;
                    pair.axis_ = axis;
                    pair.side_ =
                        boxB.min_[axis] + boxB.max_[axis] >= boxA.min_[axis] + boxA.max_[axis] ? 1
                                                                                               : -1;
                    break;
                }
            }
        }
    }
};

} // namespace IRPrefab::Collision

#endif /* IR_PREFAB_BODY_CONTACT_SOLVER_H */
