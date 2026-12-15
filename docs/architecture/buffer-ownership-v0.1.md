# Buffer ownership and fixed pools v0.1

Status: portable ownership primitives implemented; task integration and capacity sizing remain open.

## 1. Rules

- A decoded `FrameView` borrows the parser's RX memory. It is valid only until that memory is reused.
- A consumer that must retain a frame copies it once into an `OwnedFrame` acquired from the pool reserved for that traffic class.
- `OwnedFrame::view()` is also borrowed and must not outlive the owning object/lease or survive mutation/release.
- `FixedObjectPool<T,N>::Lease` is move-only. Moving transfers the sole RAII owner; copies are forbidden. Reset/destruction destroys the object and returns its slot.
- The pool must outlive every lease. The current pool implementation has no internal synchronization: acquire, release, statistics and lease destruction must run in one serialized owner context or be protected by an external synchronization adapter. Do not infer cross-task or ISR safety from move semantics.
- Exhaustion is an ordinary empty lease and increments a saturating diagnostic counter. No ETL assert is triggered on expected full-pool operation.
- No heap allocation in the pool/lease path. Pooled T must be nothrow default-constructible and nothrow destructible.

## 2. Storage

`util::FixedObjectPool<T, Capacity>` wraps the already-pinned ETL 20.48.1 `etl::pool<T, Capacity>`. ETL supplies fixed aligned storage and the free list; the wrapper adds explicit object lifetime, unique ownership, exhaustion result and high-water/failure counters. ETL pool itself is not treated as a concurrency primitive. The project uses the existing ETL profile and upstream submodule unchanged.

`intercpu::OwnedFrame<MaxPayload>` owns a FrameHeader and a bounded payload array. `prepare` validates the header and zeroes newly exposed payload bytes for TX construction. `assign` validates and copies a borrowed decoded frame into owned storage; overlapping self-views are supported via memmove. It never copies the maximum array when the actual payload is smaller. `view` returns a borrowed FrameView.

Channel-specific pool aliases are distinct types:
- `ControlFramePool<N>`: 64-byte maximum payload.
- `RpcFramePool<N>`: 512-byte maximum payload.
- `StreamFramePool<N>`: 576-byte maximum payload.

The application chooses N from measured worst-case queue depth, worker retention and latency. Separate types prevent bulk stream traffic from consuming control/RPC reserved slots. No global capacities are frozen in this change.

## 3. Queue handoff

The host test verifies that ETL 20.48.1 `etl::queue` can transfer the move-only Lease by move, without duplicating ownership. Production queue depths, task synchronization, producer/consumer topology, release context and overload policies are not selected yet. In particular, a lease must not be destroyed on a different task unless the pool is externally synchronized or release is marshalled to the pool owner.

## 4. Deferred integration

- UART RX parser -> Router: copy only frames that must outlive the parser buffer.
- RPC request/reply mailboxes: separate reserved pools and finite queues; reserve reply capacity before accepting work.
- Monitor: latest-wins snapshot buffer, not a FIFO of every update.
- Recording: ordered queue, gaps/overflow explicit; no monitor-style coalescing.
- Playback: bounded prefetch with credit tied to downstream buffer release.
- TX scheduler: hold the lease until UART driver reports transmission complete, not merely until enqueue.
- Measure free heap, largest block, task stacks, pool high-water marks, queue occupancy and drops on both boards before selecting capacities.

No eRPC payload adapter, UART DMA ownership, cross-task lock, credit accounting or stream scheduler is implemented by this milestone.
