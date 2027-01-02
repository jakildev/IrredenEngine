#ifndef IR_THREAD_SAFETY_H
#define IR_THREAD_SAFETY_H

#include <mutex>

// Lock contracts for Clang's -Wthread-safety analysis. Only
// scripts/check_thread_safety.py defines IR_THREAD_SAFETY_ANALYSIS. Every other
// compile sees empty macros and a plain std::unique_lock.

#if defined(IR_THREAD_SAFETY_ANALYSIS)

#if !defined(__clang__) || !defined(_LIBCPP_VERSION)
#error "IR_THREAD_SAFETY_ANALYSIS needs Clang with libc++"
#elif !__has_attribute(guarded_by) || !__has_attribute(requires_capability) ||                     \
    !__has_attribute(acquire_capability) || !__has_attribute(release_capability) ||                \
    !__has_attribute(scoped_lockable)
#error "IR_THREAD_SAFETY_ANALYSIS needs the Clang thread-safety attributes"
#endif

/// The member may be read or written only while @p mutex is held.
#define IR_GUARDED_BY(mutex) __attribute__((guarded_by(mutex)))
/// The caller must hold @p mutex. On a lambda it goes after the parameter list.
#define IR_REQUIRES(mutex) __attribute__((requires_capability(mutex)))

namespace IRThreadSafety {

/// libc++'s std::unique_lock carries no capability annotations. This adds them
/// and stays convertible to the std::unique_lock a condition variable takes.
/// Declared but never defined, so it cannot reach a linked program.
class __attribute__((scoped_lockable)) UniqueLock : public std::unique_lock<std::mutex> {
  public:
    explicit UniqueLock(std::mutex &mutex) __attribute__((acquire_capability(mutex)));
    ~UniqueLock() __attribute__((release_capability()));
    void lock() __attribute__((acquire_capability()));
    void unlock() __attribute__((release_capability()));
};

} // namespace IRThreadSafety

#else

#define IR_GUARDED_BY(mutex)
#define IR_REQUIRES(mutex)

namespace IRThreadSafety {

using UniqueLock = std::unique_lock<std::mutex>;

} // namespace IRThreadSafety

#endif

#endif /* IR_THREAD_SAFETY_H */
