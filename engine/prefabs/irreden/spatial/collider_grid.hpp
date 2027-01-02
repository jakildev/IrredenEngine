#ifndef COLLIDER_GRID_H
#define COLLIDER_GRID_H

#include <irreden/ir_entity.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/spatial/spatial_cell.hpp>
#include <irreden/world/chunk_coord.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <unordered_map>
#include <utility>
#include <vector>

namespace IRPrefab::Spatial {

struct ColliderBox {
    IRMath::vec3 min_;
    IRMath::vec3 max_;
};

struct ColliderRecord {
    IREntity::EntityId id_;
    ColliderBox box_;
    std::uint32_t layer_;
    std::uint32_t mask_;
    std::uint32_t flags_;
    float contactMagnitude_ = 0.0f;
};

struct ColliderHit {
    ColliderRecord record_;
    IRMath::vec3 displacement_{};
    // The caller's own index of a mover, returned with each of its hits; 0 for
    // a static.
    std::uint32_t moverIndex_ = 0;
};

// A static collider to take out of the grid, with the box it was filed with.
struct ColliderGridRemoval {
    IREntity::EntityId id_;
    ColliderBox box_;
};

struct ColliderGridCapacity {
    std::size_t partitions_{};
    std::size_t freePartitions_{};
    std::size_t chunkBuckets_{};
    std::size_t staticRecords_{};
    std::size_t staticOffsets_{};
    std::size_t staticTail_{};
    std::size_t moverPending_{};
    std::size_t moverEntries_{};
    std::size_t staticRemovals_{};

    bool operator==(const ColliderGridCapacity &) const = default;
};

namespace detail {
struct ColliderGridMaintenanceProbe;
struct ColliderGridOccupancy;
}

class ColliderGrid {
  public:
    static constexpr int kFineCellEdge = 4;
    static constexpr int kCoarseCellEdge = 16;

    void insertStatic(const ColliderRecord &record) {
        flushStaticRemovals();
        insert(ColliderHit{record}, false);
    }

    void insertMover(
        const ColliderRecord &record, IRMath::vec3 displacement, std::uint32_t moverIndex = 0
    ) {
        insert(ColliderHit{record, displacement, moverIndex}, true);
    }

    // Starts a mover rebuild while retaining every partition and vector.
    void clearMovers() {
        for (const auto &[key, index] : m_chunks) {
            (void)key;
            Partition &partition = m_partitions[index];
            partition.moverPending_.clear();
            partition.moverEntries_.clear();
        }
    }

    // Logically removes every static entry of each listed collider. Queries
    // skip pending removals immediately; build compacts each touched partition
    // once before it is used without the pending-removal lookup.
    void removeStatics(std::span<const ColliderGridRemoval> removals) {
        for (const ColliderGridRemoval &removal : removals) {
            forEachChunk(removal.box_, [&](IRMath::ivec3, IRWorld::Chunk::ChunkKey key) {
                const auto found = m_chunks.find(key);
                if (found == m_chunks.end()) {
                    return;
                }
                Partition &partition = m_partitions[found->second];
                if (partition.removing_.empty()) {
                    m_removingPartitions.push_back(found->second);
                }
                partition.removing_.insert(removal.id_);
            });
        }
    }

    // Static entries, sorted and in tails, across every live partition. A
    // collider is one entry per cell or chunk list it is filed in.
    std::size_t staticEntryCount() const {
        std::size_t count = 0;
        for (const auto &[key, index] : m_chunks) {
            (void)key;
            const Partition &partition = m_partitions[index];
            if (partition.removing_.empty()) {
                count += partition.staticRecords_.size() + partition.staticTail_.size();
                continue;
            }
            count += static_cast<std::size_t>(std::count_if(
                partition.staticRecords_.begin(),
                partition.staticRecords_.end(),
                [&](const ColliderRecord &record) {
                    return !partition.removing_.contains(record.id_);
                }
            ));
            count += static_cast<std::size_t>(std::count_if(
                partition.staticTail_.begin(),
                partition.staticTail_.end(),
                [&](const Entry &entry) {
                    return !partition.removing_.contains(entry.hit_.record_.id_);
                }
            ));
        }
        return count;
    }

    // Mover entries filed since the last clearMovers.
    std::size_t moverEntryCount() const {
        std::size_t count = 0;
        for (const auto &[key, index] : m_chunks) {
            (void)key;
            count += m_partitions[index].moverPending_.size();
        }
        return count;
    }

