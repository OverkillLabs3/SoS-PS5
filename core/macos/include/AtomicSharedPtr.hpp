#ifndef CORE_MACOS_INCLUDE_ATOMICSHAREDPTR_HPP
#define CORE_MACOS_INCLUDE_ATOMICSHAREDPTR_HPP

#include <atomic>
#include <memory>
#include <thread>
#include <utility>
#include <version>

// std::atomic<std::shared_ptr<T>> of C++20, which libc++ does not have. The compiler includes this file on its own where
// it is needed, see core/libs/CMakeLists.txt.
#if !defined(__cpp_lib_atomic_shared_ptr)
template <class TValue>
struct std::atomic<std::shared_ptr<TValue>> {
    using value_type = std::shared_ptr<TValue>;
    static constexpr bool is_always_lock_free = false;

    constexpr atomic() noexcept = default;
    atomic(value_type desired) noexcept : value(std::move(desired)) {}
    atomic(const atomic&) = delete;
    atomic& operator=(const atomic&) = delete;

    bool is_lock_free() const noexcept { return false; }

    value_type load(std::memory_order = std::memory_order_seq_cst) const noexcept {
        const Guard guard(lock);
        return value;
    }
    operator value_type() const noexcept { return load(); }

    void store(value_type desired, std::memory_order = std::memory_order_seq_cst) noexcept {
        // The previous value goes after the lock is open again: its destructor can take long.
        const Guard guard(lock);
        value.swap(desired);
    }
    void operator=(value_type desired) noexcept { store(std::move(desired)); }

    value_type exchange(value_type desired, std::memory_order = std::memory_order_seq_cst) noexcept {
        const Guard guard(lock);
        value.swap(desired);
        return desired;
    }

    bool compare_exchange_strong(value_type& expected, value_type desired, std::memory_order = std::memory_order_seq_cst, std::memory_order = std::memory_order_seq_cst) noexcept {
        value_type previous;
        const Guard guard(lock);
        if (value == expected && !value.owner_before(expected) && !expected.owner_before(value)) {
            value.swap(desired);
            return true;
        }
        previous = std::move(expected);
        expected = value;
        return false;
    }
    bool compare_exchange_weak(value_type& expected, value_type desired, std::memory_order success = std::memory_order_seq_cst, std::memory_order failure = std::memory_order_seq_cst) noexcept {
        return compare_exchange_strong(expected, std::move(desired), success, failure);
    }

private:
    struct Guard {
        explicit Guard(std::atomic_flag& flag) noexcept : flag(flag) {
            for (unsigned spin = 0; flag.test_and_set(std::memory_order_acquire); ++spin) if (spin >= 64) std::this_thread::yield();
        }
        ~Guard() { flag.clear(std::memory_order_release); }
        std::atomic_flag& flag;
    };

    mutable std::atomic_flag lock = ATOMIC_FLAG_INIT;
    value_type value;
};
#endif

#endif
