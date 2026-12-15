# InterCPU Link v0.2 — framing and transport architecture

Status: design baseline plus portable frame codec implementation. UART runtime, eRPC adapter and hardware validation are not implemented. Values below are initial protocol constants and remain subject to measured load/memory tests.

## 1. Physical link

- display_s3 UART0: TX GPIO43, RX GPIO44.
- engine_eth01 UART1: TX GPIO4, RX GPIO35.
- Wiring: S3 TX -> ETH01 RX; ETH01 TX -> S3 RX; common ground.
- Full duplex, 921600 baud, 8 data bits, no parity, 1 stop bit (8N1).
- No RTS/CTS. Logical credits and bounded queues provide application-level backpressure.
- S3 sdkconfig selects USB Serial/JTAG console; ETH01 retains UART0 console. Thus the chosen inter-CPU ports do not consume the configured console UART. Verify board routing and boot logs on hardware before enabling the link.

One UART peripheral, one RX parser and one TX scheduler per MCU. No component other than the UART driver owns the hardware.

## 2. Node roles and execution model

Both nodes are symmetric eRPC peers, but the S3 is the link-session coordinator. Each node has one UART RX ingestion path, one frame parser/router, one TX scheduler, one eRPC server worker and one serialized eRPC client lane.

Do not initially use TransportArbitrator or ArbitratedClientManager. Our outer frame identifies RPC request versus reply. Separate custom eRPC transports use separate bounded request and reply mailboxes. RpcClientGate serializes all local generated-client calls: one outstanding synchronous request per node/direction. This avoids multiple callers racing on one ClientManager receive path and avoids coupling the first implementation to upstream arbitration behavior. The opposite node can issue a request concurrently because UART is full duplex and each MCU has its own client and server workers.

Server handlers validate and enqueue short domain commands; they must not make nested synchronous eRPC calls, wait for SD, block on lighting I/O, or call LVGL. Long operations return Accepted plus operation ID and later completion state. The server is single-worker initially. A server transport captures the request correlation ID on receive and echoes it on reply; this is safe only while one server worker processes one request at a time. Preserve that invariant until an explicit request-context design supports concurrency.

## 3. Wire frame

Frames are COBS-encoded and terminated by one zero byte. CRC is computed over the decoded header and payload, then appended little-endian. All multibyte fields are little-endian. Never serialize a native C++ struct with memcpy.

Decoded frame layout:

| Offset | Size | Field | Rule |
|---:|---:|---|---|
| 0 | 1 | version | 1 |
| 1 | 1 | channel | typed enum |
| 2 | 1 | type | typed enum, valid for channel |
| 3 | 1 | flags | must be zero in v1 |
| 4 | 8 | session_id | zero only for HELLO |
| 12 | 4 | sequence | monotonic per direction and channel within session |
| 16 | 4 | correlation_id | nonzero only for RPC request/reply; reply echoes request |
| 20 | 2 | payload_length | exact number of following payload bytes |
| 22 | N | payload | channel-bounded |
| 22+N | 4 | CRC32C | Castagnoli, init/final XOR 0xFFFFFFFF |

Header size 22 bytes. Maximum payload 512 bytes. Maximum decoded frame 538 bytes. Maximum COBS frame including delimiter 542 bytes. Worst-case 542 bytes occupies about 5.9 ms at 921600 8N1, so a bulk frame cannot monopolize the wire for longer than that (excluding scheduler/driver delays).

Channels and payload caps:

| Channel | ID | Types | Maximum payload | Semantics |
|---|---:|---|---:|---|
| Control | 0 | HELLO, SESSION_START, SESSION_ACK, HEARTBEAT, STREAM_ACK/NACK/CREDIT | 64 | highest priority |
| RPC | 1 | RPC_REQUEST, RPC_REPLY | 512 | reliable only through call timeout/result; no blind retransmit |
| Monitor | 2 | MONITOR_SNAPSHOT | 128 | latest-wins/coalescing |
| Recording | 3 | STREAM_DATA | 512 | ordered, loss visible, receiver backpressure |
| Playback | 4 | STREAM_DATA | 512 | ordered, credit-controlled prefetch |

Sequence detects loss/duplicates per sender direction and channel. Correlation ID is separate: client assigns it to each RPC request and server echoes it in the reply. This lets the client transport discard a late reply from a timed-out call rather than handing it to the next call. RPC correlation is not the same as frame sequence.

The codec rejects unknown versions/channels/types, invalid channel/type combinations, nonzero v1 flags, invalid session/correlation values, oversized or inconsistent lengths, malformed COBS and bad CRC. Unknown future flag bits are not silently ignored; version negotiation handles compatibility.

## 4. Frame types and handshake