    // Re-sorts at most maxStaticPartitions changed static partitions and
    // counting-sorts every mover partition.
    std::size_t build(std::size_t maxStaticPartitions = std::numeric_limits<std::size_t>::max()) {
        flushStaticRemovals();
        std::size_t staticBuilt = 0;
        for (const auto &[key, index] : m_chunks) {
            (void)key;
            Partition &partition = m_partitions[index];
            if (!partition.staticTail_.empty() && staticBuilt < maxStaticPartitions) {
                mergeStaticTail(partition);
                ++staticBuilt;
            }
            sortMovers(partition);
        }
        return staticBuilt;
    }

    // Returns spatial overlaps accepted by the query record's layer mask.
    // requiredFlags and excludedFlags skip mover partitions whose aggregate
    // flags cannot match; callers still filter individual results. The output
    // is cleared first and each candidate appears at most once.
    void query(
        const ColliderHit &queryHit,
        std::vector<ColliderHit> &out,
        std::uint32_t requiredFlags = 0u,
        std::uint32_t excludedFlags = 0u
    ) const {
        out.clear();
        appendQuery(queryHit, out, requiredFlags, excludedFlags);
    }

    // `query` without the clear, for one query over several grids.
    void appendQuery(
        const ColliderHit &queryHit,
        std::vector<ColliderHit> &out,
        std::uint32_t requiredFlags = 0u,
        std::uint32_t excludedFlags = 0u
    ) const {
        const ColliderBox queryBox = filedBox(queryHit.record_.box_, queryHit.displacement_);
        forEachChunk(queryBox, [&](IRMath::ivec3 chunkCoord, IRWorld::Chunk::ChunkKey key) {
            const auto partitionIt = m_chunks.find(key);
            if (partitionIt == m_chunks.end()) {
                return;
            }
            const Partition &partition = m_partitions[partitionIt->second];
            if (!partition.staticRecords_.empty()) {
                queryStaticLevels(partition, queryHit, queryBox, chunkCoord, out);
            }
            const bool moversMayMatch =
                (partition.moverFlagsAny_ & requiredFlags) == requiredFlags &&
                (partition.moverFlagsAll_ & excludedFlags) == 0u;
            if (moversMayMatch) {
                queryPresentLevels(
                    partition.moverEntries_,
                    partition.moverLevels_,
                    queryHit,
                    queryBox,
                    chunkCoord,
                    out
                );
            }
            if (partition.removing_.empty()) {
                for (const Entry &entry : partition.staticTail_) {
                    appendIfCanonical(entry, queryHit, queryBox, chunkCoord, out);
                }
            } else {
                for (const Entry &entry : partition.staticTail_) {
                    if (!partition.removing_.contains(entry.hit_.record_.id_)) {
                        appendIfCanonical(entry, queryHit, queryBox, chunkCoord, out);
                    }
                }
            }
        });
    }

    // Releases one live chunk back to the partition pool without releasing
    // any vector capacity. A box that straddles chunks keeps its entries in
    // the others, but a query reports a pair only from the chunk holding the
    // minimum corner of the two boxes' intersection: an overlap whose
    // minimum corner lies in the dropped chunk is no longer found.
    void dropChunk(IRWorld::Chunk::ChunkKey key) {
        const auto it = m_chunks.find(key);
        if (it == m_chunks.end()) {
            return;
        }
        const std::size_t index = it->second;
        m_chunks.erase(it);
        std::erase(m_removingPartitions, index);
        clearPartition(m_partitions[index]);
        m_freePartitions.push_back(index);
    }

    ColliderGridCapacity capacity() const {
        ColliderGridCapacity result{
            m_partitions.capacity(),
            m_freePartitions.capacity(),
            m_chunks.bucket_count()
        };
        for (const Partition &partition : m_partitions) {
            result.staticRecords_ += partition.staticRecords_.capacity();
            result.staticOffsets_ += partition.staticOffsets_.capacity();
            result.staticTail_ += partition.staticTail_.capacity();
            result.moverPending_ += partition.moverPending_.capacity();
            result.moverEntries_ += partition.moverEntries_.capacity();
            result.staticRemovals_ += partition.removing_.capacity();
        }
        return result;
    }

  private:
    friend struct detail::ColliderGridMaintenanceProbe;
    friend struct detail::ColliderGridOccupancy;

    static constexpr std::uint16_t kFineSlotCount = 512;
    static constexpr std::uint16_t kCoarseSlotOffset = kFineSlotCount;
    static constexpr std::uint16_t kChunkSlot = kCoarseSlotOffset + 8;
    static constexpr std::uint8_t kFineLevel = 1u << 0u;
    static constexpr std::uint8_t kCoarseLevel = 1u << 1u;
    static constexpr std::uint8_t kChunkLevel = 1u << 2u;
    static constexpr std::size_t kSlotCount = kChunkSlot + 1;
    static constexpr std::size_t kInsertionSortMovers = 32;
    static constexpr int kChunkEdge = static_cast<int>(IRConstants::kChunkSize.x);
    static_assert(kChunkEdge % kFineCellEdge == 0 && kChunkEdge % kCoarseCellEdge == 0);

