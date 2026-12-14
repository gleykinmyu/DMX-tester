# DMX Tester — Software Architecture

**Version:** 0.1-draft  
**Status:** Proposed software design; implementation and hardware validation pending.  
**Build:** PlatformIO + ESP-IDF, two independent firmware images, shared portable C++ components.  
**References:** [System architecture](system-architecture-v0.1.md), [Hardware architecture](hardware-architecture-v0.1.md).

## 1. Scope and invariants

The hardware concept is accepted at a functional level. Accelerometer and two ambient-light sensor models, their addresses/interfaces, flashlight PWM pins and electrical details remain TBD; these do not block software design. No Arduino Core. OLA is an architectural reference, not a dependency; physical DMX driver selection (esp_dmx candidate) and RPC framework selection require compatibility tests. Avoid copying GPL code into the independent implementation.

No global MONITOR/GENERATE/PLAYBACK modes. Art-Net, sACN (future), and physical DMX are independent protocol blocks with RX/TX capabilities. Generator and playback are sources, recorder and monitor are consumers. One selected Art-Net stream is the initial target; internal IDs and routing must support future expansion. Physical DMX is a single shared half-duplex bus with parallel XLR connectors. TX requires exclusive bus ownership; auto-direction is not arbitration. Start with physical TX disabled until explicitly authorized. Validate automatic direction against BREAK/MAB and RDM separately.

## 2. Component layers and dependency direction

Application/UI -> typed service interfaces -> domain core or board adapters -> ESP-IDF/drivers. The portable core must not include ESP-IDF, FreeRTOS, network sockets, LVGL, UART or filesystem headers. Board-specific components implement interfaces. No direct calls from a protocol adapter into another protocol adapter or UI. Core operations receive monotonic time explicitly.

S3 application: LVGL UI, local state projection, storage, recording writer, playback feeder, display orientation and brightness policy. ETH01 application: lighting services, protocol adapters, generator, playback scheduler, recorder tap, peripheral control and diagnostics.

Board HAL contracts (names provisional): IDisplay, ITouch, IStorage, IAccelerometer, IAmbientLightSensor, IBacklight, IFlashlight, IDmxPhy, IInterCpuTransport. Sensors expose physical units and validity, not raw device-specific registers. Support absent/unavailable sensors and simulated values; UI manual brightness/orientation remain usable. Two flashlight instances expose independent normalized duty and capability; boot-safe off state is a proposed default subject to electrical validation. No pin assignments or sensor chip selections added here.

## 3. Lighting data model

Separate transport packet, immutable frame/event, source state and resolved Universe state.

- Frame: internal UniverseId, SourceId, monotonic timestamp (64-bit microseconds), sequence, start code, slot count (0..512), up to 512 slots. Transport-specific metadata (Art-Net Port-Address, source IP, sequence, physical port) belongs to source/diagnostic metadata. This is an in-memory model, not an on-wire layout.
- Source: a producer instance, not merely a protocol enum. Preserve identity, freshness, protocol address, optional priority and latest valid frame. Distinguish multiple network senders if supported. Non-zero start codes remain identifiable; do not merge them as ordinary channel levels.
- Universe: internal logical ID, sources, resolved level state, merge policy, version and validity.
- Route: source/Universe selector to sink, enabled flag and protocol-specific destination configuration. Validate changes against capabilities, loop risk and physical bus ownership. A route may be rejected with a reason.

Input and resolved output are distinct observation points. A diagnostic monitor can select Art-Net input, physical DMX input or resolved Universe without merging the input streams for display. Recorder may tap a selected input or resolved stream; initial simultaneous recording scope is TBD. Preserve timestamps and duplicate frames when recording raw level-frame arrivals; UI snapshots can coalesce. Recording channel data is not raw UDP capture or electrical waveform capture.

Proposed merge modes: explicit single-source selection for the first milestone; HTP/LTP/priority to follow with tested definitions. The system architecture names HTP as a candidate, not an approved default. Source loss policy remains open (hold, blackout, or disable output); do not silently select a safety-sensitive behavior.

## 4. Services and distributed state

Each service owns its authoritative state on one controller. The peer holds typed proxies and read-only versioned snapshots, not shared pointers or unrestricted remote RAM addresses. Expose bounded named resources (e.g. Universe slots or configuration) for read/write with offset/length validation and permissions. Remote changes go through commands; do not mutate a peer's state by writing a stale local copy.

Proposed ETH01 services:
- EngineService: capabilities, health, firmware version, resource limits.
- NetworkService: Ethernet and IP configuration, link state.
- ArtNetService: input selection, TX configuration, discovery and diagnostics.
- DmxService: RX/TX configuration, bus ownership, stats; RDM capability conditional on validation.
- RoutingService: source, Universe and sink configuration; validate/apply atomically.
- GeneratorService: level edits and patterns.
- PlaybackService: prepare, prefill status, play/pause/stop/seek/loop, credit and underrun state.
- RecorderService: capture selection, start/stop, sequence, gaps and overflow status.
- PeripheralService: two independent flashlight controls.

Proposed S3 services: StorageService, ShowCatalog, RecordingWriter, PlaybackFeeder, DisplayPolicy (orientation and brightness), UI state projection. Expose only required file operations; file paths remain S3-owned. ETH01 does not perform blocking remote filesystem calls.

Both nodes can initiate requests and events. Use typed command IDs and versioned payloads. Request/response result, event subscription, snapshot and bulk streams are distinct API concepts. Bootstrap handshake exchanges protocol version, node role, boot/session ID, capabilities and resource limits. On peer reset discard stale transactions and resynchronize snapshots; do not automatically reenable DMX TX solely on reconnect.

