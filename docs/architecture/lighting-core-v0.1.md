# LightingCore Design v0.1

Status: proposed design, not implemented. See [Software Architecture](software-architecture-v0.1.md) and [InterCPU Architecture](../protocols/intercpu-architecture-v0.1.md).

## Invariants

Portable C++ without ESP-IDF, FreeRTOS, eRPC, filesystem or socket dependencies. One owner context mutates the core. Hardware and protocol adapters remain outside it. One protocol block owns RX and TX (Art-Net, future sACN, physical DMX/RDM); no device-wide modes. Generator and playback are sources, monitor reads snapshots and recorder subscribes to frame events. The initial scope is one selected Art-Net Port-Address, not a global limitation of one source or one internal Universe. Multiple internal Universes and independently observable streams are supported by the model, with finite configured capacity. No GPL source copied from OLA.

## Model

- SourceId and SinkId identify instances, not protocols. Use generation-tagged handles or equivalent stale-handle detection when slots are reused. Network source identity includes protocol, sender identity and protocol address (Art-Net sender IP plus Port-Address, sACN CID plus Universe when added); local source identity is an instance. Discovery metadata does not allocate a 512-slot buffer for every discovered sender.
- Frame is an immutable event with source ID, local monotonic capture time (64-bit microseconds), local sequence, slot count 0..512 and 512-byte capacity. Validate length per adapter; zero slots are not assumed to be a valid level packet. Data indexes 0..511 map to user channels 1..512. Transport metadata is separate. A frame's original protocol address is not its internal Universe ID. Record raw selected input events before merging. Start codes are excluded from the core level frame; protocol adapters handle non-zero start codes separately (including RDM and diagnostics).
- SourceState retains latest accepted level frame, freshness, sequence and metadata. Universe holds resolved level snapshot, validity, revision, contributing sources and policy. Separate frame arrival sequence from value-change revision; identical frames remain observable. Timestamp means observation at engine, not source clock synchronization.
- InputBinding maps SourceId to UniverseId. OutputBinding maps UniverseId to SinkId with output destination parameters owned by the adapter. Snapshot and event subscription APIs may address a source, resolved Universe or actual TX event. Each TX endpoint selects exactly one resolved Universe initially; independent outputs may share one Universe. Explicitly configure bindings; no implicit bridge/merge.
- ProtocolAdapter owns packet validation, protocol sequence handling, discovery, network addresses and transmission cadence. Core does not implement ArtPoll, sACN priority protocol semantics, DMX BREAK/MAB or RDM transactions.

## Routing and merge

Source -> input binding -> Universe resolver -> output binding -> sink. Source observers bypass resolver for diagnostic accuracy. Output observers distinguish resolved data from frames actually transmitted. Validate configuration as a transaction before applying; failed changes leave old configuration intact. Prevent local feedback routes and same-address network reflection by default; topology-wide loop freedom cannot be guaranteed. Physical TX disabled until explicitly authorized and external transmitter disconnected/disabled/isolated; quiet line alone is not proof of ownership. No physical DMX RX->same DMX TX route.

Initial policy SELECT: one explicitly selected source per Universe, no implicit fallback or merge. HTP (per-slot maximum), LTP (latest whole frame among eligible sources), priority arbitration are later policies. Per-channel override, if needed, is separate from LTP. Missing slots are not silently treated as valid received zeros; merge length/validity and sink padding rules must be defined before enabling merge. Only normal level data enters the core; protocol-specific start codes remain outside it. Source timeouts configurable by adapter/policy; no universal hard-coded timeout. Initial proposed source loss behavior: mark stale, no new output enable; existing active output policy (hold, blackout, stop) must be configured explicitly before live operation. No automatic source switch.

## Public API sketch

Names and signatures provisional:
- registerSource(descriptor), registerSink(descriptor), createUniverse(config)
- publishFrame(source, frame, now), markSourceUnavailable(source, now)
- validateRouting(config), applyRouting(config, expectedRevision)
- getSourceSnapshot(id), getUniverseSnapshot(id), getSinkSnapshot(id)
- subscribe(tap, deliveryPolicy), unsubscribe(handle)
- tick(now) for timeout processing; scheduler outside core.

