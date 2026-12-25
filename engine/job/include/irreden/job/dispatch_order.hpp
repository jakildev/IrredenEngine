#ifndef DISPATCH_ORDER_H
#define DISPATCH_ORDER_H

#include <compare>
#include <cstdint>

namespace IRJob::detail {

/// Position of the running code in the order a serial run would reach it.
/// Engine-internal: `EntityManager` sorts staged changes by it.
struct DispatchOrder {
    /// Rises when a dispatch starts and again once it has joined.
    std::uint64_t sequence_ = 0;
    /// Start of the running chunk, as an offset into the dispatched range.
    std::uint32_t begin_ = 0;

    auto operator<=>(const DispatchOrder &) const = default;
};

/// The calling thread's position. Code between two dispatches sorts after
/// every chunk of the first and before every chunk of the second.
DispatchOrder currentDispatchOrder();

/// True while the calling thread runs a dispatch body, on a worker or in
/// place on the dispatching thread.
bool isInsideDispatch();

} // namespace IRJob::detail

#endif /* DISPATCH_ORDER_H */
