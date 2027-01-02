#ifndef SYSTEM_DISPATCH_LUA_OVERLAP_H
#define SYSTEM_DISPATCH_LUA_OVERLAP_H

// DISPATCH_LUA_OVERLAP turns the contact buffer that
// COLLISION_NOTE_PLATFORM fills into Lua-facing enter/exit callbacks.
//
// Handlers are registered by collision-LAYER PAIR (not per-entity): a creation
// calls `IRCollision.onOverlapEnter(layerA, layerB, fn)` and the binding stores
// the `sol::protected_function` here (see `lua_collision_bindings.hpp`). Keying
// by layer pair, held in this system's session-lifetime state, sidesteps the
// per-entity sol-handle lifetime problem entirely — handlers outlive any
// individual entity, and a dead entity simply produces no further contacts.
//
// The `sol::protected_function`s held here are freed when the SystemManager is
// destroyed, which `World` orders BEFORE the `sol::state` (`m_lua` leads the
// manager block in `world.hpp`) — so the refs into Lua are always released
// while the state is still open. Same lifetime contract the CommandManager
// relies on (`lua_command_bindings.hpp`).
//
// Enter/exit is derived at pair granularity, so an entity touching several
// others is tracked independently of its primary C_ContactEvent contact.

#include <irreden/ir_entity.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_profile.hpp>
#include <irreden/ir_system.hpp>

#include <irreden/update/components/component_contact_buffer.hpp>

#include <sol/sol.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <vector>

using namespace IRComponents;

namespace IRSystem {

namespace detail {

// Order-independent 64-bit key for a collision-layer pair. A handler
// registered for (A, B) matches a contact pair whose entities carry layers
// {A, B} regardless of which entity is `a_`.
inline std::uint64_t overlapLayerPairKey(std::uint32_t layerA, std::uint32_t layerB) {
    const std::uint32_t lo = layerA < layerB ? layerA : layerB;
    const std::uint32_t hi = layerA < layerB ? layerB : layerA;
    return (static_cast<std::uint64_t>(lo) << 32) | static_cast<std::uint64_t>(hi);
}

struct OverlapPair {
    IREntity::EntityId a_;
    IREntity::EntityId b_;
    std::uint32_t layerA_;
    std::uint32_t layerB_;

