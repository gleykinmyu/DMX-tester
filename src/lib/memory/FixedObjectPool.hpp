#pragma once

#include <etl/pool.h>
#include <cstddef>
#include <limits>
#include <memory>
#include <type_traits>
#include <utility>

namespace util {

// Fixed-capacity ETL storage with move-only RAII ownership.
// One serialized owner context by default: all acquire/release operations,
// including Lease destruction, must be serialized externally if shared.
// The pool must outlive every Lease obtained from it.
template<typename T, std::size_t Capacity>
class FixedObjectPool {
    static_assert(Capacity > 0, "FixedObjectPool capacity must be non-zero");
    static_assert(std::is_nothrow_default_constructible_v<T>,
                  "Pooled objects must be nothrow default constructible");
    static_assert(std::is_nothrow_destructible_v<T>,
                  "Pooled objects must be nothrow destructible");

public:
    class Lease {
    public:
        Lease() noexcept = default;
        ~Lease() { reset(); }

        Lease(const Lease&) = delete;
        Lease& operator=(const Lease&) = delete;

        Lease(Lease&& other) noexcept
            : owner_(std::exchange(other.owner_, nullptr)),
              object_(std::exchange(other.object_, nullptr)) {}

        Lease& operator=(Lease&& other) noexcept {
            if (this != &other) {
                reset();
                owner_ = std::exchange(other.owner_, nullptr);
                object_ = std::exchange(other.object_, nullptr);
            }
            return *this;
        }

        [[nodiscard]] T* get() const noexcept { return object_; }
        [[nodiscard]] T& operator*() const noexcept { return *object_; }
        [[nodiscard]] T* operator->() const noexcept { return object_; }
        [[nodiscard]] explicit operator bool() const noexcept { return object_ != nullptr; }

        void reset() noexcept {
            if (owner_ != nullptr) {
                auto* owner = std::exchange(owner_, nullptr);
                auto* object = std::exchange(object_, nullptr);
                owner->release(object);
            }
        }

    private:
        friend class FixedObjectPool;
        Lease(FixedObjectPool& owner, T* object) noexcept
            : owner_(&owner), object_(object) {}

        FixedObjectPool* owner_{};
        T* object_{};
    };

    FixedObjectPool() noexcept = default;
    ~FixedObjectPool() = default;

    FixedObjectPool(const FixedObjectPool&) = delete;
    FixedObjectPool& operator=(const FixedObjectPool&) = delete;
    FixedObjectPool(FixedObjectPool&&) = delete;
    FixedObjectPool& operator=(FixedObjectPool&&) = delete;

    [[nodiscard]] Lease tryAcquire() noexcept {
        // ETL's checked allocate path asserts on exhaustion. Check first in
        // this single-owner context and report ordinary resource exhaustion.
        if (storage_.available() == 0u) {
            noteFailure();
            return {};
        }
        T* object = storage_.allocate();
        if (object == nullptr) {
            noteFailure();
            return {};
        }
        std::construct_at(object);
        const auto used = storage_.size();
        if (used > highWatermark_) highWatermark_ = used;
        return Lease{*this, object};
    }

    [[nodiscard]] static constexpr std::size_t capacity() noexcept { return Capacity; }
    [[nodiscard]] std::size_t available() const noexcept { return storage_.available(); }
    [[nodiscard]] std::size_t inUse() const noexcept { return storage_.size(); }
    [[nodiscard]] std::size_t highWatermark() const noexcept { return highWatermark_; }
    [[nodiscard]] std::size_t failedAcquires() const noexcept { return failedAcquires_; }

private:
    void release(T* object) noexcept {
        std::destroy_at(object);
        storage_.release(object);
    }

    void noteFailure() noexcept {
        if (failedAcquires_ != std::numeric_limits<std::size_t>::max())
            ++failedAcquires_;
    }

    etl::pool<T, Capacity> storage_{};
    std::size_t highWatermark_{};
    std::size_t failedAcquires_{};
};

} // namespace util