    struct Entry {
        ColliderHit hit_;
        ColliderBox filedBox_;
        std::uint16_t slot_;
        std::int64_t cellKey_;
    };

    class PendingRemovals {
      public:
        bool empty() const {
            return size_ == 0;
        }

        void insert(IREntity::EntityId id) {
            if (slots_.empty() || (size_ + 1u) * 2u > slots_.size()) {
                rehash(slots_.empty() ? 8u : slots_.size() * 2u);
            }
            insertIntoSlots(id);
        }

        bool contains(IREntity::EntityId id) const {
            if (slots_.empty()) {
                return false;
            }
            std::size_t slot = hash(id) & (slots_.size() - 1u);
            while (slots_[slot] != IREntity::kNullEntity) {
                if (slots_[slot] == id) {
                    return true;
                }
                slot = (slot + 1u) & (slots_.size() - 1u);
            }
            return false;
        }

        void clear() {
            std::fill(slots_.begin(), slots_.end(), IREntity::kNullEntity);
            size_ = 0;
        }

        std::size_t capacity() const {
            return slots_.capacity();
        }

      private:
        std::vector<IREntity::EntityId> slots_;
        std::size_t size_ = 0;

        static std::size_t hash(IREntity::EntityId id) {
            id ^= id >> 30u;
            id *= 0xbf58476d1ce4e5b9u;
            id ^= id >> 27u;
            id *= 0x94d049bb133111ebu;
            id ^= id >> 31u;
            return static_cast<std::size_t>(id);
        }

        void insertIntoSlots(IREntity::EntityId id) {
            std::size_t slot = hash(id) & (slots_.size() - 1u);
            while (slots_[slot] != IREntity::kNullEntity) {
                if (slots_[slot] == id) {
                    return;
                }
                slot = (slot + 1u) & (slots_.size() - 1u);
            }
            slots_[slot] = id;
            ++size_;
        }

        void rehash(std::size_t size) {
            std::vector<IREntity::EntityId> previous = std::move(slots_);
            slots_.assign(size, IREntity::kNullEntity);
            size_ = 0;
            for (const IREntity::EntityId id : previous) {
                if (id != IREntity::kNullEntity) {
                    insertIntoSlots(id);
                }
            }
        }
    };

    // Sorted statics are bare records ordered by slot: slot s holds
    // staticRecords_[staticOffsets_[s] .. staticOffsets_[s + 1]). A static is
    // filed with no displacement, so its record's box is its filed box and
    // the slot it sits in is its cell. Offsets are empty while no static has
    // been sorted into the partition.
    struct Partition {
        std::vector<ColliderRecord> staticRecords_;
        std::vector<std::uint32_t> staticOffsets_;
        std::vector<Entry> staticTail_;
        std::vector<Entry> moverPending_;
        std::vector<Entry> moverEntries_;
        PendingRemovals removing_;
        std::uint32_t moverFlagsAny_ = 0u;
        std::uint32_t moverFlagsAll_ = 0u;
        std::uint8_t staticLevels_ = 0u;
        std::uint8_t moverLevels_ = 0u;
    };

    std::unordered_map<IRWorld::Chunk::ChunkKey, std::size_t> m_chunks;
    std::vector<Partition> m_partitions;
    std::vector<std::size_t> m_freePartitions;
    std::vector<std::size_t> m_removingPartitions;
    std::uint64_t m_staticCompactions = 0;
    std::uint64_t m_staticRecordsExamined = 0;

    void flushStaticRemovals() {
        for (const std::size_t index : m_removingPartitions) {
            Partition &partition = m_partitions[index];
            if (partition.removing_.empty()) {
                continue;
            }
            const auto removed = [&partition](IREntity::EntityId id) {
                return partition.removing_.contains(id);
            };
            ++m_staticCompactions;
            m_staticRecordsExamined +=
                partition.staticRecords_.size() + partition.staticTail_.size();
            removeSortedStatics(partition, removed);
            std::erase_if(partition.staticTail_, [&](const Entry &entry) {
                return removed(entry.hit_.record_.id_);
            });
            partition.removing_.clear();
        }
        m_removingPartitions.clear();
    }

    static ColliderBox filedBox(const ColliderBox &box, IRMath::vec3 displacement) {
        return ColliderBox{
            IRMath::min(box.min_, box.min_ - displacement),
            IRMath::max(box.max_, box.max_ - displacement)
        };
    }

