#pragma once

#include "dmx/Types.hpp"
#include "dmx/Status.hpp"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstring>
#include <span>

namespace dmx {
inline constexpr std::size_t kMaxSlots = 512;

class DmxBuffer {
public:
    [[nodiscard]] constexpr std::size_t slotCount() const noexcept {
        return count_;
    }
    // Only valid slots, indexed from zero. Views borrow this buffer.
    [[nodiscard]] constexpr std::span<DmxValue> values() noexcept {
        return {data_.data(), count_};
    }
    [[nodiscard]] constexpr std::span<const DmxValue> values() const noexcept {
        return {data_.data(), count_};
    }
    [[nodiscard]] Status assign(std::span<const DmxValue> source) noexcept {
        if (source.size() > kMaxSlots) return Status::InvalidArgument;
        // Support overlapping views into this buffer without extra storage.
        if (!source.empty()) std::memmove(data_.data(), source.data(), source.size());
        count_ = static_cast<std::uint16_t>(source.size());
        return Status::Ok;
    }
    // Newly exposed slots are initialized to zero, never stale data.
    [[nodiscard]] constexpr Status resize(std::size_t count) noexcept {
        if (count > kMaxSlots) return Status::InvalidArgument;
        if (count > count_) std::fill(data_.begin() + count_, data_.begin() + count, DmxValue{0});
        count_ = static_cast<std::uint16_t>(count);
        return Status::Ok;
    }
    constexpr void clear() noexcept { count_ = 0; }
private:
    std::array<DmxValue, kMaxSlots> data_{};
    std::uint16_t count_{};
};
} // namespace dmx
