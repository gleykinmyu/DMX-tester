# ADR-001 — Embedded RPC framework

Status: Accepted by project owner; integration validation pending.

## Decision
Use EmbeddedRPC/eRPC for typed bidirectional remote procedure calls between display_s3 and engine_eth01. Both remain ESP-IDF firmware environments in one root PlatformIO project. ESP-Hosted is not selected.

Use upstream eRPC and matching erpcgen versions, pinned after a successful integration spike. Keep transport and platform adaptation separate from upstream code. Evaluate the FreeRTOS port, TransportArbitrator and ArbitratedClientManager with actual simultaneous calls; do not assume arbitrary reentrancy or bounded waiting.

eRPC handles control calls and serialization, not unrestricted remote RAM or continuous lighting data. Implement a shared link multiplexer over ESP-IDF UART and dedicated monitor, recording and playback channels. COBS and CRC are proposed framing choices; see [InterCPU architecture](../protocols/intercpu-architecture-v0.1.md).

## Rationale
Typed IDL, generated client/server interfaces, configurable embedded runtime and bidirectional call infrastructure fit user-defined services better than ESP-Hosted's host/coproc model.

## Acceptance gate
Both environments build; bidirectional concurrent calls complete under streaming load; peer reset and missing responses recover without indefinitely blocked tasks; measured RAM/stack headroom and throughput are acceptable. Confirm the selected upstream license and retain notices. No hardware test or compile has yet been performed.
