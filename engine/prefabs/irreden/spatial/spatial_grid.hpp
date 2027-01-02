#ifndef IR_SPATIAL_GRID_H
#define IR_SPATIAL_GRID_H

// PURPOSE: World-3D uniform cell hash for batched neighbour queries. Each
//   queryable entity is inserted at a single point (its world translation)
//   once per frame; consumers query by radius or AABB and receive a
//   contiguous vector of {EntityId, position} records. Returning the
//   position INLINE is the whole point — it lets the Lua/gameplay caller
//   resolve neighbours without a per-candidate foreign component read (the
//   getLuaField-per-pair footgun). See
//   docs/design/lua-world-space-neighbour-query.md for the locked contract.
//
// ALLOCATION DISCIPLINE (Pattern B): queryRadius/queryAabb write into a
//   CALLER-OWNED out vector and never allocate a temporary set/vector per
//   query (contrast iso_spatial_hash.hpp, the render-cull index, which
//   allocates an unordered_set + vector on every query). Storage is sized by
//   population, never by the cells visited: after reserve(n) and clear(), in
//   either order, the next n inserts allocate nothing wherever they land.
//   Without a reserve, insert() grows the storage itself. A copy keeps the
//   source's reservation and a move takes it, leaving the source empty and
//   reusable. A reserve, insert or assignment that throws keeps every hit
//   already stored and can be retried.

#include <irreden/ir_entity.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/spatial/spatial_cell.hpp>

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <stdexcept>
#include <utility>
#include <vector>

namespace IRPrefab::Spatial {

// One neighbour result. `pos_` is the world translation captured at insert
// time, so the caller never needs a foreign C_WorldTransform read to learn a
// neighbour's position.
struct SpatialHit {
    IREntity::EntityId id_;
    IRMath::vec3 pos_;
};

class SpatialGrid {
  public:
    // Default-constructs at the 64-unit cell size (the value embedded as a
    // singleton in C_SpatialIndex). The default ctor stays non-explicit so
    // C_SpatialIndex — an aggregate — can value-initialize its grid_ member.
    SpatialGrid() = default;

    // `cellSize` should be sized to the dominant query radius (a query scans
    // every cell its sphere/box overlaps, so cells much smaller than the
    // radius scan many empty buckets; cells much larger gather many distant
    // entities the geometric filter then rejects).
    explicit SpatialGrid(float cellSize)
        : m_cellSize{cellSize} {}

    SpatialGrid(const SpatialGrid &other)
        : m_cellSize{other.m_cellSize}
        , m_cells{other.m_cells}
        , m_hits{other.m_hits}
        , m_hitsUsed{other.m_hitsUsed}
        , m_touchedSlots{other.m_touchedSlots} {
        // Copying a vector drops its spare capacity.
        m_touchedSlots.reserve(m_cells.size() / kSlotsPerCell);
    }
    // Leaves `other` empty, with its cell size and no reservation.
    SpatialGrid(SpatialGrid &&other) noexcept
        : m_cellSize{other.m_cellSize}
        , m_cells{std::exchange(other.m_cells, {})}
        , m_hits{std::exchange(other.m_hits, {})}
        , m_hitsUsed{std::exchange(other.m_hitsUsed, 0)}
        , m_touchedSlots{std::exchange(other.m_touchedSlots, {})} {}
    // Both assignments finish building their replacement before touching this
    // grid, so a failed copy leaves it as it was.
    SpatialGrid &operator=(const SpatialGrid &other) {
        SpatialGrid copy{other};
        swap(copy);
        return *this;
    }
    SpatialGrid &operator=(SpatialGrid &&other) noexcept {
        SpatialGrid moved{std::move(other)};
        swap(moved);
        return *this;
    }

    // Drop last frame's contents while keeping all storage. O(cells touched
    // last frame), not O(capacity) or O(world).
    void clear() {
        for (const std::uint32_t slot : m_touchedSlots) {
            m_cells[slot] = Cell{};
        }
        m_touchedSlots.clear();
        m_hitsUsed = 0;
    }

