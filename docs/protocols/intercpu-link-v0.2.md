# InterCPU Link v0.2 — framing and transport architecture

Status: design baseline plus portable frame codec and session implementation. UART runtime, eRPC adapter and hardware validation are not implemented. Values below are initial protocol constants and remain subject to measured load/memory tests.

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

Server handlers validate and enqueue short domain commands; they must not make nested synchronous eRPC calls, wait for SD, block on lighting I/O, or call LVGL. Long operations return Accepted plus operation ID and later completion state. The server is single-worker initially. Each server request has a dedicated context (session, correlation, lease) even with only one worker. Never share a mutable current correlation across workers.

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

Header size 22 bytes. Maximum payload 576 bytes. Maximum decoded frame 602 bytes. Maximum COBS frame including delimiter 606 bytes. Worst-case 606 bytes occupies about 6.6 ms at 921600 8N1, so a bulk frame cannot monopolize the wire for longer than that (excluding scheduler/driver delays).

Channels and payload caps:

| Channel | ID | Types | Maximum payload | Semantics |
|---|---:|---|---:|---|
| Control | 0 | HELLO, SESSION_START, SESSION_ACK, HEARTBEAT, STREAM_ACK/NACK/CREDIT | 64 | highest priority |
| RPC | 1 | RPC_REQUEST, RPC_REPLY | 512 | reliable only through call timeout/result; no blind retransmit |
| Monitor | 2 | MONITOR_SNAPSHOT | 576 | latest-wins/coalescing |
| Recording | 3 | STREAM_DATA | 576 | ordered, loss visible, receiver backpressure |
| Playback | 4 | STREAM_DATA | 576 | ordered, credit-controlled prefetch |

Sequence detects loss/duplicates per sender direction and channel. Correlation ID is separate: client assigns it to each RPC request and server echoes it in the reply. This lets the client transport discard a late reply from a timed-out call rather than handing it to the next call. RPC correlation is not the same as frame sequence.

The codec rejects unknown versions/channels/types, invalid channel/type combinations, nonzero v1 flags, invalid session/correlation values, oversized or inconsistent lengths, malformed COBS and bad CRC. Unknown future flag bits are not silently ignored; version negotiation handles compatibility.

## 4. Frame types and handshake

- HELLO: Control, session_id=0. Carries node role, boot ID, attempt ID, contract compatibility ID, payload cap and incoming RPC window (see section 9); extended feature and credit negotiation is deferred.
- SESSION_START: Control, nonzero new session ID. Sent by S3 after receiving a compatible HELLO from the current ETH01 boot. Carries both boot IDs and negotiated limits.
- SESSION_ACK: Control, same session ID and boot IDs. ETH01 repeats ACK if the same SESSION_START is retransmitted.
- HEARTBEAT: Control, active session only. Initial proposal 500 ms interval, link considered down after 1500 ms without a valid peer heartbeat.
- STREAM_ACK/NACK/CREDIT: Control frames describing a channel and its transfer sequence/receiver capacity. Their exact payload schema is a follow-up item.

S3 is coordinator to avoid simultaneous session proposals. ETH01 does not accept data channels until it has received a valid SESSION_START and then a matching S3 HEARTBEAT. S3 waits for a matching ETH01 HEARTBEAT after SESSION_ACK. ETH01 enters READY on the S3 heartbeat and sends its own heartbeat first. Unbound HELLO during a live session is ignored to prevent delayed HELLO from tearing down current state. Reboot or lost peer is detected by heartbeat timeout (or an explicit local reset). Invalidate session, queues, pending RPC and credits; discard old-session frames and restart HELLO. Generate a fresh random session ID for every new negotiation. Never replay state-changing RPC calls automatically after reconnect; query authoritative state.

## 5. Routing and eRPC transport

The frame type routes RPC without parsing eRPC's private message header:
- RPC_REQUEST -> bounded server request mailbox.
- RPC_REPLY -> pending client context matched by session and correlation_id (initially one active context).
- A late or unknown correlation is counted and discarded.
- Client transport sends RPC_REQUEST with a new nonzero correlation_id; server request context captures it while receiving and echoes it on RPC_REPLY.
- Client transport waits only to a configured deadline (initial default 500 ms). A timeout means outcome unknown, not proof that the remote method did not execute.
- Server request queue, client reply slot and their buffers are bounded and reserved independently of bulk stream buffers.

