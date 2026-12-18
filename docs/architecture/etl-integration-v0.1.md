# ETL integration v0.1

M0 baseline verified: CI run 49334646697, commit 72a008d. PlatformIO reports ETH01 RAM 12592 bytes, app flash 161845 bytes; S3 RAM 14880 bytes, app flash 183961 bytes. These are build estimates, not runtime free heap or total board storage.

ETL 20.48.1 (7f290365a9f1b72bf89b4b77ec7dbe39b228bd8e) is pinned as a Git submodule under third_party/etl. Initialize with git submodule update --init --recursive. No upstream files edited. Both ESP-IDF targets and host use one profile (config/etl/etl_profile.h), STL enabled, ETL exceptions disabled, push/pop checks enabled, custom assert handler registered before use. Expected resource exhaustion is handled via full/empty/available checks in the owning context; invariant violations fail fast via abort. Do not use ordinary ETL containers as concurrent queues without synchronization. Fixed capacity may waste RAM; sizes remain subject to profiling.

Initial shared probe exercises vector, queue, pool, string and circular buffer with scalar elements and a pool object with an observable nontrivial destructor. Host test tracks ordinary C++ new/new[] and direct malloc/calloc/realloc linker references on Linux; not comprehensive interception of all library allocations. Probe is also compiled and run on boot in both firmware roles (boot results require actual hardware). No generic container wrappers or application pools created. Remove the temporary probe from production startup when integration is established. CI results for this change and hardware validation remain pending.

## First CI correction

CI run 49383914667 showed that pool<T>::destroy checks is_base_of<U,T> in ETL 20.48.1, so a scalar pool cannot use destroy. The shared probe now exercises construction/destruction of a class object (counts destructor calls) plus scalar allocate/release. Upstream code is unchanged. Check expected exhaustion before allocating; never release an object with a nontrivial destructor without destroying it. New CI verification pending.


## Fixed object ownership

The buffer ownership milestone wraps the already-pinned ETL 20.48.1 `etl::pool<T,N>` in `util::FixedObjectPool`. ETL remains unmodified. The wrapper supplies move-only RAII leases, explicit placement construction/destruction, checked exhaustion, high-water and failed-acquire counters. The pool is intentionally single-owner/externally synchronized; ETL pool and queue are not assumed thread-safe. A host test also transfers a move-only lease through `etl::queue` and instruments ordinary C++ allocation plus direct malloc/calloc/realloc references. See ../architecture/buffer-ownership-v0.1.md.
