# InterCPU architecture v0.1

Status: design proposal; eRPC selection accepted (ADR-001). Wire details and quantitative targets provisional until tested.

## Ownership and service contracts
Both nodes host local services and typed remote proxies. The S3 owns UI, files, orientation and brightness; ETH01 owns lighting state, network, DMX, playback timing and flashlight outputs. Only the owner mutates authoritative state. RPC handlers validate and enqueue domain commands; a response distinguishes accepted from applied. No RPC waits in LVGL, lighting I/O, core owner or storage worker. Dedicated RPC workers may block only with bounded deadlines. Avoid nested synchronous RPC calls between handlers. Use eRPC IDL with stable service/method identifiers, explicit bounded arrays and status codes; generate both sides from the same pinned erpcgen version. Do not send C++ objects, pointers or native struct layout over the wire.

Suggested services: System (both nodes: identity, health, capabilities); Engine (ETH01); Network; ArtNet; Dmx; Routing; Generator; Recorder; Playback; Peripheral; Storage (S3, bounded file operations if needed). sACN and RDM capabilities may be absent initially. Named remote resources expose read/write ranges, bounds, access policy and state revisions; no unrestricted memory access. Read-only mirrored state is versioned by owner and boot session. UI subscribes to snapshots; stale state is explicitly marked. Mutations can carry expected revision to prevent lost updates. Commands are acknowledged separately from their resulting state events.

## Link and multiplexing
UART0 S3 GPIO43/44 to UART1 ETH01 GPIO4/35, 921600 8N1 full duplex, subject to board/console validation. One UART RX parser and one TX scheduler per node own the hardware. eRPC Transport adapter sees only complete RPC payloads from its logical channel. TransportArbitrator / ArbitratedClientManager are integration candidates; verify concurrent calls and finite cancellation/recovery without modifying upstream unless unavoidable.

Logical channels (provisional IDs):
0 link management (HELLO, heartbeat, reset, credits);
1 RPC (eRPC payload, requests and replies);
2 state/monitor (latest snapshot, coalescing);
3 recording (ordered timestamped events, gap detection);
4 playback (reliable ordered chunks, credit-controlled).
Separate recording from monitoring; never silently coalesce recorded events. Each channel has bounded queues and explicit overflow policy. Control traffic has bounded latency; use weighted scheduling and cap nonpreemptible frame length so bulk cannot starve RPC or recording. Reserve control buffers independently from bulk. Credit is receiver capacity in bytes or frames (one unit defined per stream), not an acknowledgement of durable SD storage.

Proposed envelope before COBS encoding: version u8, channel u8, kind u8, flags u8, session u64, sequence u32, payload length u16, payload, CRC32C u32. All multibyte envelope fields little-endian. Zero delimiter after COBS frame; reject malformed frames, wrong length, unsupported channel, bad CRC, oversized payload and old session. Proposed maximum payload 1024 bytes for initial tests; negotiated limits must be respected. Fragment or bound eRPC messages above this size, with a specific fragmentation design if needed. No native struct memcpy. Session derived from both boot identities or negotiated unique identifier; handshake frames use a defined bootstrap convention. Sequence scope per session/channel/direction. eRPC owns internal request correlation; application command IDs may be used for duplicate-sensitive operations. Link retries must not execute a non-idempotent method twice. CRC32C polynomial/test vectors and full wire layout to be specified separately.

## Startup and failure
Link state: DOWN -> HANDSHAKE -> READY; failure or changed boot ID -> DOWN. Exchange protocol and IDL compatibility version, role, boot ID, feature bits, payload/credit limits. Reject incompatible major versions. Only enable remote commands after agreement. On reset invalidate cache, outstanding requests, playback transfer generation and credits; discard queued old-session messages. Reconnect requests fresh snapshots; do not automatically replay state-changing RPCs. Provisional heartbeat 500 ms, link loss after 1500 ms, ordinary RPC deadline 500 ms; long operations return accepted plus operation ID and completion event. Validate timers under load. A timed-out caller is not proof the remote action failed; report unknown outcome and query state. Existing DMX output/source-loss policy remains separately specified; never newly enable physical DMX TX on link recovery. Playback underrun or loss and incomplete recording must be visible, not hidden.

## Streams and budgets
Monitor latest state at proposed 10–20 Hz or on demand. Recording: capture engine monotonic timestamp, stream ID, frame sequence, source/universe, start code, slots and data; distinguish source taps from merged output. Record all selected frame events including duplicate levels; report gaps and recording incomplete status. S3 writes asynchronously, owns file handles. Playback: S3 reads file and sends bounded chunks with playback generation/offset; ETH01 acknowledges accepted chunks and advertises buffer capacity. Start only after prefill; scheduling uses ETH01 monotonic clock, not link arrival. On seek/stop invalidate generation. No stale catch-up burst after underrun. Final underrun output policy open.

At 921600 8N1 raw capacity 92160 bytes/s per direction. A 544-byte illustrative frame at 44 Hz uses 23936 bytes/s (26.0%); at 30 Hz 16320 bytes/s (17.7%). A 1024-byte payload plus proposed framing occupies roughly 11.5 ms on wire; evaluate smaller chunks if command latency demands it. Provisional ETH01 playback buffer 32 KiB (~1.37 s at 44 Hz illustrative size), 64 KiB (~2.74 s) only if measured memory permits. No allocation sizes frozen. Measure minimum free heap, largest contiguous block, stack high-water marks and queue occupancy under combined load.

## Integration milestones
1. Root PlatformIO skeleton with two environments, pinned toolchain after build.
2. eRPC build and matching generator; bidirectional echo on dedicated workers.
3. Link framing/multiplexing, concurrent RPC and synthetic stream; inject byte loss, invalid CRC, reboot and delayed responses.
4. Typed service contracts, versioned snapshots, remote range reads/writes; test stale revisions and duplicate operations.
5. Recording and playback transfer with artificial SD stalls; report gaps and underruns.
6. Connect LightingCore and real I/O.

Proposed acceptance: no indefinitely blocked tasks; no stale session commands applied; no silent recording loss; control latency and sustained stream rate measured, including one 44 Hz frame stream each way concurrently. No build or bench results yet. Exact eRPC port, runtime timeout behavior, wire compatibility, memory and timing are unresolved.
