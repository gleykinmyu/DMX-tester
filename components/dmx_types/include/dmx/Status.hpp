#pragma once

#include <cstdint>

namespace dmx {
// Application status, not a wire ABI. RPC mappings are explicit.
enum class Status : std::uint8_t {
    Ok,
    InvalidArgument,
    NotFound,
    AlreadyExists,
    InvalidState,
    ResourceExhausted,
    Timeout,
    Unavailable,
    NotSupported,
    Conflict,
    IoError
};
} // namespace dmx