    // Provision for `entityCount` inserts after a clear(). Keeps live
    // contents and never shrinks; grows geometrically, so a population that
    // rises a little every frame does not reallocate every frame. Throws
    // std::length_error for a count the 32-bit arena offsets cannot cover.
    void reserve(std::size_t entityCount) {
        if (entityCount == 0) {
            return;
        }
        if (entityCount > kMaxHitSlots / kMaxHitSlotsPerEntity) {
            throw std::length_error("spatial grid reservation is too large");
        }
        const std::size_t hitCount = entityCount * kMaxHitSlotsPerEntity;
        if (hitCount > m_hits.size()) {
            growHits(hitCount);
        }
        const std::size_t slotCount = std::bit_ceil(entityCount * kSlotsPerCell);
        if (slotCount > m_cells.size()) {
            rehash(slotCount);
        }
    }

    // Insert an entity at a single world point. Call once per queryable
    // entity per frame (between clear() and the first query).
    void insert(IREntity::EntityId entity, IRMath::vec3 worldPos) {
        if ((m_touchedSlots.size() + 1) * kSlotsPerCell > m_cells.size()) {
            rehash(IRMath::max(kMinCellSlots, m_cells.size() * 2));
        }
        const std::int64_t key = detail::cellKey(cellOf(worldPos));
        const std::size_t slot = findSlot(key);
        Cell &cell = m_cells[slot];
        if (cell.size_ == 0) {
            // Carving the bucket is the last step that can throw, so a failed
            // insert neither lists an empty cell nor uses up the arena.
            const std::uint32_t begin = allocateBucket(kFirstBucketHits);
            m_touchedSlots.push_back(static_cast<std::uint32_t>(slot));
            cell = Cell{key, begin, 0};
        } else if (cell.size_ >= kFirstBucketHits && std::has_single_bit(cell.size_)) {
            const std::uint32_t begin = allocateBucket(std::size_t{cell.size_} * 2);
            std::copy_n(m_hits.begin() + cell.begin_, cell.size_, m_hits.begin() + begin);
            cell.begin_ = begin;
        }
        m_hits[cell.begin_ + cell.size_] = SpatialHit{entity, worldPos};
        ++cell.size_;
    }

    // Gather inserted entities within `radius` of `center`, stopping at
    // `maxHits`. Clears `out` then appends the hits; pass a reused scratch
    // vector to stay alloc-free. The default preserves the uncapped C++ API.
    void queryRadius(
        IRMath::vec3 center,
        float radius,
        std::vector<SpatialHit> &out,
        std::size_t maxHits = std::numeric_limits<std::size_t>::max()
    ) const {
        out.clear();
        if (radius <= 0.0f || maxHits == 0) {
            return;
        }
        const float radiusSq = radius * radius;
        const IRMath::vec3 extent(radius);
        const IRMath::ivec3 lo = cellOf(center - extent);
        const IRMath::ivec3 hi = cellOf(center + extent);
        for (int z = lo.z; z <= hi.z; ++z) {
            for (int y = lo.y; y <= hi.y; ++y) {
                for (int x = lo.x; x <= hi.x; ++x) {
                    for (const SpatialHit &hit : hitsIn(IRMath::ivec3(x, y, z))) {
                        const IRMath::vec3 delta = hit.pos_ - center;
                        if (IRMath::dot(delta, delta) <= radiusSq) {
                            out.push_back(hit);
                            if (out.size() == maxHits) {
                                return;
                            }
                        }
                    }
                }
            }
        }
    }

    // Gather every inserted entity inside the inclusive AABB [min, max].
    // Clears `out` then appends; same caller-owns-capacity contract.
    void queryAabb(IRMath::vec3 min, IRMath::vec3 max, std::vector<SpatialHit> &out) const {
        out.clear();
        const IRMath::ivec3 lo = cellOf(min);
        const IRMath::ivec3 hi = cellOf(max);
        for (int z = lo.z; z <= hi.z; ++z) {
            for (int y = lo.y; y <= hi.y; ++y) {
                for (int x = lo.x; x <= hi.x; ++x) {
                    for (const SpatialHit &hit : hitsIn(IRMath::ivec3(x, y, z))) {
                        const IRMath::vec3 &p = hit.pos_;
                        if (p.x >= min.x && p.x <= max.x && p.y >= min.y && p.y <= max.y &&
                            p.z >= min.z && p.z <= max.z) {
                            out.push_back(hit);
                        }
                    }
                }
            }
        }
    }

