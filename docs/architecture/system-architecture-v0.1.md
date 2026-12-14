# DMX Tester — System Architecture

**Document:** System Architecture Specification  
**Version:** 0.1-draft  
**Status:** Initial architecture baseline; hardware details and timing limits remain subject to validation.  
**Repository:** `gleykinmyu/DMX-tester`

## 1. Purpose and design goals

DMX Tester is a two-controller lighting test and playback instrument. The system shall:

- receive and monitor Art-Net;
- receive and transmit physical DMX;
- generate DMX channel data and transmit it through Art-Net and/or DMX;
- record incoming or generated lighting data to the SD card;
- play recorded shows with deterministic timing;
- expose the engine to the user through an LVGL interface;
- keep time-critical lighting I/O independent of UI and SD-card latency.

The initial release targets one Art-Net Universe, while the internal model must support multiple Universes without redesign.

## 2. Accepted architectural decisions

1. **Physical DMX topology:** one half-duplex auto-direction RS-485 transceiver; XLR IN and OUT are wired in parallel to support inline monitoring/pass-through. Automatic direction control is not bus arbitration; transmission on a shared active DMX line requires the upstream transmitter to be disabled or isolated.
2. **Two independent firmware images:** one for the Waveshare ESP32-S3-Touch-LCD-7 and one for ESP32-ETH01.
3. **Platform:** PlatformIO with ESP-IDF only. Arduino framework/Core is not used.
4. **ESP32-ETH01 is the Lighting Engine:** Ethernet, Art-Net, physical DMX, Universe processing, routing, generation and playback scheduling live here.
5. **ESP32-S3 is the UI and Storage Controller:** LVGL, touch input, SD-card access, show-file management, recording writes and playback prefetch live here.
6. **LightingCore is portable C++:** no ESP-IDF, FreeRTOS, UART, GPIO, Ethernet or filesystem dependencies.
7. **One Universe initially, multi-Universe architecture:** the data model and APIs must not assume that only one Universe can ever exist.
8. **Sources and sinks are independent of transport:** inputs publish data to the core; outputs and recorders consume data from it.
9. **The engine owns real-time timing:** the S3 may request an operation, but it does not generate DMX timing or schedule playback frames.

## 3. Hardware roles and provisional interfaces

### 3.1 ESP32-S3-Touch-LCD-7 — UI / Storage Controller

Responsibilities:

- LVGL UI and touch processing;
- SD-card mount, file catalog and file I/O;
- asynchronous recording writer;
- playback file reader and prefetch;
- RPC client and engine status display;
- configuration storage and diagnostics.

The SD card remains connected to the S3. The ETH01 does not need direct SD access.

### 3.2 ESP32-ETH01 — Lighting Engine

Responsibilities:

- Ethernet link and UDP networking;
- Art-Net receive and transmit;
- physical DMX receive and transmit;
- Universe registry and source merging;
- routing between sources and sinks;
- signal generators;
- playback scheduler and playback buffer;
- recording data tap;
- RPC server and diagnostics.

The ETH01 must continue running DMX and network functions if the display is busy, updating LVGL or writing to the SD card.

### 3.3 Inter-controller UART

Current working pin assignment:

| Signal | ESP32-S3 | ESP32-ETH01 |
|---|---|---|
| S3 TX → ETH RX | UART0 TX, provisionally GPIO43 | UART1 RX, GPIO35 |
| ETH TX → S3 RX | UART1 TX, GPIO4 | UART0 RX, provisionally GPIO44 |
| Common reference | GND | GND |

Initial link target: **921600 baud, 8N1, full duplex**.

These pin assignments are provisional until checked against the exact board revisions and schematics. In particular, using UART0 on the S3 may conflict with bootloader/programming and serial logging. The flashing and console strategy must be confirmed before the pinout is frozen. GPIO35 on the classic ESP32 is input-only, which is suitable for UART RX, not TX.

The physical DMX transceiver interface is a separate interface and must not share the inter-controller UART.

### 3.4 Physical DMX interface — inline tap / pass-through

The device uses **one half-duplex RS-485 transceiver with automatic transmit/receive direction control**. The DMX IN and DMX OUT XLR connectors are wired in parallel (pin-to-pin) so the tester can be inserted inline in an existing DMX cable. The transceiver connects as a high-impedance tap to this shared DMX bus.

Consequences and constraints:

