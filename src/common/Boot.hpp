#pragma once
#include <cstdint>

namespace dmx {
enum class NodeRole : std::uint8_t { DisplayS3, EngineEth01 };
void reportBoot(NodeRole role);
}
