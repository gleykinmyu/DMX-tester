#pragma once

#include <concepts>
#include <type_traits>
#include <etl/flags.h>

namespace util {

template<class E>
concept ScopedUnsignedEnum = std::is_enum_v<E> &&
    std::unsigned_integral<std::underlying_type_t<E>> &&
    (!std::same_as<std::underlying_type_t<E>, bool>) &&
    (!std::is_convertible_v<E, std::underlying_type_t<E>>);

// Explicit opt-in; no global bitwise operators for arbitrary enums.
// Only typed flags enter this API. Validate unknown wire bits in the decoder.
template<ScopedUnsignedEnum E>
class EnumFlags {
public:
    using value_type = std::underlying_type_t<E>;

    constexpr EnumFlags() noexcept = default;
    explicit constexpr EnumFlags(E flag) noexcept : bits_{raw(flag)} {}

    constexpr EnumFlags& set(E flag) noexcept {
        bits_.set(raw(flag));
        return *this;
    }
    constexpr EnumFlags& reset(E flag) noexcept {
        bits_.reset(raw(flag));
        return *this;
    }
    constexpr void clear() noexcept { bits_.clear(); }

    [[nodiscard]] constexpr bool hasAny(E mask) const noexcept {
        return bits_.test(raw(mask));
    }
    [[nodiscard]] constexpr bool hasAll(E mask) const noexcept {
        return (bits_.value() & raw(mask)) == raw(mask);
    }
    [[nodiscard]] constexpr bool empty() const noexcept {
        return bits_.value() == 0;
    }
    // Serialization / external API boundary only.
    [[nodiscard]] constexpr value_type value() const noexcept {
        return bits_.value();
    }
    constexpr EnumFlags& operator|=(E flag) noexcept { return set(flag); }
    friend constexpr EnumFlags operator|(EnumFlags flags, E flag) noexcept {
        return flags.set(flag);
    }
private:
    static constexpr value_type raw(E flag) noexcept {
        return static_cast<value_type>(flag);
    }
    etl::flags<value_type> bits_{};
};
} // namespace util