- In passive monitor / receive mode, the electrical path between the two XLR connectors remains continuous; the receiver only observes the bus.
- The tester is not a DMX repeater or isolator: the parallel connector wiring provides pass-through, not signal regeneration or galvanic isolation.
- Do not enable a 120-ohm termination while the tester is inserted between devices. Termination belongs at the physical end of the DMX line; any onboard termination must be switchable and disabled for inline use.
- Automatic direction detection only controls the transceiver's driver-enable behavior. It does **not** arbitrate ownership of the DMX bus and does not prevent collisions with another active DMX transmitter.
- Therefore, when the tester transmits generated DMX on the shared pair, any upstream controller or other transmitter must be disconnected, disabled, or electrically isolated. The current parallel-through topology cannot safely monitor an upstream transmitter and simultaneously inject a different DMX stream onto the same pair.
- The exact transceiver IC/module must be selected and validated for DMX512 timing (250 kbit/s, BREAK/MAB handling), fail-safe receiver behavior, automatic direction timing and loading of the DMX line.

If future operation requires switching from inline monitoring to driving downstream fixtures while physically isolating the upstream source, add a bus-isolation / source-selection stage. That is a separate hardware feature, not provided by automatic direction detection alone.

## 4. Logical architecture

### 4.1 S3 firmware

- **UI:** LVGL screens, user actions and status presentation.
- **Application Controller:** translates UI actions into engine commands.
- **RPC Client:** commands, responses, events and bulk-transfer control.
- **Recorder Writer:** accepts recorded frame events and writes buffered blocks to SD.
- **Playback Feeder:** reads show data ahead of time and transfers it to the ETH01.
- **Storage Service:** SD mount, filesystem and file operations.

### 4.2 ETH01 firmware

- **Network Service:** Ethernet link, IP configuration and UDP sockets.
- **Protocol adapters:** each protocol is represented by one logical subsystem that owns both its input and output functionality (RX and TX), where supported. Art-Net and sACN use the shared Ethernet interface and can receive/transmit independently. Physical DMX uses one half-duplex auto-direction RS-485 transceiver; it can receive or transmit on the shared pair at a given instant, not both simultaneously. The DMX adapter must expose TX-enable / bus-ownership control even if the transceiver handles DE automatically.
- **Art-Net Adapter:** Art-Net packet parsing and packet generation over the shared Ethernet interface.
- **sACN Adapter:** E1.31 packet parsing and packet generation over the same Ethernet interface (planned extension; no separate PHY).
- **LightingCore:** protocol-independent Universe data and routing.
- **Generator Service:** produces channel data as a normal source.
- **Playback Engine:** consumes preloaded show events and schedules them against the engine clock.
- **Recorder Tap:** publishes frame events to the S3 without blocking the lighting path.
- **RPC Server:** command handling, status, event delivery and bulk-transfer reception.

### 4.3 Protocol blocks and operating modes

There are no device-wide MONITOR / GENERATE / PLAYBACK modes. Each protocol adapter is a single logical block with its own RX and TX capabilities and local constraints. Art-Net and sACN can operate concurrently over Ethernet. The physical DMX block can receive or transmit according to routing and bus-ownership policy, but its one half-duplex transceiver cannot listen and drive the same differential pair simultaneously. Generator and Playback are data sources in LightingCore, not global device modes.

### 4.4 Data flow

Typical receive and monitor path:

```text
Art-Net RX ─┐
            ├─> Source ─> Universe ─> Routing ─> DMX TX
DMX RX ─────┘                    ├──────────────> Art-Net TX
                                 ├──────────────> Monitor
                                 └──────────────> Recorder Tap ─UART─> S3 ─> SD
```

Playback path:

```text
SD ─> S3 Playback Feeder ─UART bulk transfer─> ETH01 Playback Buffer
                                                   |
                                             Playback Scheduler
                                                   |
                                                Source
                                                   |
                                               Universe
                                                   |
                                           configured outputs
```

A generator is another source. It must use the same Universe and routing path as Art-Net, DMX and playback; it must not bypass LightingCore.

## 5. LightingCore model

### 5.1 Universe

A Universe is the logical container for the current lighting data and its active sources. It contains:

- a stable internal Universe key;
- the current 512-slot state and start code;
- active source records;
- source freshness timestamps / timeout state;
- merge configuration and resulting output state;
- sequence/version information for monitoring and recording.

The internal key must not hard-code Art-Net numbering. An Art-Net Port-Address is a 15-bit protocol-specific identifier. The model should leave room for other protocols, such as sACN, without confusing their Universe numbering with Art-Net Port-Address values.

