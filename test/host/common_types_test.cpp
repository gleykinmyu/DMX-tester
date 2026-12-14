#include "dmx/DmxFrame.hpp"
#include "types/EnumFlags.hpp"

#include <array>
#include <cstdint>
#include <type_traits>

namespace {
enum class Flag : std::uint8_t { A = 1, B = 2, Both = 3, C = 4 };
enum class Other : std::uint8_t { A = 1 };
static_assert(!std::is_constructible_v<util::EnumFlags<Flag>, Other>);
static_assert(!std::is_constructible_v<util::EnumFlags<Flag>, std::uint8_t>);
static_assert(!std::is_constructible_v<dmx::SourceId, dmx::UniverseId>);
}

int main() {
    util::EnumFlags<Flag> flags;
    if (!flags.empty()) return 1;
    flags.set(Flag::A);
    if (!flags.hasAny(Flag::Both) || flags.hasAll(Flag::Both)) return 2;
    flags |= Flag::B;
    if (!flags.hasAll(Flag::Both) || flags.value() != 3) return 3;
    auto combined = flags | Flag::C;
    if (combined.value() != 7 || flags.value() != 3) return 4;
    flags.reset(Flag::A);
    if (flags.hasAny(Flag::A) || !flags.hasAny(Flag::B)) return 5;
    flags.clear();
    if (!flags.empty()) return 6;

    dmx::DmxBuffer buffer;
    using dmx::Status;
    if (!buffer.values().empty()) return 7;
    std::array<dmx::DmxValue, 513> source{};
    source[0] = 17;
    source[1] = 23;
    source[511] = 255;
    if (buffer.assign(std::span{source}.first(512)) != Status::Ok ||
        buffer.slotCount() != 512 || buffer.values().back() != 255) return 8;
    if (buffer.assign(source) != Status::InvalidArgument ||
        buffer.resize(513) != Status::InvalidArgument ||
        buffer.slotCount() != 512 || buffer.values().back() != 255) return 9;
    if (buffer.assign(buffer.values().subspan(1, 2)) != Status::Ok ||
        buffer.slotCount() != 2 || buffer.values()[0] != 23) return 10;
    if (buffer.resize(1) != Status::Ok || buffer.resize(512) != Status::Ok ||
        buffer.values()[1] != 0 || buffer.values()[511] != 0) return 11;
    const auto& readOnly = buffer;
    static_assert(std::is_same_v<decltype(readOnly.values()), std::span<const dmx::DmxValue>>);
    buffer.clear();
    if (!buffer.values().empty() || buffer.assign({}) != Status::Ok) return 12;
    return 0;
}
