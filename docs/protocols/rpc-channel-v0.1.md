# RPC channel integration v0.1

Combined the CI-green InterCPU branch with the exact eRPC host spike files and pinned gitlink, preserving main and both source branches. No upstream modifications. Ordinary ClientManager/SimpleServer, no TransportArbitrator. Initial synchronous unary calls only; one transport instance per worker; no nested calls or one-way notifications yet.

RpcChannel is a single-owner portable admission/routing layer. Three physically distinct fixed pools per node: outgoing requests, reserved incoming replies, incoming request / outgoing reply (same slot reused after copying into server codec buffer). Each capacity N, scheduler RPC queue depth must be >= N for guaranteed reply queue space; production N=1 proposed, test N=2. Workers receive only key and their own eRPC message buffers; pool ownership remains with link owner. No dynamic allocation in channel/transport-owned packet storage. No cross-task pool release. Client timeout includes queue delay; tick must run before each scheduler selection; expired requests removed preserving FIFO, in-flight frames cannot be recalled. No automatic replay. Server slot released on abandon, reply queued, or session reset. A queued reply retains its pool lease until TX completion. Duplicate request correlation rejected using per-session monotonic high-water mark, relying on FIFO outgoing request dispatch. Busy server drops new request and caller times out; explicit remote Busy control response deferred. Link loss closes pending and flushes scheduler; terminal client results retained until collection. Identity checks require outer correlation/session plus codec sequence/service/method. Adapter checks pinned BasicCodec v1 little-endian 8-byte header and supports only invocation/reply. eRPC still verifies its own reply; generated application return values are not trusted if error callback is set.

Host portable tests cover reservations, out-of-order match, wrong identity, queued expiration, duplicate requests and reset. ErpcTransport.hpp wraps worker-side eRPC transport via a Port providing bounded owner operations. Actual host shared-wire test is a follow-up; MCU port, RTOS synchronization, driver, eRPC allocation audit and stream reliability are not done. Do not use in firmware runtime yet. No changes to Status.

## Executable shared-link host test

Added rpc_shared_link_test.cpp, based on the verified eRPC roundtrip test. Two Node instances share one simulated full-duplex link with a host mutex serializing owner operations. Generated client/server shims run in four worker contexts. TX scheduler -> real COBS/CRC encode/decode -> ChannelRouter -> RpcChannel -> generated eRPC server/client. Engine's third reply is withheld until its fourth reply, exercising a timeout and rejection of the late reply before accepting the next response. The test checks two opposite-direction calls, 32/64-bit results and return of all packet leases. Host wait adapter uses condition variables, no MCU port. Handshake is performed directly before data; periodic heartbeat, UART byte ingestion, physical timing, simultaneous multiple calls in the same direction and reset during execution are not covered by this test. CI execution required; no pass claim until run.

## Portable link owner
LinkPump combines the existing scheduler, session and router with bounded
incremental delimiter parsing. One owner calls tick/receive/nextTx/finishTx
and the RPC channel operations. TX buffers remain stable until completion,
including after reset; a new session cannot bind before the old transfer
finishes. A short control queue is reserved during the handshake. A driver RX
overrun discards input through the next zero delimiter. Complete invalid packets
and excess bytes cannot grow storage. The caller supplies unique attempt IDs
and monotonic time. Stream RX remains intentionally disconnected.
The next step is the actual ESP-IDF UART and worker adapter; the pump test
simulates byte fragments and lifecycle only.