## 5. InterCPU communication

Physical baseline: S3 UART0 GPIO43/44 (provisional) <-> ETH01 UART1 GPIO4/35, 921600 8N1 full duplex. Console separation and actual baud reliability require hardware validation.

Control: requests and results with deadlines, errors and duplicate handling. Events: versioned latest-state updates, coalescing allowed. Recording: ordered frame transfer, bounded queue, gap reporting; do not silently drop as though it were a monitor. Playback: reliable credit-controlled chunk transfer, backpressure, integrity checking, session IDs to reject old chunks after seek/stop. Control must remain responsive during bulk transfers. No synchronous waits in real-time tasks.

Framework decision is open: evaluate an existing embedded RPC framework for bidirectional typed calls, ESP-IDF/PlatformIO integration and UART support before selecting or implementing RPC. Transport framing, traffic multiplexing and bulk transfer can be separate from the RPC framework. Do not equate an RPC library with an end-to-end reliable streaming transport. Current framing candidate COBS + CRC; exact envelope is a separate protocol design.

## 6. Execution and buffer ownership

ETH01: one owner task serializes mutations of LightingCore. Network and physical DMX adapters publish bounded messages; output tasks consume coherent snapshots or queued events as required. Playback scheduler uses engine monotonic time. Input and output I/O never wait for LVGL, SD or remote RPC. No allocation in the frame hot path; fixed pools/queues sized after profiling. No locks across I/O or callbacks. No hard core affinity or task priority chosen yet.

S3: one LVGL owner context; RPC reception updates a state cache and notifies UI rather than manipulating widgets from transport callbacks. Storage access serialized by a storage worker; recording writes and prefetch are scheduled and buffered. Local display policy consumes sensors with filtering/hysteresis; missing sensors do not stop the UI.

Monitor: latest snapshot, bounded refresh rate independent of DMX rate (proposed 10–20 Hz). Recording: event stream preserves timing/order, reports gaps; SD stall cannot block engine. Playback: prefill before starting, refill with low/high watermarks, report underruns explicitly. No catch-up burst of stale playback frames after starvation without an explicit policy. Buffer capacity, jitter target and underrun output policy remain open.

## 7. Repository/build plan

One PlatformIO project at the repository root, with one `platformio.ini`, one root `CMakeLists.txt`, a common `src/CMakeLists.txt` and two environments:

- `display_s3`: ESP32-S3 display/storage firmware, entry point `src/display_s3/main.cpp`.
- `engine_eth01`: ESP32 lighting engine firmware, entry point `src/engine_eth01/main.cpp`.

No nested PlatformIO projects. Shared ESP-IDF components live in `components/`. Per-environment CMake arguments select a firmware role (proposed `DMX_NODE`) and common plus role-specific SDK defaults from `sdkconfig.defaults` and `config/`. CMake selects the matching application source and explicit component dependency graph, validates the selected role against the chip target, and excludes the opposite node's application and board-specific components. There must be exactly one `app_main()` per firmware image. Do not rely solely on `build_src_filter` for ESP-IDF component selection. Generated SDK configurations and build outputs remain environment-specific and untracked. See the system architecture for the proposed directory tree.

Proposed shared portable components: dmx_types, lighting_core, intercpu_protocol, service_contracts, show_format. Engine-only components: artnet, dmx_transport, generator, playback, recorder_tap, peripheral_service. S3-only components: ui, storage, recording_writer, playback_feeder, display_policy. Board HAL implementations live in explicitly selected board-specific components or node-specific application sources. Host tests use native C++ without ESP-IDF; a CMake test target (or a future non-firmware PlatformIO test environment) is a candidate.

Build from the root with `pio run -e display_s3` and `pio run -e engine_eth01`. Validate both dependency graphs and generated artifacts independently in the skeleton, then pin platform/toolchain/library versions. Board IDs and exact CMake integration remain pending verification.

## 8. Implementation milestones and exit criteria

M0 — build skeleton: both firmware images build independently, boot with distinct identity, no GPIO/DMX TX side effects, shared portable component compiles and host test runs.
M1 — intercpu link: bidirectional ping/echo, version handshake, corruption and reset recovery, measured sustained throughput; no logging contamination of S3 UART0.
M2 — portable core: source publication, snapshots, selected routes, generator and host tests for invalid slot counts, source isolation, duplicate frame events, disabled routes, loop prevention and loss policy.
M3 — I/O: Ethernet and Art-Net RX/TX on bench; physical DMX RX then TX with verified transceiver and isolated test line; confirm timing on scope and measure free heap. No RDM claim until tested.
M4 — end-to-end recording/playback: record selected stream to SD, validate timing/order/gaps, prefetch replay with measured jitter and forced SD/UART stalls.
M5 — UI/peripherals: monitoring, routing controls, generator, recorder/player UI; optional sensor drivers and flashlight GPIO mapping when parts confirmed.

## 9. Next decisions

1. PlatformIO/ESP-IDF version and board definitions, shared component build wiring.
2. Select or rule out ready-made RPC framework and specify transport/protocol.
3. LightingCore public types, routing rules, source-loss and merge semantics.
4. Show format and stream flow control.
5. Verify hardware interfaces as needed for each milestone; sensors and flashlight mapping are not prerequisites for M0–M2.

This document proposes interfaces and milestones; it contains no built/tested firmware and does not freeze unresolved hardware parameters.