    bool operator==(const OverlapPair &other) const {
        return a_ == other.a_ && b_ == other.b_;
    }
};

inline bool overlapPairLess(const OverlapPair &a, const OverlapPair &b) {
    return a.a_ < b.a_ || (a.a_ == b.a_ && a.b_ < b.b_);
}

} // namespace detail

template <> struct System<DISPATCH_LUA_OVERLAP> {
    // One registered Lua handler. `layer1_` / `layer2_` are the layers as the
    // author ordered them in `onOverlapEnter(layer1, layer2, fn)`; the
    // dispatcher passes the entity on `layer1_` as the callback's first arg.
    struct Handler {
        std::uint32_t layer1_;
        std::uint32_t layer2_;
        sol::protected_function fn_;
    };

    // Layer-pair key → handlers, one map per edge of the contact lifecycle.
    std::unordered_map<std::uint64_t, std::vector<Handler>> enterHandlers_;
    std::unordered_map<std::uint64_t, std::vector<Handler>> exitHandlers_;

    // The previous rows retain their layers so an exit can still route after
    // the entities no longer have a current contact record.
    std::vector<detail::OverlapPair> previousPairs_;
    std::vector<detail::OverlapPair> currentPairs_;

    void registerEnterHandler(std::uint32_t layer1, std::uint32_t layer2, sol::protected_function fn) {
        addHandler(enterHandlers_, layer1, layer2, std::move(fn));
    }
    void registerExitHandler(std::uint32_t layer1, std::uint32_t layer2, sol::protected_function fn) {
        addHandler(exitHandlers_, layer1, layer2, std::move(fn));
    }

    // Sizes the pair list `tick` is about to fill. The batch is final by now:
    // its producers run earlier in the pipeline.
    void beginTick() {
        const C_ContactBuffer *buffer = IREntity::findSingleton<C_ContactBuffer>();
        if (buffer == nullptr || isQuiet(*buffer)) {
            return;
        }
        reserveCurrentPairs(buffer->records_.size() + buffer->heldPairs_.size());
    }

    // Filling the pair list allocates only when called without `beginTick`.
    void tick(C_ContactBuffer &buffer) {
        IR_PROFILE_FUNCTION(IR_PROFILER_COLOR_UPDATE);

        if (isQuiet(buffer)) {
            return;
        }

        currentPairs_.clear();
        for (const ContactRecord &record : buffer.records_) {
            if (record.self_ < record.other_) {
                currentPairs_.push_back(
                    detail::OverlapPair{
                        record.self_,
                        record.other_,
                        record.selfLayer_,
                        record.otherLayer_
                    }
                );
            } else {
                currentPairs_.push_back(
                    detail::OverlapPair{
                        record.other_,
                        record.self_,
                        record.otherLayer_,
                        record.selfLayer_
                    }
                );
            }
        }
        for (const HeldContactPair &held : buffer.heldPairs_) {
            currentPairs_.push_back(
                detail::OverlapPair{held.a_, held.b_, held.layerA_, held.layerB_}
            );
        }
        std::sort(currentPairs_.begin(), currentPairs_.end(), detail::overlapPairLess);
        currentPairs_.erase(
            std::unique(currentPairs_.begin(), currentPairs_.end()),
            currentPairs_.end()
        );

        std::size_t previousIndex = 0;
        for (const detail::OverlapPair &pair : currentPairs_) {
            while (previousIndex < previousPairs_.size() &&
                   detail::overlapPairLess(previousPairs_[previousIndex], pair)) {
                ++previousIndex;
            }
            if (previousIndex == previousPairs_.size() ||
                detail::overlapPairLess(pair, previousPairs_[previousIndex])) {
                invokeHandlers(enterHandlers_, pair);
            }
        }

        std::size_t currentIndex = 0;
        for (const detail::OverlapPair &pair : previousPairs_) {
            while (currentIndex < currentPairs_.size() &&
                   detail::overlapPairLess(currentPairs_[currentIndex], pair)) {
                ++currentIndex;
            }
            if (currentIndex == currentPairs_.size() ||
                detail::overlapPairLess(pair, currentPairs_[currentIndex])) {
                invokeHandlers(exitHandlers_, pair);
            }
        }

        previousPairs_.swap(currentPairs_);
    }

    static SystemId create() {
        return registerSystem<DISPATCH_LUA_OVERLAP, C_ContactBuffer>("DispatchLuaOverlap");
    }

  private:
    // With no records and the held pairs unchanged, no contact began or ended.
    static bool isQuiet(const C_ContactBuffer &buffer) {
        return buffer.records_.empty() && !buffer.heldPairsChanged_;
    }

    // `pairBound` counts pairs before duplicates are removed. At least doubling
    // keeps a contact count that creeps up from reallocating on every update.
    void reserveCurrentPairs(std::size_t pairBound) {
        if (pairBound <= currentPairs_.capacity()) {
            return;
        }
        // Emptied first, so growth does not copy the pairs of two updates ago.
        currentPairs_.clear();
        currentPairs_.reserve(IRMath::max(pairBound, 2 * currentPairs_.capacity()));
    }

    static void addHandler(
        std::unordered_map<std::uint64_t, std::vector<Handler>> &handlers,
        std::uint32_t layer1,
        std::uint32_t layer2,
        sol::protected_function fn
    ) {
        handlers[detail::overlapLayerPairKey(layer1, layer2)].push_back(
            Handler{layer1, layer2, std::move(fn)}
        );
    }

    static void invokeHandlers(
        const std::unordered_map<std::uint64_t, std::vector<Handler>> &handlers,
        const detail::OverlapPair &pair
    ) {
        auto it = handlers.find(detail::overlapLayerPairKey(pair.layerA_, pair.layerB_));
        if (it == handlers.end()) {
            return;
        }
        for (const Handler &handler : it->second) {
            // Pass the entity on the handler's `layer1_` first. When the
            // pair's `a_` is on `layer1_` the canonical order already matches;
            // otherwise `a_` is on `layer2_`, so swap. Same-layer handlers
            // (layer1_ == layer2_) take the canonical (a_, b_) branch.
            IREntity::EntityId first = pair.a_;
            IREntity::EntityId second = pair.b_;
            if (handler.layer1_ != pair.layerA_) {
                first = pair.b_;
                second = pair.a_;
            }
            sol::protected_function_result result =
                handler.fn_(static_cast<lua_Integer>(first), static_cast<lua_Integer>(second));
            if (!result.valid()) {
                sol::error err = result;
                IRE_LOG_ERROR("Lua overlap handler error: {}", err.what());
            }
        }
    }
};

} // namespace IRSystem

#endif /* SYSTEM_DISPATCH_LUA_OVERLAP_H */
