#include "common/allocation_counter.hpp"

#include <cstdlib>
#include <new>

namespace {

thread_local std::size_t t_allocations = 0;

void *countedAllocate(std::size_t size) {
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

void *countedAllocateNoThrow(std::size_t size) noexcept {
    try {
        return countedAllocate(size);
    } catch (...) {
        return nullptr;
    }
}

} // namespace

// The nothrow forms are replaced too: AddressSanitizer's own do not route
// through the plain forms, and the deletes below may only free malloc memory.
// The over-aligned forms are not replaced, and stay uncounted.
void *operator new(std::size_t size) {
    return countedAllocate(size);
}

void *operator new[](std::size_t size) {
    return countedAllocate(size);
}

void *operator new(std::size_t size, const std::nothrow_t &) noexcept {
    return countedAllocateNoThrow(size);
}

void *operator new[](std::size_t size, const std::nothrow_t &) noexcept {
    return countedAllocateNoThrow(size);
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

} // namespace IRTest
