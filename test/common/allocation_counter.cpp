#include "common/allocation_counter.hpp"

#include <cstdlib>
#include <new>

namespace {

constexpr std::size_t kUnlimited = ~std::size_t{0};

thread_local std::size_t t_allocations = 0;
// The value of t_allocations at which operator new starts to fail.
thread_local std::size_t t_allocationLimit = kUnlimited;
thread_local bool t_allocationRefused = false;

void *countedAllocate(std::size_t size) {
    if (t_allocations >= t_allocationLimit) {
        t_allocationRefused = true;
        throw std::bad_alloc();
    }
    ++t_allocations;
    if (size == 0) {
        size = 1;
    }
    while (true) {
        if (void *memory = std::malloc(size)) {
            return memory;
        }
        std::new_handler handler = std::get_new_handler();
        if (handler == nullptr) {
            throw std::bad_alloc();
        }
        handler();
    }
}

} // namespace

// The default nothrow forms route through these. The over-aligned forms do
// not, and stay uncounted.
void *operator new(std::size_t size) {
    return countedAllocate(size);
}

void *operator new[](std::size_t size) {
    return countedAllocate(size);
}

void operator delete(void *memory) noexcept {
    std::free(memory);
}

void operator delete[](void *memory) noexcept {
    std::free(memory);
}

void operator delete(void *memory, std::size_t) noexcept {
    std::free(memory);
}

void operator delete[](void *memory, std::size_t) noexcept {
    std::free(memory);
}

namespace IRTest {

AllocationCounter::AllocationCounter()
    : m_start(t_allocations) {}

std::size_t AllocationCounter::allocations() const {
    return t_allocations - m_start;
}

AllocationLimit::AllocationLimit(std::size_t allowed) {
    t_allocationLimit = t_allocations + allowed;
    t_allocationRefused = false;
}

bool AllocationLimit::refused() const {
    return t_allocationRefused;
}

AllocationLimit::~AllocationLimit() {
    t_allocationLimit = kUnlimited;
}

} // namespace IRTest
