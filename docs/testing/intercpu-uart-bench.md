# M1 UART bench — BEN1

This is the first hardware validation checkpoint, **not a functional lighting tester**. Both firmwares boot into a bidirectional opaque RPC echo load test over the real UART. No Ethernet, DMX transceiver, flashlight, storage, display or touch drivers are initialized. BEN1 is a distinct compatibility contract, not the future typed eRPC service. Nothing state-changing is executed by a bench request.

## Build/flash

From `feature/intercpu-link`, with pinned submodules and PlatformIO 6.1.18:

```sh
git submodule update --init --recursive
pio run -e display_s3
pio run -e engine_eth01
pio run -e display_s3 -t upload
pio run -e engine_eth01 -t upload
```

Specify the correct port for each physical board (`--upload-port`), and use a separate diagnostic console at 115200 for each. Inspect actual revision and pin assignment before wiring. S3 console is USB Serial/JTAG; UART0 is binary only after application startup, ROM boot bytes may still appear. ETH01 console uses UART0, binary link uses UART1. Disconnect the inter-controller UART temporarily if flashing or ROM boot is unreliable. No DMX line or external fixture connected for this test.

Provisional logic-level wiring, 3.3 V, power off while connecting:

| S3 Waveshare | ETH01 |
|---|---|
| UART0 TX GPIO43 | UART1 RX GPIO35 |
| UART0 RX GPIO44 | UART1 TX GPIO4 |
| logic GND | logic GND |

Verify Waveshare UART switch, pin labels, actual GPIO availability and compatible logic levels. Do not connect power rails across independently powered boards unless the board-specific power arrangement has been confirmed. Do not connect RS-485 A/B to these UART pins. Initial speed 921600, 8N1, no flow control. If not reliable, capture both directions and inspect clock/levels; explicitly change both builds together for a lower-baud comparison. No auto-baud behavior.

## Expected logs

At boot: role, port, TX/RX, baud and window=3. Every ~1 s: `ready`, `session`, `ok`, `bad`, `timeout`, `lost`, `payload_bytes`, `max_rtt_ms`, RX/TX frame counters, malformed/oversize/rejected/gap counters, `rpc_reject`, `late`, UART/TX errors, session counters, free internal heap and stack watermark. `payload_bytes` counts successful outgoing echo payload only (not wire byte count or total bidirectional throughput). Counters cumulative since boot. `max_rtt_ms` is maximum completed RPC round trip since boot, not a percentile. The firmware submits up to 3 calls at a time every 120 ms on each node, mostly 512 bytes, some 1-byte frames. Window of 3 exercises the transport, not simultaneous eRPC worker execution.

## Tests and suggested pass criteria

1. Start one board alone: `ready=0`, no successful calls, no crash or reset loop. Attach/start peer: both become `ready=1`, matching nonzero session IDs, increasing `ok` and `payload_bytes` on both consoles. Allow up to 5 s after each connection/reset for recovery; 1.5 s heartbeat loss detection plus negotiation retries are expected. This is an acceptance target, not measured performance.
2. Run 10 minutes at baseline load. After initial negotiation, `bad=0`, `timeout=0`, `lost=0`, `rpc_reject=0`, `late=0`, UART/TX errors and bad/oversize/gap counters do not increase; success counters continue to increase. Boot noise may cause pre-ready framing errors. Confirm heap and task watermark stable; capture actual max RTT and byte rates. If errors grow, do not proceed to lighting I/O.
3. Reset S3 only, then ETH01 only, then both. Each time peer detects loss, old calls time out or complete LinkLost, new session ID established, success resumes. Old results never reappear in new session. No automatic RPC replay. Use a common log/time reference when possible.
4. Open the TX/RX connections for >3 s (use an appropriate switch or power down before rewiring, preserving logic ground), then restore. No permanent hang. New session and successful echo after restoration. Counters may increase during fault, then stabilize.
5. Repeat with expected final harness length, inspect waveforms and record both logs. Save actual board revisions, commit SHA, baud, supply, harness, heap and RTT. Adjust load only in a follow-up build after baseline passes. The synchronous UART adapter is a bench implementation: write without a TX ring, wait for drain, owner yields one RTOS tick. Real latency/throughput may be below simulated baud ceiling.

## PC checks

`link_endpoint_test`: actual frame codec over fragmented byte stream, lost HELLO, 3 outstanding requests in each direction, reverse reply order, pre-TX expiration and cancel, late reply, oversized/malformed RX, stale session rejection and failed TX recovery.

`link_endpoint_stress_test`: two endpoints, simulated independent 921600 8N1 lines with 92.16 bytes/ms each, 60 seconds virtual time each scenario, starts near 32-bit millisecond wrap. Clean saturated stress: 3930/6100 successful calls (display/engine), zero timeouts or loss, maximum 54/36 ms virtual RTT. Fault scenario: 3619/5433 successes, 104/102 timeouts, 6/6 link-lost results, both recovered to Ready with 3 sessions, max virtual RTT 83/59 ms. Corruption, 3-second blackout and local reset deliberately included. This deterministic model is not a throughput guarantee for ESP32 hardware. Different ordering and scheduling can change fairness/RTT, and real UART driver/RTOS has overhead not included here.

PC run with GCC 14 C++20 and pinned ETL headers: all prior 11 tests plus endpoint unit and stress tests pass. ASan/UBSan on the new tests with leak detection disabled (sandbox does not support LeakSanitizer). Firmware and full CMake CI must be verified separately.

## Deferred until after this checkpoint

Production eRPC generated IDL/transport integration; stream control wire messages and reliable stream transfer/credit coupling; Art-Net and physical DMX drivers; routing, generator, storage and UI. No use of additional code from the unfinished Embedded library without owner approval. No hardware execution yet.
