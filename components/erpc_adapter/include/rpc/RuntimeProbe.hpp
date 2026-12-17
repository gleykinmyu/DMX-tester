#pragma once

namespace rpc {
// Startup-only, single caller. Local generated scalar RPC round trip;
// exercises the linked runtime but neither UART nor concurrent workers.
[[nodiscard]] bool runtimeProbe();
}
