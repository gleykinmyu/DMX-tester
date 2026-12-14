# Diagnostics Framework v0.1

Status: proposed design; no measured performance or implementation yet.

## Principles
Each component owns its counters and health state. DiagnosticsService on each node aggregates on demand through bounded typed snapshots; no permanent second copy of all statistics, no per-frame formatted logging, no unbounded histories. S3 provides unified UI via eRPC/STATE; ETH01 remains independent of S3. Diagnostics must never block lighting I/O, core, playback scheduling or UART RX. No allocation in hot paths. Diagnostics can be throttled or disabled by category without disabling essential error counters.

## Metric domains
- System: firmware/build identity, boot ID, reset reason, uptime; current/minimum free heap, largest contiguous allocatable block by relevant memory capability; task stack high-water marks; optional CPU usage sampled at low rate with appropriate ESP-IDF support.
- InterCPU: link state, sessions/reconnects, RX/TX bytes and packets, CRC/framing/length errors, sequence gaps by channel, queue overflow, RPC calls/errors/timeouts and RTT, credit starvation.
- Network: link/IP, RX/TX accepted packets and bytes, socket errors; distinguish application payload throughput from physical Ethernet traffic.
- Protocol: Art-Net source identity and Port-Address, accepted/rejected packets, slot count, FPS, sequence diagnostics when enabled; analogous sACN metrics when implemented. DMX RX/TX, framing errors, start-code counts and observed BREAK/MAB only where hardware/driver supports measurement. RDM metrics deferred.
- Core: source freshness, active source count, Universe validity/revision, selected source/merge state, routes, rejected configuration, sink delivery errors.
- Memory: pool capacity/current/high-water/exhaustion, outstanding leases per consumer where practical, queue capacity/depth/high-water/drop counters, playback ring capacity/fill and buffered time.
- Storage: SD mount/free capacity (slow query), read/write bytes, errors, sampled worst operation latency, storage queue overflow.
- Recorder: captured, queued, transmitted, written frames, gap count, incomplete flag; distinguish stages. Player: prefetched bytes, scheduled/dispatched frames, underruns, lateness (actual dispatch minus target time), output confirmation separate from dispatch.
- Hardware: peripheral availability, sensor validity, two flashlight states, battery telemetry only if measurement hardware exists.

## Counter semantics and concurrency
Counters are monotonic within a boot/session or explicit statistics epoch. Use fixed-width counters sized for expected rates; 64-bit totals where useful, with coherent access on 32-bit CPUs (owner-task snapshot or short synchronization); do not assume 64-bit atomic operations. Use wrap-safe differences for 32-bit counters, never conflate reset with wrap. Keep timestamp clock domain explicit. No direct read of changing native structs across tasks. Rate calculations use counter differences divided by actual elapsed monotonic time; distinguish last interval from cumulative values. Unsupported measurements carry unavailable status, not zero. Do not equate protocol sequence gaps with proven network packet loss; distinguish invalid packets, application drops, UART gaps, SD loss. No claim of electrical waveform analysis without independent measurement.

## Delivery and API
Proposed symmetric API: listDomains(), getSnapshot(domain, selector), subscribe(domain, selector, period), unsubscribe(handle), resetStatistics(domain, selector) where supported. Reset may establish a baseline rather than mutate shared counters; do not clear active faults. Runtime revisions/session and timestamp accompany snapshots. UI fetches only visible domains; proposed 1 Hz health summaries, faster selected stream metrics if needed, lower rate expensive heap/task diagnostics. Monitor levels remain separate from diagnostics. Critical events are bounded and rate-limited with occurrence counters; STATE may coalesce latest state, but recording gaps must remain explicit through recording metadata. No extra physical UART channel required; eRPC controls subscriptions, STATE carries periodic snapshots/events.

## Logs and faults
Separate counters, current health and event log. Proposed severities INFO/WARN/ERROR/CRITICAL with domain, code, timestamp, count and bounded arguments. Fixed-size optional event ring; coalesce repeated errors and expose dropped-log count. Prefer numeric codes to formatted strings on ETH01. S3 renders text and optionally exports diagnostic report to SD outside real-time tasks. Debug log output must not share S3 binary UART0. Do not persist continuous logs by default. Local error state stays available after link loss; remote cache marked stale. Reconnect retrieves fresh snapshots. Active fault and historical event are distinct; acknowledging a fault does not clear underlying cause.

## Verification
Host tests: counter wrap/reset, coherent snapshot, rate calculations, unavailable data, event overflow/coalescing, subscription lifecycle. Bench: inject corrupt UART frame, peer reset, queue saturation, missing SD and playback underrun; check attribution and recording gap reports. Compare throughput, jitter, heap and stack with diagnostics enabled/disabled. Measure overhead before fixing rates, ring sizes and metric widths. First milestone: minimal system/link/memory/protocol counters and on-demand snapshots; advanced histories/export/CPU profiling deferred.