  private:
    static constexpr std::uint32_t kFirstBucketHits = 4;
    // The most m_hits entries one entity can cost, counting the ranges a
    // bucket leaves behind as it moves: a bucket of final capacity C carves
    // 2C - 4 entries in total and, once it has moved, holds more than C / 2
    // hits.
    static constexpr std::size_t kMaxHitSlotsPerEntity = 4;
    // Keeps every arena offset in 32 bits. It bounds the table too: a cell
    // holds at least kFirstBucketHits of the arena, so slot indices also fit.
    static constexpr std::size_t kMaxHitSlots = std::numeric_limits<std::uint32_t>::max();
    // Keeps the table at most half full, so every probe reaches an empty slot.
    static constexpr std::size_t kSlotsPerCell = 2;
    static constexpr std::size_t kMinCellSlots = 16;

    // One occupied cell's bucket, a contiguous range of m_hits. Zero size
    // marks an empty slot. The bucket's capacity is size_ rounded up to a
    // power of two, and at least kFirstBucketHits.
    struct Cell {
        std::int64_t key_ = 0;
        std::uint32_t begin_ = 0;
        std::uint32_t size_ = 0;
    };

    float m_cellSize = 64.0f;
    // Open-addressed and linearly probed; its size is zero or a power of two.
    std::vector<Cell> m_cells;
    // The arena buckets are carved from, front to back. It stays at full size
    // so that a rebuild does not initialize it again.
    std::vector<SpatialHit> m_hits;
    std::size_t m_hitsUsed = 0;
    // The occupied slots of m_cells. Its capacity always covers a half-full
    // table, so listing a slot never allocates.
    std::vector<std::uint32_t> m_touchedSlots;

    void swap(SpatialGrid &other) noexcept {
        std::swap(m_cellSize, other.m_cellSize);
        m_cells.swap(other.m_cells);
        m_hits.swap(other.m_hits);
        std::swap(m_hitsUsed, other.m_hitsUsed);
        m_touchedSlots.swap(other.m_touchedSlots);
    }

    // The slot holding `key`, or the empty slot it belongs in. Requires a
    // non-empty table.
    std::size_t findSlot(std::int64_t key) const {
        // The packed key keeps x in its low bits, so y and z have to be mixed
        // down before the mask.
        std::uint64_t mixed = static_cast<std::uint64_t>(key);
        mixed = (mixed ^ (mixed >> 32u)) * 0x9e3779b97f4a7c15u;
        mixed ^= mixed >> 32u;
        const std::size_t mask = m_cells.size() - 1;
        std::size_t slot = static_cast<std::size_t>(mixed) & mask;
        while (m_cells[slot].size_ != 0 && m_cells[slot].key_ != key) {
            slot = (slot + 1) & mask;
        }
        return slot;
    }

    std::span<const SpatialHit> hitsIn(IRMath::ivec3 coord) const {
        if (m_cells.empty()) {
            return {};
        }
        const Cell &cell = m_cells[findSlot(detail::cellKey(coord))];
        return std::span(m_hits).subspan(cell.begin_, cell.size_);
    }

    std::uint32_t allocateBucket(std::size_t capacity) {
        const std::size_t begin = m_hitsUsed;
        const std::size_t end = begin + capacity;
        if (end > m_hits.size()) {
            growHits(end);
        }
        m_hitsUsed = end;
        return static_cast<std::uint32_t>(begin);
    }

    void growHits(std::size_t slotCount) {
        if (slotCount > kMaxHitSlots) {
            throw std::length_error("spatial grid is full");
        }
        m_hits.resize(IRMath::max(slotCount, IRMath::min(m_hits.size() * 2, kMaxHitSlots)));
    }

    // Grows the table. Buckets stay where they are in m_hits. Everything that
    // can throw comes before the live table is replaced.
    void rehash(std::size_t slotCount) {
        std::vector<Cell> grown(slotCount);
        m_touchedSlots.reserve(slotCount / kSlotsPerCell);
        const std::vector<Cell> previous = std::exchange(m_cells, std::move(grown));
        for (std::uint32_t &slot : m_touchedSlots) {
            const Cell &cell = previous[slot];
            slot = static_cast<std::uint32_t>(findSlot(cell.key_));
            m_cells[slot] = cell;
        }
    }

    IRMath::ivec3 cellOf(IRMath::vec3 p) const {
        return IRMath::ivec3(
            static_cast<int>(IRMath::floor(p.x / m_cellSize)),
            static_cast<int>(IRMath::floor(p.y / m_cellSize)),
            static_cast<int>(IRMath::floor(p.z / m_cellSize))
        );
    }
};

} // namespace IRPrefab::Spatial

#endif /* IR_SPATIAL_GRID_H */