No public mutable pointers into buffers. Commands return explicit status (invalid ID, invalid length, capacity exhausted, conflict, unavailable, etc.). Callbacks may not block, reenter mutations or retain borrowed buffers. Prefer bounded copies or explicit pool leases across task boundaries.

## Execution

Adapter RX validates and enqueues frames into owner task; owner publishes events, updates latest source state, resolves affected Universes, emits coherent snapshots. Source timestamps captured before queue delay. Output workers own physical send timing; DMX can repeatedly transmit same snapshot at configured cadence; Art-Net/sACN keepalive/sequence rules handled by adapters. Recorder subscribes to ordered events including repeated levels; monitor uses coalesced latest snapshots at 10–20 Hz candidate. Actual TX event observation is optional and separate. Slow sink cannot block core. Pool exhaustion and queue overflow counted by stage; recording gaps explicit. Playback prefetch buffer belongs to playback service, not core. Generator and playback deliver normal source events; scheduled timestamps and actual dispatch timestamps distinguishable.

## Memory ownership and economy

RAM conservation is an architectural requirement. Allocate level storage only for active data paths. A Source owns a logical latest-frame handle; a Universe owns its logical resolved state, but may share an immutable pool buffer with a Source in SELECT mode. Allocate separate backing storage only for merge, transformation or independent retention. A Sink borrows or leases a coherent buffer for transmission; do not retain a separate last-transmitted 512-byte copy by default. If a last-TX snapshot is requested, retain a bounded lease or allocate only as required; otherwise report metadata and unavailable data explicitly.

Use bounded generation-tagged handles and immutable published buffers; sharing must not permit mutation while a consumer reads. Copy-on-write or allocate-and-publish is an implementation candidate, subject to tests. One pool may serve several roles where lifetimes permit. Reserve capacity for live I/O; recorder subscriptions have bounded outstanding leases and report gaps rather than starve the core. Release leases on stop, unbind, unsubscribe and error. Measure actual memory, peak simultaneous ownership and copy counts. No arbitrary pointer access across tasks.

Snapshot reads latest coherent state; subscription delivers distinct frame events including repeated values. A small nonblocking event dispatcher is a proposed implementation, not a standalone processing subsystem. Mirror registration/removal, binding/unbinding and subscription/unsubscription in the later API design. Actual TX events represent adapter-confirmed transmission, not independent electrical measurement.

## Provisional capacity budget

Illustrative 544-byte storage slot (actual sizeof measured), 8 latest-source slots = 4352 bytes; 4 Universe slots = 2176 bytes; 16 queued pool slots = 8704 bytes; total 15232 bytes (~14.9 KiB), excluding metadata, queues, stacks, TX copies, RPC and playback. This earlier additive estimate is an illustrative upper-budget scenario, not a target to allocate eagerly; shared backing storage may reduce it. Counts are bench-test starting points, not minimum or final allocation. 32 KiB playback buffer separately provides ~1.37 s at 44 Hz of 544-byte records. Configure capacity, measure heap/stack and pool high-water marks; reject new source registrations gracefully when full. Avoid allocating during steady-state frame processing.

## Diagnostics

Per source: accepted frames, invalid/late/duplicate protocol packets (where meaningful), last seen, frame rate, slot count, sequence gaps. Per Universe: validity, contributing source, change revision, merge state. Per sink: sent frames, errors, dropped events, last TX. Per queue: depth/high-water/overflow. Distinguish repeated identical levels from duplicate protocol packets. Diagnostics are sampled snapshots, not synchronous logging on hot path.

## Test plan

Host deterministic fake clock: channel boundaries, invalid lengths, identical frame events, independent Art-Net/DMX input observation, source handle reuse, capacity exhaustion, SELECT routing, atomic route rejection, source expiry, disabled TX, loop rejection, sink overflow and recorder gap, deterministic playback source injection. Later test HTP/LTP and priority semantics explicitly. Bench: concurrent UART recording/playback, Ethernet RX/TX, DMX timing, memory and jitter. No hardware capability or performance is claimed before measurement.