- HELLO: Control, session_id=0. Carries node role, boot ID, protocol major/minor, eRPC IDL version/hash, capabilities and payload/credit limits.
- SESSION_START: Control, nonzero new session ID. Sent by S3 after receiving a compatible HELLO from the current ETH01 boot. Carries both boot IDs and negotiated limits.
- SESSION_ACK: Control, same session ID and boot IDs. ETH01 repeats ACK if the same SESSION_START is retransmitted.
- HEARTBEAT: Control, active session only. Initial proposal 500 ms interval, link considered down after 1500 ms without a valid peer heartbeat.
- STREAM_ACK/NACK/CREDIT: Control frames describing a channel and its transfer sequence/receiver capacity. Their exact payload schema is a follow-up item.

S3 is coordinator to avoid simultaneous session proposals. ETH01 does not accept data channels until it has received a valid SESSION_START and then a matching S3 HEARTBEAT. S3 enters READY after matching SESSION_ACK. ETH01 enters READY after that heartbeat. On either boot-ID change, protocol mismatch, heartbeat timeout or explicit reset, invalidate the session, clear channel queues and outstanding RPC state, discard old-session frames and restart HELLO. Generate a fresh random session ID for every new negotiation. Never replay state-changing RPC calls automatically after reconnect; query authoritative state.

## 5. Routing and eRPC transport

The frame type routes RPC without parsing eRPC's private message header:
- RPC_REQUEST -> bounded server request mailbox.
- RPC_REPLY -> current client reply mailbox, matched by correlation_id.
- A late or unknown correlation is counted and discarded.
- Client transport sends RPC_REQUEST with a new nonzero correlation_id; server transport captures it while receiving and echoes it on RPC_REPLY.
- Client transport waits only to a configured deadline (initial default 500 ms). A timeout means outcome unknown, not proof that the remote method did not execute.
- Server request queue, client reply slot and their buffers are bounded and reserved independently of bulk stream buffers.

ClientManager and BasicCodecFactory configuration still need an ESP-IDF-specific static-allocation audit. The native eRPC spike proves generated calls and timeout behavior on host, not the FreeRTOS runtime or zero-allocation behavior on ESP32.

## 6. Scheduling and backpressure

- Control is strict priority but rate-limited by protocol behavior.
- RPC is next priority.
- Recording and playback use a fair weighted/deficit scheduler so neither local bulk queue starves the other.
- Monitor snapshots are lowest priority and may be replaced by a newer snapshot before transmission.
- One frame is non-preemptible once UART transmission begins. The 512-byte cap bounds this blocking interval.
- Reserve control and RPC queue/buffer capacity; bulk queues cannot consume it.
- Recording/playback use receiver-advertised byte credits. Credit is returned only when the relevant downstream buffer is released. For recording, link acceptance and durable SD write acknowledgement are distinct: storage failure must stop/mark the recording incomplete, never silently report success.
- Reliable stream retransmission/window policy and exact ACK/credit payloads remain to be designed and tested. Do not implement unbounded retries.

## 7. Error and recovery rules

Counters: UART RX overflow, COBS errors, CRC errors, invalid header/version/type/session, sequence gaps, duplicate frames, queue full, stale RPC correlation, TX timeout, heartbeat loss, stream retransmission and storage failure.

- Invalid frame: drop it; do not pass partial payload upward.
- Sequence gap: increment channel-specific counter. Monitor requests a fresh snapshot. RPC resolves by bounded timeout. Recording/playback enter explicit gap/recovery path.
- RPC: never blindly retransmit a request after timeout because a non-idempotent method may already have executed. Use idempotency keys or query state for operations whose outcome matters.
- Session loss: fail pending RPC with link-down/timeout, invalidate stream generations and credits, clear stale queues. No stale-session data may reach LightingCore or Recorder/Playback.
- Physical DMX output policy on peer loss is separate and must not be changed by link reconnect.

## 8. Host/firmware implementation sequence

1. Pure COBS + CRC32C + frame codec (this change); host tests include vectors, zero-heavy payloads, max-size and malformed/corrupt frames.
2. Session state machine and per-channel sequence/credit accounting; host fault-injection tests.
3. Bounded fixed-capacity mailboxes and TX scheduler; test saturation and fairness.
4. eRPC ClientTransport/ServerTransport adapters with separate request/reply paths and correlation IDs; test late replies and concurrent opposite-direction calls.
5. ESP-IDF UART driver integration in PlatformIO; verify S3 UART0 console routing and ETH01 UART1 pins, RX overflow and reboot recovery.
6. Hardware tests under simultaneous Art-Net/DMX, recording and playback loads; measure latency, throughput, free heap, largest block and task stack high-water marks.

No UART driver, session machine, retransmission, eRPC transport adapter or hardware test is part of this change.
