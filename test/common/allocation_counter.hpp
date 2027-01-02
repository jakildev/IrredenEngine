#ifndef IR_TEST_ALLOCATION_COUNTER_H
#define IR_TEST_ALLOCATION_COUNTER_H

// PURPOSE: The witness for an allocation-free steady state. Counts the global
//   `operator new` calls the calling thread makes after construction;
//   allocation_counter.cpp replaces the global operator new/delete for the
//   whole IrredenEngineTest binary to feed it. AllocationLimit makes the same
//   calls fail on demand, for tests of a failed allocation.

#include <cstddef>

namespace IRTest {

class AllocationCounter {
  public:
    AllocationCounter();

    /// `operator new` calls on this thread since construction.
    std::size_t allocations() const;

  private:
    std::size_t m_start;
};

/// While alive, lets this thread make `allowed` more `operator new` calls and
/// throws std::bad_alloc from every later one. Scopes do not nest.
class AllocationLimit {
  public:
    explicit AllocationLimit(std::size_t allowed);
    ~AllocationLimit();

    /// Whether the limit has made a call fail.
    bool refused() const;

    AllocationLimit(const AllocationLimit &) = delete;
    AllocationLimit &operator=(const AllocationLimit &) = delete;
};

} // namespace IRTest

#endif /* IR_TEST_ALLOCATION_COUNTER_H */
