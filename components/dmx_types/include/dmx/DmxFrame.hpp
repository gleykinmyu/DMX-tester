#pragma once

#include "dmx/DmxBuffer.hpp"

namespace dmx {
// Mutable while being constructed by its owner; immutable after publication.
// The future pool/lease layer enforces publication and retention semantics.
struct DmxFrame {
    TimestampUs timestamp_us{};
    FrameSequence sequence{};
    SourceId sourceId{};
    DmxBuffer buffer{};
};
} // namespace dmx