    static bool overlaps(const ColliderBox &left, const ColliderBox &right) {
        return left.min_.x <= right.max_.x && left.max_.x >= right.min_.x &&
               left.min_.y <= right.max_.y && left.max_.y >= right.min_.y &&
               left.min_.z <= right.max_.z && left.max_.z >= right.min_.z;
    }

    static IRMath::ivec3 floored(IRMath::vec3 value) {
        return IRMath::ivec3(
            static_cast<int>(IRMath::floor(value.x)),
            static_cast<int>(IRMath::floor(value.y)),
            static_cast<int>(IRMath::floor(value.z))
        );
    }

    template <typename Callback>
    static void forEachChunk(const ColliderBox &box, Callback callback) {
        const IRMath::ivec3 lo = IRWorld::Chunk::worldToChunk(floored(box.min_));
        const IRMath::ivec3 hi = IRWorld::Chunk::worldToChunk(floored(box.max_));
        for (int z = lo.z; z <= hi.z; ++z) {
            for (int y = lo.y; y <= hi.y; ++y) {
                for (int x = lo.x; x <= hi.x; ++x) {
                    const IRMath::ivec3 coord{x, y, z};
                    callback(coord, IRWorld::Chunk::pack(coord));
                }
            }
        }
    }

    static int levelEdge(const ColliderBox &box) {
        const IRMath::vec3 extent = box.max_ - box.min_;
        const float longest = IRMath::max(extent.x, IRMath::max(extent.y, extent.z));
        if (longest <= static_cast<float>(kFineCellEdge)) {
            return kFineCellEdge;
        }
        if (longest <= static_cast<float>(kCoarseCellEdge)) {
            return kCoarseCellEdge;
        }
        return 0;
    }

    static std::uint16_t slotFor(IRMath::ivec3 worldCell, IRMath::ivec3 chunkCoord, int edge) {
        const IRMath::ivec3 origin = IRWorld::Chunk::chunkOriginVoxel(chunkCoord);
        const int cellsPerAxis = kChunkEdge / edge;
        const int x = (worldCell.x - origin.x) / edge;
        const int y = (worldCell.y - origin.y) / edge;
        const int z = (worldCell.z - origin.z) / edge;
        const int offset = edge == kFineCellEdge ? 0 : kCoarseSlotOffset;
        return static_cast<std::uint16_t>(offset + x + cellsPerAxis * (y + cellsPerAxis * z));
    }

    template <typename Callback>
    static void
    forEachSlot(const ColliderBox &box, IRMath::ivec3 chunkCoord, int edge, Callback callback) {
        const IRMath::ivec3 origin = IRWorld::Chunk::chunkOriginVoxel(chunkCoord);
        const int chunkLast = kChunkEdge - 1;
        const IRMath::ivec3 rawLo = floored(box.min_);
        const IRMath::ivec3 rawHi = floored(box.max_);
        const IRMath::ivec3 lo{
            IRMath::clamp(rawLo.x, origin.x, origin.x + chunkLast),
            IRMath::clamp(rawLo.y, origin.y, origin.y + chunkLast),
            IRMath::clamp(rawLo.z, origin.z, origin.z + chunkLast)
        };
        const IRMath::ivec3 hi{
            IRMath::clamp(rawHi.x, origin.x, origin.x + chunkLast),
            IRMath::clamp(rawHi.y, origin.y, origin.y + chunkLast),
            IRMath::clamp(rawHi.z, origin.z, origin.z + chunkLast)
        };
        const IRMath::ivec3 first{
            origin.x + ((lo.x - origin.x) / edge) * edge,
            origin.y + ((lo.y - origin.y) / edge) * edge,
            origin.z + ((lo.z - origin.z) / edge) * edge
        };
        const IRMath::ivec3 last{
            origin.x + ((hi.x - origin.x) / edge) * edge,
            origin.y + ((hi.y - origin.y) / edge) * edge,
            origin.z + ((hi.z - origin.z) / edge) * edge
        };
        for (int z = first.z; z <= last.z; z += edge) {
            for (int y = first.y; y <= last.y; y += edge) {
                for (int x = first.x; x <= last.x; x += edge) {
                    callback(slotFor(IRMath::ivec3{x, y, z}, chunkCoord, edge));
                }
            }
        }
    }

    std::size_t acquirePartition(IRWorld::Chunk::ChunkKey key) {
        const auto found = m_chunks.find(key);
        if (found != m_chunks.end()) {
            return found->second;
        }
        std::size_t index;
        if (m_freePartitions.empty()) {
            index = m_partitions.size();
            m_partitions.emplace_back();
        } else {
            index = m_freePartitions.back();
            m_freePartitions.pop_back();
        }
        m_chunks.emplace(key, index);
        return index;
    }