ClientManager and BasicCodecFactory configuration still need an ESP-IDF-specific static-allocation audit. The native eRPC spike proves generated calls and timeout behavior on host, not the FreeRTOS runtime or zero-allocation behavior on ESP32.

## 6. Scheduling and backpressure

- Control is strict priority but rate-limited by protocol behavior.
- RPC is next priority.
- Recording and playback use a fair weighted/deficit scheduler so neither local bulk queue starves the other.
- Monitor snapshots are lowest priority and may be replaced by a newer snapshot before transmission.
- One frame is non-preemptible once UART transmission begins. The 576-byte cap bounds this blocking interval.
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

No UART driver, retransmission, eRPC transport adapter or hardware test is implemented yet.

## 9. LinkSession implementation and RPC scalability

Portable single-owner state machine in LinkSession.hpp. Down, Discover, AwaitAck, AwaitConfirm, AwaitPeerHeartbeat, Ready. The owner injects monotonic milliseconds and a fresh random nonzero boot ID (per boot) and attempt ID (per negotiation, never reuse); coordinator attempt ID is the session ID. No random generation or waiting inside LinkSession. Fresh local attempt is mandatory after expiry/reset. Poll retries control every 250 ms during discovery/START/ACK, heartbeat every 500 ms, expires after 1500 ms without phase progress or a new matching heartbeat. Owner must call expire before accepting data, flush old queued frames on state loss, and send confirmation heartbeat before application data. Duplicate/out-of-order heartbeat sequence does not refresh timeout. Sequence arithmetic uses modulo 2^32, half-range rule. A peer can reset without immediate detection; old in-flight traffic cannot be revoked remotely until reset is observed. No commands accepted before Ready.

Control payload for HELLO/START/ACK/HEARTBEAT (40 bytes): role u8 at 0 (display=1, engine=2), sender boot u64 at 1, sender attempt u64 at 9, target boot u64 at 17, target attempt u64 at 25, contract ID u32 at 33 (exact equality for this initial protocol), max payload u16 at 37, incoming RPC window u8 at 39. HELLO has zero target fields and session. START binds both attempts, ACK and heartbeat must match. All multibyte fields LE. Protocol minor/features/credits not yet negotiated; contract ID changes for incompatible schemas. Advertised incoming RPC window is separate from worker count and local outgoing capacity. Initial production value 1; test advertises 3 to verify future capability. Effective TX payload is min(local cap, peer cap, channel cap).

RPC scalability requirement: route by (session ID, initiator direction, correlation ID), never a mutable global current-request variable. Correlation is scoped to initiating node/session, never zero, never reused in session; re-establish session before wrap. Pending calls use a bounded table with compile-time maximum and negotiated active limit (initially 1). Each entry owns its deadline, result/transport status, expected eRPC reply identity and message lease. Server receives a per-request context (session/correlation/lease) and worker owns it until reply or release; reply order may differ from invocation order. One ClientManager per concurrently active lane or an explicitly verified thread-safe manager; do not share unprotected sequence/codec state. Increase concurrency only after measuring memory and preserving single-owner domain mutations; no nested synchronous RPC. Cancellation is local, does not imply remote rollback. Reserve reply capacity before accepting work. No implementation of table/router yet.

576-byte stream cap replaces 512/128 provisional caps to allow a complete 512-slot normalized DMX frame plus up to 64 bytes of stream metadata without fragmentation. RPC remains 512 bytes; control remains 64. Normalized stream format not frozen. COBS rejects embedded zeros; tests add max-size packet and actual CRC corruption. CI run 49502595884 and PR run 49502602463 passed the previous codec revision; updated codec/session CI pending.

## 10. Timer reuse

LinkSession now uses the imported MISC::MsTimer for phase timeout and TX scheduling. Time interface is monotonic modulo-2^32 milliseconds (not wall clock); timer's original zero sentinel can delay a deadline by 1 ms at wrap. Caller polls well within half the counter cycle. See ../architecture/embedded-reuse.md. ReplyTimer is available for future bounded safe retries, not for automatic state-changing RPC replay.

## 11. Router and pending table (portable first stage)

ChannelRouter classifies validated frames, enforces negotiated payload and active session, tracks incoming sequence independently per non-control channel (first accepted frame establishes baseline, modulo half-range arithmetic, gap count excludes frames coalesced before TX sequence assignment). Duplicate and stale sequence frames are dropped. Handshake is routed to LinkSession; stream control is classified but its duplicate/credit semantics remain unimplemented. FrameView borrows the parser buffer; the owner must transfer/copy into reserved storage before parser reuse. No queueing or buffer allocation is part of this class.

