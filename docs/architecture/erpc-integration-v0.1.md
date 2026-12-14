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