    void insert(const ColliderHit &hit, bool mover) {
        const ColliderBox bounds = filedBox(hit.record_.box_, hit.displacement_);
        const int edge = levelEdge(bounds);
        forEachChunk(bounds, [&](IRMath::ivec3 chunkCoord, IRWorld::Chunk::ChunkKey key) {
            Partition &partition = m_partitions[acquirePartition(key)];
            std::vector<Entry> &entries = mover ? partition.moverPending_ : partition.staticTail_;
            if (edge == 0) {
                if (!mover) {
                    partition.staticLevels_ |= kChunkLevel;
                }
                entries.push_back(Entry{hit, bounds, kChunkSlot, detail::cellKey(chunkCoord)});
                return;
            }
            forEachSlot(bounds, chunkCoord, edge, [&](std::uint16_t slot) {
                if (!mover) {
                    partition.staticLevels_ |= edge == kFineCellEdge ? kFineLevel : kCoarseLevel;
                }
                const int cellsPerAxis = kChunkEdge / edge;
                const int local = slot - (edge == kFineCellEdge ? 0 : kCoarseSlotOffset);
                const IRMath::ivec3 localCell{
                    local % cellsPerAxis,
                    (local / cellsPerAxis) % cellsPerAxis,
                    local / (cellsPerAxis * cellsPerAxis)
                };
                entries.push_back(
                    Entry{hit, bounds, slot, detail::cellKey(chunkCoord * cellsPerAxis + localCell)}
                );
            });
        });
    }

    // Orders a partition's movers by slot, keeping insertion order within a
    // slot. A partition holding few movers takes an insertion sort, which
    // gives the same order without the counting sort's per-slot arrays.
    static void sortMovers(Partition &partition) {
        if (partition.moverPending_.size() > kInsertionSortMovers) {
            countingSortMovers(partition);
        } else {
            std::vector<Entry> &entries = partition.moverEntries_;
            entries.assign(partition.moverPending_.begin(), partition.moverPending_.end());
            for (std::size_t i = 1; i < entries.size(); ++i) {
                const Entry entry = entries[i];
                std::size_t j = i;
                for (; j > 0 && entries[j - 1].slot_ > entry.slot_; --j) {
                    entries[j] = entries[j - 1];
                }
                entries[j] = entry;
            }
        }
        partition.moverFlagsAny_ = 0u;
        partition.moverFlagsAll_ =
            partition.moverEntries_.empty() ? 0u : std::numeric_limits<std::uint32_t>::max();
        partition.moverLevels_ = 0u;
        for (const Entry &entry : partition.moverEntries_) {
            partition.moverFlagsAny_ |= entry.hit_.record_.flags_;
            partition.moverFlagsAll_ &= entry.hit_.record_.flags_;
            partition.moverLevels_ |= levelOf(entry.slot_);
        }
    }

    static void countingSortMovers(Partition &partition) {
        std::array<std::size_t, kSlotCount + 1> starts{};
        for (const Entry &entry : partition.moverPending_) {
            ++starts[entry.slot_ + 1];
        }
        for (std::size_t i = 1; i < starts.size(); ++i) {
            starts[i] += starts[i - 1];
        }
        partition.moverEntries_.resize(partition.moverPending_.size());
        std::array<std::size_t, kSlotCount + 1> cursor = starts;
        for (const Entry &entry : partition.moverPending_) {
            partition.moverEntries_[cursor[entry.slot_]++] = entry;
        }
    }

    static std::int64_t canonicalCellKey(const Entry &entry, const ColliderBox &queryBox) {
        const IRMath::vec3 intersectionMin = IRMath::max(entry.filedBox_.min_, queryBox.min_);
        const IRMath::ivec3 chunkCoord = IRWorld::Chunk::worldToChunk(floored(intersectionMin));
        if (entry.slot_ == kChunkSlot) {
            return detail::cellKey(chunkCoord);
        }
        const int edge = entry.slot_ < kCoarseSlotOffset ? kFineCellEdge : kCoarseCellEdge;
        const int cellsPerAxis = kChunkEdge / edge;
        const std::uint16_t slot = slotFor(floored(intersectionMin), chunkCoord, edge);
        const int local = slot - (edge == kFineCellEdge ? 0 : kCoarseSlotOffset);
        const IRMath::ivec3 localCell{
            local % cellsPerAxis,
            (local / cellsPerAxis) % cellsPerAxis,
            local / (cellsPerAxis * cellsPerAxis)
        };
        return detail::cellKey(chunkCoord * cellsPerAxis + localCell);
    }