PendingRpcTable<Capacity> is a fixed std::array of outgoing call metadata; capacity 1 initially, test capacity 3. Uses StrongId correlation and imported MsTimer per call, distinct session and correlation. No heap, callbacks or payload storage. Deadline starts at admission and includes TX queue delay. Each admitted call receives next nonzero correlation, not reused in a session; on exhaustion start rejects and session must be renewed after outstanding calls are resolved. Local window is bounded by both free slots and negotiated peer receive window. Timeout/cancel releases the local pending-window count, not proof remote slot is free; receiver must reject or bound admission when busy (server-side request reservation/flow-control still pending). Terminal result remains until take, even across link loss/reconnect, so the owner can wake the correct caller. ReplyAccepted means accepted transport reply only; actual eRPC return/error, expected inner identity, message lease and task wakeup are adapter/worker responsibilities. Match reply after session routing and verify inner identity before acceptReply; no automatic replay. On session loss closeSession completes pending calls as LinkLost and clears the active window; owner flushes stale queued payloads. All table/router methods single owner. No thread safety claim. Out-of-order RPC completion is tested with three calls without implying parallel eRPC execution. Control sequence handling, stream queue/lease management, credits, TX scheduler and server admission remain next steps.

Previous LinkSession firmware/host CI passed in run 49506761388; timer import host jobs passed in runs 49508694528 and 49508704512. New table/router tests and MCU compilation require CI verification.


## 12. Buffer ownership and pools (portable first stage)

FrameCodec's decoded FrameView borrows the parser buffer. OwnedFrame<MaxPayload> provides explicit bounded storage and a validated copy boundary. Channel-specific pool aliases use ETL 20.48.1 fixed storage with move-only RAII leases. Control (64), RPC (512), and stream (576) are distinct pool types so bulk traffic cannot consume reserved control/RPC slots. Application capacities remain unset until measured. Pool lease destruction is not cross-task safe by itself: pool access must remain in one serialized owner context or use an external synchronization/release-marshalling adapter. See ../architecture/buffer-ownership-v0.1.md. Production mailboxes, UART DMA lifetime, TX completion retention, server admission, credit return and task synchronization remain unimplemented.

## 13. Portable TX scheduling and credit ledger

See [TX scheduler v0.1](tx-scheduler-v0.1.md). Control priority, independent RPC reply/request queues, bounded RPC burst, packet round robin between credited streams and bounded monitor service. Absolute cumulative frame and byte credits; session-scoped, no delta inflation. In-flight lease retained through driver completion. No UART driver, wire CREDIT payload, RPC cancellation from TX queue, stream ACK/retransmission, receiver admission coupling or task synchronization implemented yet.


## 14. Byte-stream endpoint and diagnostic UART integration

`LinkEndpoint<Window>` integrates framing, parser, session, router, scheduler and the pending table. All methods run in one owner context. RX handles arbitrary fragments, zero delimiters and overlong frames (discard until next delimiter). Requests and replies have dedicated bounded pools in each direction: local admission reserves client response storage, inbound admission reserves a reply lease and keeps per-request key/data until `reply`. Multiple requests can be delivered before reply; replies may complete out of order. The transport accepts opaque matching reply bytes, not an eRPC application result. Callers validate/consume results and release them explicitly; borrowed views cannot survive release/reset. Inbound duplicate correlations are rejected via monotonically increasing high-water mark, relying on FIFO request dispatch. If peer overflows admission it drops/counts request and caller times out (no silent replay). Cancelling/expiring removes queued unsent requests before wire sequence assignment; a request already on wire may execute. Terminal results survive session loss until released. No cross-task synchronization is provided. Stream routes/credits remain unintegrated at this layer (counted as unsupported). Handshake gates data until confirmation heartbeat is queued; control queue priority sends it first. In-flight wire buffer retained until matching driver completion even across reset.

`LinkBench` integrates ESP-IDF UART, role-specific provisional pins, fixed RX ring and one bounded TX frame at a time. BEN1 contract supports only diagnostic echo, three contexts, both initiators; not generated eRPC or a functional lighting service. Fault injection and saturated simulated wire tests are host-only. See [hardware checkpoint](../testing/intercpu-uart-bench.md) for scope, metrics and pass criteria. No extra Embedded code imported.
