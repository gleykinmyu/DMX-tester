#include "dmx/DmxFrame.hpp"
#include "types/EnumFlags.hpp"

#include <type_traits>

namespace {
enum class Flag : std::uint8_t { A = 1, B = 2, Both = 3 };
constexpr bool testFlags() {
    util::EnumFlags<Flag> f{Flag::A};
    f |= Flag::B;
    if (!f.hasAll(Flag::Both)) return false;
    f.reset(Flag::A);
    return !f.hasAny(Flag::A) && f.hasAny(Flag::B);
}
static_assert(testFlags());
static_assert(sizeof(util::EnumFlags<Flag>) == sizeof(std::uint8_t));
static_assert(sizeof(dmx::DmxBuffer) == 514);
static_assert(sizeof(dmx::DmxFrame) <= 544);
static_assert(!std::is_convertible_v<dmx::SourceId, dmx::SinkId>);
}