### 5.2 Sources

Initial source types:

- Art-Net input;
- physical DMX input;
- software generator;
- show playback;
- remote/test source.

Each source publishes a complete frame or a well-defined update to a Universe. Source identity and origin metadata must be retained for diagnostics and loop prevention.

### 5.3 Sinks

Initial sink types:

- physical DMX output;
- Art-Net output;
- monitor/status observer;
- recorder tap.

Sinks subscribe to Universe updates through routing configuration. A sink must not be able to stall the core or another sink.

### 5.4 Merge and routing

The architecture shall support configurable source merging. HTP is the initial default candidate; LTP and source-priority policies can be added as explicit modes. Merge behavior, source timeout and output fail-safe behavior must be specified and tested before implementation.

Routing must prevent accidental feedback loops, for example Art-Net RX → Universe → Art-Net TX back to the same network destination.

### 5.5 Portability and real-time constraints

LightingCore shall:

- be buildable and testable on a desktop host;
- use fixed-size frame structures for the hot path;
- avoid dynamic allocation in time-critical frame processing;
- avoid blocking I/O and FreeRTOS calls;
- expose deterministic operations for source updates, merging and sink snapshots.

Hardware adapters and FreeRTOS tasks own buffering, scheduling and I/O.

## 6. Inter-controller protocol

The UART is one physical link carrying three logical traffic classes:

1. **Control plane:** commands, responses, configuration and status.
2. **Real-time data plane:** DMX/Universe frame events and monitoring updates.
3. **Bulk data plane:** show-file prefetch and other large transfers.

These traffic classes require different delivery semantics:

- Control commands use request IDs, responses, timeouts and explicit error codes.
- Real-time frames use sequence numbers and freshness rules. Old frames should be dropped rather than retransmitted after they have become stale.
- Bulk transfers use chunk IDs, acknowledgements, bounded windows, retry and receiver-advertised capacity.

The packet envelope should include protocol version, message type, flags, sequence/request ID, payload length and CRC. A delimiter-safe framing method (COBS is the current candidate) will allow reliable resynchronization after a corrupted packet.

The protocol must include:

- startup handshake and capability/version exchange;
- heartbeat and link-loss detection;
- bounded queues and explicit overflow counters;
- flow control for bulk transfers;
- command idempotency or duplicate-request handling;
- clear distinction between transport errors and application errors.

Do not model remote calls as unrestricted synchronous C++ method calls. The S3 API may offer convenient typed proxy methods, but underneath they must be asynchronous requests/events with bounded timeouts.

## 7. Recording and playback

### 7.1 Recording

The ETH01 is the authoritative source of frame timing. The Recorder Tap copies frame events into a bounded queue and sends them to the S3 asynchronously. The S3 batches writes to the SD card.

SD latency must never block DMX output, Art-Net processing or LightingCore. Buffer exhaustion must be measurable and reported; it must not silently corrupt a recording.

A versioned show format should store at least:

- file magic and format version;
- recording metadata;
- Universe identifiers;
- relative monotonic timestamps;
- start code, slot count and channel data;
- integrity/check information.

The initial format may store complete frames. Delta encoding or compression is an optimization for a later version.

### 7.2 Playback

The S3 reads the show file ahead of playback and transfers chunks to a bounded ring buffer on the ETH01. The ETH01 must prefill the buffer before acknowledging that playback can start.

The Playback Scheduler uses the ETH01 monotonic clock and schedules events independently of UART arrival time. UART is a prefetch transport, not the playback clock.

Required control operations: load, prepare, play, pause, stop, seek, loop and playback speed. Exact semantics and supported speed range remain to be specified.

The whole show is **not** assumed to fit in ETH01 RAM. Use a streaming buffer sized for a defined prefetch interval. The ETH01 has limited internal RAM, and networking, DMX and RTOS also require memory.

## 8. Timing, bandwidth and buffering

At 921600 baud with 8N1 framing, the theoretical payload ceiling is approximately 92 kB/s in each direction before packet overhead and scheduling effects.

One full 512-slot frame at 44 frames/s is approximately 22.5 kB/s before metadata. This is a reasonable initial target for one Universe, but multi-Universe capacity must be measured rather than assumed.

The UART is full duplex, so recording (ETH01 → S3) and playback prefetch (S3 → ETH01) use separate directions. They still share CPU time and finite buffers.

