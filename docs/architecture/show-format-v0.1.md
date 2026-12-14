# Show recording and playback architecture v0.1

Status: design proposal. Full-frame recording first; temporal and spatial compression explicitly deferred. See LightingCore and InterCPU architecture.

## Baseline
Record normalized level frames (no start code) with engine monotonic relative timestamps, stream identity, valid slot count and sequence/gap information. Preserve repeated frames in the initial capture mode. S3 owns SD files; ETH01 owns capture timing, playback scheduling and bounded prefetch. Recording and playback are independent sessions, not device-wide modes. No entire-file load into ETH01 RAM. Use bounded leases and buffers, avoid duplicate frame storage; allocate playback storage at session preparation and release on close. Physical output cadence belongs to adapters. Record normalized levels, not raw network packets or electrical waveforms.

## Extensible container
Proposed .dmxshow binary container: versioned header, stream descriptors, checksummed length-delimited data blocks, optional seek index, footer with duration and completion status. Explicit serialization, no native C++ struct layout. Full frames are the initial supported record type. Reserve feature/codec identifiers and reject unsupported required codecs; do not silently skip unknown state-changing records. Store final duration even if last change precedes stop. Preserve gaps, source loss, slot-count changes and discontinuities independently of level changes. Incomplete files recover only validated blocks and are marked incomplete. Exact binary schema, checksum and index layout remain open.

## Deferred compression A: change-only recording
Separate capture semantics from encoding. FRAME_CAPTURE retains every accepted frame event and arrival time. CHANGE_ONLY retains first complete state and subsequent changes with exact relative timestamps; identical arrivals are omitted. End duration and source validity/gap events remain explicit. This is lossless for level-state history, not for original packet cadence. Compare valid slot count and bytes, not padding; no threshold or quantization by default. Per-stream reference state; do not compare unrelated sources. Long silent/unchanged intervals must not be interpreted as source loss; record loss explicitly. Playback regenerates output refresh as required by protocol.

## Deferred compression B: changed regions within a frame
Independent spatial delta codec can be applied to either capture semantics. Compare current state with previous reconstructed state of same stream. Candidate encodings: sparse (index,value), contiguous changed runs (offset,length,bytes), fixed-size block mask and changed block bytes. Choose smallest encoded size including headers; full-frame fallback. In frame-capture mode an unchanged frame can be represented as timestamped repeat record, retaining cadence. In change-only mode no repeat record needed. Slot-count changes may force full record initially. No threshold, no interpolation. Periodic full checkpoints and checkpoints at discontinuities/seek boundaries; for multi-stream seek reconstruct each required stream from its checkpoint. On corrupt/missing delta invalidate dependent state until next full checkpoint; never silently apply against incorrect base. Compare reference state and reconstructed output byte-for-byte in tests.

## Preferred deferred spatial codec: BLOCK_DELTA

The project owner prefers fixed-block delta encoding for implementation simplicity. Prioritize this over sparse and variable-region encodings; retain those only as potential future alternatives if profiling warrants them. Full-frame capture remains the first milestone; change-only recording and block delta remain deferred and orthogonal.

Candidate block size: 16 channels, 32 blocks per 512-slot frame, one little-endian uint32 change mask. Bit i corresponds to zero-based block i; payload contains changed blocks in ascending order, no explicit block IDs. Example: blocks 2, 7, 18 -> mask 0x00040084, 48 data bytes plus 4 mask bytes = 52 bytes excluding shared record headers. Use full-frame fallback whenever delta is not smaller. For short frames with unchanged slot count, encode only valid bytes in the last partial block; mask bits outside valid range must be zero. Slot-count changes force full-frame records initially. Zero mask represents an unchanged timestamped event in frame-capture mode, or may be omitted in change-only mode. Validate payload length, mask bounds and base validity before modifying reconstruction state. Checkpoints and gap handling remain mandatory.

Encoder compares current and previous valid bytes blockwise, produces mask and computes size, then writes selected representation directly; no per-block allocations or parallel candidate buffers. Decoder updates one private reconstruction buffer in place; publish immutable snapshots or lease/copy only when necessary. Keep codec on S3 initially. Block size is a proposal, not frozen; benchmark 8/16/32-byte alternatives on representative recordings before assigning final codec ID. No implementation or measurements yet.

## Placement and RAM
Initially run optional encoder on S3 after UART receive, not in real-time LightingCore. Decode on S3 during prefetch and transmit normalized frames to ETH01. This saves SD capacity/IO but not UART bandwidth or ETH01 playback buffer. Later evaluate encoding before UART and compressed prefetch only if measured benefit justifies CPU and RAM cost. Reference buffers only per active stream, reuse existing immutable state where safe; no separate buffer per candidate encoding. Compute sizes first then emit selected encoding. No unbounded history. Full frames remain mandatory interoperable baseline.

## Priorities
1. Full frame capture/replay, gap handling, timestamps, bounded RAM, seek and recovery.
2. Change-only semantics (optional).
3. Fixed-block delta codec with representative real show benchmarks and seek/recovery tests; alternative codecs only if justified.
4. Optional compressed UART transport only after profiling.
No codec sizes or block granularity frozen; no implementation or hardware tests performed.