    static void appendIfCanonical(
        const Entry &entry,
        const ColliderHit &queryHit,
        const ColliderBox &queryBox,
        IRMath::ivec3 chunkCoord,
        std::vector<ColliderHit> &out
    ) {
        if (entry.hit_.record_.id_ == queryHit.record_.id_ ||
            (queryHit.record_.mask_ & entry.hit_.record_.layer_) == 0u ||
            !overlaps(queryBox, entry.filedBox_)) {
            return;
        }
        const IRMath::vec3 intersectionMin = IRMath::max(entry.filedBox_.min_, queryBox.min_);
        if (IRWorld::Chunk::worldToChunk(floored(intersectionMin)) != chunkCoord ||
            entry.cellKey_ != canonicalCellKey(entry, queryBox)) {
            return;
        }
        out.push_back(entry.hit_);
    }

    static void querySlot(
        const std::vector<Entry> &entries,
        const ColliderHit &queryHit,
        const ColliderBox &queryBox,
        IRMath::ivec3 chunkCoord,
        std::uint16_t slot,
        std::vector<ColliderHit> &out
    ) {
        const auto first = std::lower_bound(
            entries.begin(),
            entries.end(),
            slot,
            [](const Entry &entry, std::uint16_t value) { return entry.slot_ < value; }
        );
        const auto last = std::upper_bound(
            first,
            entries.end(),
            slot,
            [](std::uint16_t value, const Entry &entry) { return value < entry.slot_; }
        );
        for (auto it = first; it != last; ++it) {
            appendIfCanonical(*it, queryHit, queryBox, chunkCoord, out);
        }
    }

    static void queryLevel(
        const std::vector<Entry> &entries,
        const ColliderHit &queryHit,
        const ColliderBox &queryBox,
        IRMath::ivec3 chunkCoord,
        int edge,
        std::vector<ColliderHit> &out
    ) {
        forEachSlot(queryBox, chunkCoord, edge, [&](std::uint16_t slot) {
            querySlot(entries, queryHit, queryBox, chunkCoord, slot, out);
        });
    }

    static std::uint8_t levelOf(std::uint16_t slot) {
        if (slot < kCoarseSlotOffset) {
            return kFineLevel;
        }
        return slot < kChunkSlot ? kCoarseLevel : kChunkLevel;
    }

    static void queryPresentLevels(
        const std::vector<Entry> &entries,
        std::uint8_t levels,
        const ColliderHit &queryHit,
        const ColliderBox &queryBox,
        IRMath::ivec3 chunkCoord,
        std::vector<ColliderHit> &out
    ) {
        if ((levels & kFineLevel) != 0u) {
            queryLevel(entries, queryHit, queryBox, chunkCoord, kFineCellEdge, out);
        }
        if ((levels & kCoarseLevel) != 0u) {
            queryLevel(entries, queryHit, queryBox, chunkCoord, kCoarseCellEdge, out);
        }
        if ((levels & kChunkLevel) != 0u) {
            querySlot(entries, queryHit, queryBox, chunkCoord, kChunkSlot, out);
        }
    }

    using SlotOffsets = std::array<std::uint32_t, kSlotCount + 1>;

    // Moves the tail into the sorted records, after the records already in
    // each slot and in tail order.
    static void mergeStaticTail(Partition &partition) {
        std::vector<ColliderRecord> &records = partition.staticRecords_;
        std::vector<std::uint32_t> &offsets = partition.staticOffsets_;
        if (offsets.empty()) {
            offsets.assign(kSlotCount + 1, 0u);
        }
        std::array<std::uint32_t, kSlotCount> added{};
        for (const Entry &entry : partition.staticTail_) {
            ++added[entry.slot_];
        }
        SlotOffsets merged{};
        for (std::size_t slot = 0; slot < kSlotCount; ++slot) {
            merged[slot + 1] = merged[slot] + (offsets[slot + 1] - offsets[slot]) + added[slot];
        }
        records.resize(records.size() + partition.staticTail_.size());
        // Every slot's start only moves up, so moving the highest slot first
        // never overwrites a record not yet moved.
        for (std::size_t slot = kSlotCount; slot-- > 0;) {
            const std::uint32_t begin = offsets[slot];
            const std::uint32_t end = offsets[slot + 1];
            if (merged[slot] != begin) {
                std::move_backward(
                    records.begin() + begin,
                    records.begin() + end,
                    records.begin() + merged[slot] + (end - begin)
                );
            }
        }
        SlotOffsets cursor{};
        for (std::size_t slot = 0; slot < kSlotCount; ++slot) {
            cursor[slot] = merged[slot] + (offsets[slot + 1] - offsets[slot]);
        }
        for (const Entry &entry : partition.staticTail_) {
            records[cursor[entry.slot_]++] = entry.hit_.record_;
        }
        std::copy(merged.begin(), merged.end(), offsets.begin());
        partition.staticTail_.clear();
    }