Acceptance tests must measure:

- sustained frame throughput in both directions;
- worst-case queue depth and latency;
- behavior during SD write stalls;
- packet loss and recovery after UART corruption;
- playback jitter under Ethernet and DMX load;
- memory headroom on the ETH01.

## 9. FreeRTOS task model — initial proposal

Task boundaries will be refined after the first hardware measurements.

**ETH01:**
- DMX I/O and timing;
- Ethernet / Art-Net receive and transmit;
- LightingCore processing;
- UART protocol receive/transmit;
- playback scheduler;
- diagnostics and heartbeat.

**S3:**
- LVGL/UI;
- UART protocol receive/transmit;
- SD/storage operations;
- recording writer;
- playback feeder;
- diagnostics.

High-priority I/O tasks must not perform filesystem operations, wait on UI tasks or synchronously wait for remote commands. Queues between tasks must be bounded and have documented overflow policies.

## 10. Repository and build organization

The repository root is **one PlatformIO project** with a single `platformio.ini` and two firmware environments: `display_s3` (ESP32-S3) and `engine_eth01` (ESP32). They produce independent firmware images; there are no nested PlatformIO projects.

```text
DMX-tester/
├── platformio.ini
├── CMakeLists.txt
├── sdkconfig.defaults
├── config/
│   ├── sdkconfig.display_s3.defaults
│   └── sdkconfig.engine_eth01.defaults
├── src/
│   ├── CMakeLists.txt
│   ├── display_s3/
│   │   └── main.cpp
│   └── engine_eth01/
│       └── main.cpp
├── components/
│   ├── dmx_types/
│   ├── lighting_core/
│   ├── intercpu_protocol/
│   ├── service_contracts/
│   ├── show_format/
│   └── ...
├── test/
│   └── host/
└── docs/
    ├── architecture/
    ├── protocols/
    ├── hardware/
    └── decisions/
```

The two environments share the ESP-IDF framework and common components but have separate board definitions, SDK configuration defaults and build outputs. PlatformIO passes a node selector to CMake using environment-specific `board_build.cmake_extra_args` (proposed variable: `DMX_NODE`). The root and application CMake files select the matching entry point and component dependencies, and validate the role against the ESP-IDF chip target. Each build must contain exactly one `app_main()`; display-only drivers and engine-only protocol adapters must not be built into the opposite firmware. Use explicit ESP-IDF component selection/dependencies, not just PlatformIO source filters. The detailed integration is to be validated in the build skeleton.

PlatformIO produces environment-specific SDK configuration files and output directories. Commit intentional SDK configuration defaults; exclude generated configuration and build output from version control. The common and role-specific SDK defaults are selected per environment.

Build commands from the repository root:

```sh
pio run -e display_s3
pio run -e engine_eth01
```

Pin dependencies and toolchain versions after the initial reproducible builds. Exact board definitions and build integration remain to be verified.

## 11. Initial scope and deferred features

**Initial implementation target:**

- one Art-Net Universe;
- Art-Net receive and transmit;
- one physical half-duplex DMX port using a single auto-direction RS-485 transceiver; XLR IN/OUT are wired in parallel for inline monitoring/pass-through;
- Universe monitor;
- basic generator;
- recording to SD;
- buffered playback;
- S3 ↔ ETH01 RPC and data transfer.

**Designed for, but not required in the first milestone:**

- multiple Art-Net Universes;
- sACN;
- RDM;
- advanced merge/priority modes;
- compressed or delta show format;
- multiple physical DMX ports.

## 12. Open decisions to resolve before implementation

1. Exact board revisions, schematic-confirmed UART pins and S3 programming/logging strategy when UART0 is used for inter-controller communication.
2. Exact SD-card interface and driver on the Waveshare board.
3. Exact RS-485 auto-direction transceiver IC/module and its DMX512 timing, bus-loading and fail-safe characteristics.
4. Required behavior when an input source disappears: hold last look, blackout or configurable timeout action.
5. Initial merge policy and source timeout values.
6. Required recording modes: Art-Net only, DMX only, merged Universe, or selectable source taps.
7. Initial show playback timing resolution and acceptable jitter.
8. Whether the first release must record and play back simultaneously.
9. Whether DMX generation will be permitted only when the upstream DMX source is disconnected/disabled, or whether a future hardware bus-isolation stage is required.

These decisions will be captured as short Architecture Decision Records (ADRs) when resolved.
