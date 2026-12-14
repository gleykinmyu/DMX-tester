#pragma once

#include "types/StrongId.hpp"
#include <cstdint>

namespace dmx {
// Opaque identifiers, not protocol addresses or array indices.
// Generation/invalid-handle semantics belong to the owning registry.
using SourceId = util::StrongId<struct SourceTag, std::uint32_t>;
using SinkId = util::StrongId<struct SinkTag, std::uint32_t>;
using UniverseId = util::StrongId<struct UniverseTag, std::uint32_t>;
using SubscriptionId = util::StrongId<struct SubscriptionTag, std::uint32_t>;

using DmxValue = std::uint8_t;
using TimestampUs = std::uint64_t;
using FrameSequence = std::uint32_t;

enum class Protocol : std::uint8_t {
    Dmx, ArtNet, Sacn
};
enum class MergePolicy : std::uint8_t {
    Select, Htp, Ltp, Priority
};
} // namespace dmx
