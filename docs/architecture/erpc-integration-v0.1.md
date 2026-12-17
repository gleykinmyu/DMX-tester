# eRPC integration spike v0.1

Status: experimental branch, not yet CI verified. ADR-001 is accepted; the upstream revision is a candidate until all acceptance gates pass.

Pin EmbeddedRPC/erpc 1.14.0, commit e8d5684a920e023a49cec875c04ad05ddc8521e6, as third_party/erpc submodule. Version confirmed in erpc_c/infra/erpc_version.h; BSD-3-Clause LICENSE retained with upstream. Generator and runtime must come from this same commit.

Stage A: native generator build, IDL generation of SystemProbe echo(uint32)->uint32 and getBootId()->uint64, compile generated C++ interface/client/server translation units, build upstream native runtime. No generated sources checked in yet, no UART, no RPC execution, no application changes. CI workflow erpc-spike.yml. This is a compilation probe, not proof of working RPC. Probe IDs are not production IDs. Existing firmware and host builds remain separate. Status stays in dmx_types as directed.

Stage B: link and exercise both client/server directions on host with controlled transport and independent workers. Explicitly test simultaneous requests, missing replies, late replies, transport reset and bounded storage. Avoid synchronous nested calls. Upstream TransportArbitrator currently waits with Semaphore::kWaitForever in erpc_transport_arbitrator.cpp; 1.14.0 changes do not eliminate this call. Investigate a bounded cancellation design before using the arbitrator in the device. Upstream FreeRTOS port uses taskENTER_CRITICAL() without a mux and word-based stack units; verify against ESP-IDF 5.5.3, which has different critical-section and task-stack conventions. Do not patch upstream submodule in place. Static allocation policy is not a guarantee of zero allocations (upstream README notes incomplete static support). Measure and constrain allocations with a bounded MessageBufferFactory and scalar contracts before deploying.

Stage C: ESP-IDF runtime port and compile both targets, then custom RPC-channel Transport over InterCPU multiplexer, hardware echo and fault injection. No direct GPIO/UART initialization in this stage. No indefinite waits permitted in production. No eRPC code or pointers in LightingCore; map generated status/enum types at the service boundary. Physical DMX TX remains disabled. No changes to LVGL.

Local generation after building the matching native generator:
    git submodule update --init --recursive
    python3 tools/generate_rpc.py --erpcgen /path/to/erpcgen

Do not merge this branch before the native build and existing checks pass. Runtime timeout handling and MCU integration remain open.

## CI correction and native execution probe

Run 49402805103 failed to build erpcgen because FlexLexer.h was missing. Install libfl-dev alongside flex and bison and use ubuntu-24.04 for the spike runner. Existing firmware and host jobs passed.

Added test/host/rpc_roundtrip_test.cpp with generated SystemProbe client/server shims, two independent simulated request/reply paths and concurrent client workers. Bounded one-slot mailboxes and one fixed message buffer per worker. Checks 32-bit echo, 64-bit boot ID, a dropped third reply (500 ms client deadline, error callback must report Timeout), subsequent successful request, server execution count and message-buffer return. The lost reply does not imply the server did not execute. Upstream BasicCodecFactory can allocate; this is not a no-heap runtime test. CI runs under a 20 s process watchdog. No results claimed before execution.

Important additional upstream review: TransportArbitrator::receive signals pending semaphores on transport timeout, but clientReceive unconditionally returns Success; subsequent verifyReply may return a different error. Active-list traversal in receive is not protected by the same mutex used to mutate the list. This requires a dedicated concurrency and timeout characterization test, not just a successful ping. Candidate alternative: dispatch complete RPC messages by header into bounded request and reply mailboxes in our transport adapter and use ordinary ClientManager and SimpleServer with separate receive endpoints. The physical UART can still be single full-duplex with one parser and scheduler. No final selection of arbitration strategy yet; direct-path host test does not exercise shared-channel arbitration, stale reply recovery or peer reset. No MCU runtime integration yet.

## Stage C1 — bounded runtime, ESP-IDF compile target

Both host and MCU build the same minimal upstream source list in
`cmake/erpc_runtime.cmake`, using the matching generated scalar shims.
The native generator must run before either firmware build (see local command above).
No upstream threading port, transport arbitrator or setup factories are linked.
Worker-owned FixedBufferFactory and FixedCodecFactory retain one buffer and one
codec each. Upstream static allocation policy is explicitly selected, but its
shared codec factory is not used. The custom eRPC allocator aborts on attempted
allocation/non-null free; generated IDL introducing variable-size allocations
must be reviewed before deployment. No synchronous nested calls are supported;
global upstream nesting detection is explicitly disabled in all translation
units because it is unsafe with independent concurrent client/server workers.
The worker/task ownership boundary must enforce this restriction.

Both firmware images link a startup-only local generated echo/getBootId
probe; it uses separate client/server factories and no physical interface.
Host CI runs both earlier roundtrip tests against the same runtime and the
strict allocator, plus the startup probe. This is not a test of real ESP-IDF
task scheduling or UART. Next: static FreeRTOS owner boundary and UART pump,
including reset while a worker is waiting and stale completion rejection.
