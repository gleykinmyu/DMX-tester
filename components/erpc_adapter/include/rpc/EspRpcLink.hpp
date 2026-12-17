#pragma once
#include <cstdint>
namespace rpc {
// Explicit opt-in bench entry point. Call once after boot reporting.
[[nodiscard]] bool startEspRpcBench(bool display);
}
