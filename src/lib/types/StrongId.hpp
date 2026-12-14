#pragma once

#include <concepts>
#include <cstdint>
#include <type_traits>

namespace util {

template<class Tag, std::unsigned_integral T = std::uint32_t>
    requires (!std::same_as<T, bool>)
class StrongId {
public:
    using value_type = T;

    constexpr StrongId() noexcept = default;
    explicit constexpr StrongId(T value) noexcept : value_{value} {}

    [[nodiscard]] constexpr T value() const noexcept { return value_; }
    friend constexpr bool operator==(StrongId, StrongId) noexcept = default;

private:
    T value_{};
};

} // namespace util