    template <typename Removed>
    static void removeSortedStatics(Partition &partition, Removed removed) {
        std::vector<ColliderRecord> &records = partition.staticRecords_;
        if (records.empty()) {
            return;
        }
        std::vector<std::uint32_t> &offsets = partition.staticOffsets_;
        std::uint32_t write = 0;
        for (std::size_t slot = 0; slot < kSlotCount; ++slot) {
            const std::uint32_t begin = offsets[slot];
            const std::uint32_t end = offsets[slot + 1];
            offsets[slot] = write;
            for (std::uint32_t read = begin; read < end; ++read) {
                if (!removed(records[read].id_)) {
                    records[write++] = records[read];
                }
            }
        }
        offsets[kSlotCount] = write;
        records.resize(write);
    }

    static int slotEdge(std::uint16_t slot) {
        return slot < kCoarseSlotOffset ? kFineCellEdge : kCoarseCellEdge;
    }

    // A sorted static's cell is the slot it sits in, so the pair is reported
    // from the slot holding the minimum corner of the two boxes' intersection.
    static void appendStaticIfCanonical(
        const ColliderRecord &record,
        std::uint16_t slot,
        const ColliderHit &queryHit,
        const ColliderBox &queryBox,
        IRMath::ivec3 chunkCoord,
        std::vector<ColliderHit> &out
    ) {
        if (record.id_ == queryHit.record_.id_ || (queryHit.record_.mask_ & record.layer_) == 0u ||
            !overlaps(queryBox, record.box_)) {
            return;
        }
        const IRMath::ivec3 corner = floored(IRMath::max(record.box_.min_, queryBox.min_));
        if (IRWorld::Chunk::worldToChunk(corner) != chunkCoord ||
            (slot != kChunkSlot && slotFor(corner, chunkCoord, slotEdge(slot)) != slot)) {
            return;
        }
        out.push_back(ColliderHit{record, IRMath::vec3(0.0f)});
    }

    static void queryStaticSlot(
        const Partition &partition,
        std::uint16_t slot,
        const ColliderHit &queryHit,
        const ColliderBox &queryBox,
        IRMath::ivec3 chunkCoord,
        std::vector<ColliderHit> &out
    ) {
        const std::uint32_t end = partition.staticOffsets_[slot + 1u];
        if (partition.removing_.empty()) {
            for (std::uint32_t i = partition.staticOffsets_[slot]; i < end; ++i) {
                appendStaticIfCanonical(
                    partition.staticRecords_[i],
                    slot,
                    queryHit,
                    queryBox,
                    chunkCoord,
                    out
                );
            }
        } else {
            for (std::uint32_t i = partition.staticOffsets_[slot]; i < end; ++i) {
                if (!partition.removing_.contains(partition.staticRecords_[i].id_)) {
                    appendStaticIfCanonical(
                        partition.staticRecords_[i],
                        slot,
                        queryHit,
                        queryBox,
                        chunkCoord,
                        out
                    );
                }
            }
        }
    }

    static void queryStaticLevels(
        const Partition &partition,
        const ColliderHit &queryHit,
        const ColliderBox &queryBox,
        IRMath::ivec3 chunkCoord,
        std::vector<ColliderHit> &out
    ) {
        for (const int edge : {kFineCellEdge, kCoarseCellEdge}) {
            const std::uint8_t level = edge == kFineCellEdge ? kFineLevel : kCoarseLevel;
            if ((partition.staticLevels_ & level) == 0u) {
                continue;
            }
            forEachSlot(queryBox, chunkCoord, edge, [&](std::uint16_t slot) {
                queryStaticSlot(partition, slot, queryHit, queryBox, chunkCoord, out);
            });
        }
        if ((partition.staticLevels_ & kChunkLevel) != 0u) {
            queryStaticSlot(partition, kChunkSlot, queryHit, queryBox, chunkCoord, out);
        }
    }

    static void clearPartition(Partition &partition) {
        partition.staticRecords_.clear();
        partition.staticOffsets_.clear();
        partition.staticTail_.clear();
        partition.moverPending_.clear();
        partition.moverEntries_.clear();
        partition.removing_.clear();
        partition.moverFlagsAny_ = 0u;
        partition.moverFlagsAll_ = 0u;
        partition.staticLevels_ = 0u;
        partition.moverLevels_ = 0u;
    }
};

namespace detail {
struct ColliderGridMaintenanceProbe {
    static std::pair<std::uint64_t, std::uint64_t> work(const ColliderGrid &grid) {
        return {grid.m_staticCompactions, grid.m_staticRecordsExamined};
    }
};

struct ColliderGridOccupancy {
    // At least as many as the hits `appendQuery` adds for the same arguments:
    // the entries in the cells the query reads, none of them tested. It costs a
    // fraction of the query, so a caller can skip one that cannot matter.
    static std::size_t hitBound(
        const ColliderGrid &grid,
        const ColliderHit &queryHit,
        std::uint32_t requiredFlags,
        std::uint32_t excludedFlags
    ) {
        const ColliderBox queryBox =
            ColliderGrid::filedBox(queryHit.record_.box_, queryHit.displacement_);
        std::size_t bound = 0;
        ColliderGrid::forEachChunk(
            queryBox,
            [&](IRMath::ivec3 chunkCoord, IRWorld::Chunk::ChunkKey key) {
                const auto found = grid.m_chunks.find(key);
                if (found == grid.m_chunks.end()) {
                    return;
                }
                const ColliderGrid::Partition &partition = grid.m_partitions[found->second];
                bound += partition.staticTail_.size();
                if (!partition.staticRecords_.empty()) {
                    const std::vector<std::uint32_t> &offsets = partition.staticOffsets_;
                    forEachSlotRun(
                        partition.staticLevels_,
                        queryBox,
                        chunkCoord,
                        [&](std::uint16_t first, std::uint16_t last) {
                            bound += offsets[last + 1u] - offsets[first];
                        }
                    );
                }
                if ((partition.moverFlagsAny_ & requiredFlags) == requiredFlags &&
                    (partition.moverFlagsAll_ & excludedFlags) == 0u) {
                    forEachSlotRun(
                        partition.moverLevels_,
                        queryBox,
                        chunkCoord,
                        [&](std::uint16_t first, std::uint16_t last) {
                            bound += moversIn(partition.moverEntries_, first, last);
                        }
                    );
                }
            }
        );
        return bound;
    }

  private:
    static std::size_t moversIn(
        const std::vector<ColliderGrid::Entry> &entries, std::uint16_t first, std::uint16_t last
    ) {
        const auto begin = std::lower_bound(
            entries.begin(),
            entries.end(),
            first,
            [](const ColliderGrid::Entry &entry, std::uint16_t slot) { return entry.slot_ < slot; }
        );
        const auto end = std::upper_bound(
            begin,
            entries.end(),
            last,
            [](std::uint16_t slot, const ColliderGrid::Entry &entry) { return slot < entry.slot_; }
        );
        return static_cast<std::size_t>(end - begin);
    }

    // The slots a query reads, as runs of consecutive slots: a level numbers
    // its cells along x first.
    template <typename Callback>
    static void forEachSlotRun(
        std::uint8_t levels, const ColliderBox &box, IRMath::ivec3 chunkCoord, Callback callback
    ) {
        const IRMath::ivec3 origin = IRWorld::Chunk::chunkOriginVoxel(chunkCoord);
        const IRMath::ivec3 end = origin + IRMath::ivec3(ColliderGrid::kChunkEdge - 1);
        const IRMath::ivec3 lo = IRMath::clamp(ColliderGrid::floored(box.min_), origin, end);
        const IRMath::ivec3 hi = IRMath::clamp(ColliderGrid::floored(box.max_), origin, end);
        for (const int edge : {ColliderGrid::kFineCellEdge, ColliderGrid::kCoarseCellEdge}) {
            if ((levels & (edge == ColliderGrid::kFineCellEdge ? ColliderGrid::kFineLevel
                                                               : ColliderGrid::kCoarseLevel)) ==
                0u) {
                continue;
            }
            const IRMath::ivec3 first = (lo - origin) / edge;
            const IRMath::ivec3 last = (hi - origin) / edge;
            for (int z = first.z; z <= last.z; ++z) {
                for (int y = first.y; y <= last.y; ++y) {
                    const IRMath::ivec3 row = origin + IRMath::ivec3(0, y, z) * edge;
                    callback(
                        ColliderGrid::slotFor(IRMath::ivec3(lo.x, row.y, row.z), chunkCoord, edge),
                        ColliderGrid::slotFor(IRMath::ivec3(hi.x, row.y, row.z), chunkCoord, edge)
                    );
                }
            }
        }
        if ((levels & ColliderGrid::kChunkLevel) != 0u) {
            callback(ColliderGrid::kChunkSlot, ColliderGrid::kChunkSlot);
        }
    }
};
} // namespace detail

} // namespace IRPrefab::Spatial

#endif /* COLLIDER_GRID_H */
