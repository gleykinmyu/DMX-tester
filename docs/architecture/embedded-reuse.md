# Reuse of Embedded libraries

Source: gleykinmyu/Embedded, main at b6ec7a4da2e4b620dd20eeb3b28c6c9a4ac42a11. Imported first-party code only as requested by project owner. Preserve attribution and record local changes; no edits to Embedded itself.

Imported libs/Interfaces/ms_timer.hpp -> src/lib/time/ms_timer.hpp. Original MISC::MsTimer / ReplyTimer retained. Timer still uses a four-byte uint32_t deadline and modulo comparison; original stopped sentinel zero shifts an exact zero deadline by one millisecond. Use monotonic modulo-2^32 milliseconds and poll within half a cycle of deadline. Adaptations: bound duration to 2^31-2 inclusive, checked bool start/startOnce/extend, reject exhausted ReplyTimer start (including max_attempts=0) without altering state, avoid uint8 wrap. LinkSession now uses two MsTimers. Source code does not allocate; CI includes test of timer size, wrap, bounds, zero deadline, attempts and restart. For future ESP-IDF conversion use monotonic esp_timer_get_time()/1000 narrowed explicitly at platform boundary; not wall time. No production timer driver yet.

Other reviewed candidates (source read, not yet tested/imported):
- Interfaces/bitmask.hpp: overlaps tested EnumFlags; compiler intrinsic and raw conversion semantics differ.
- Interfaces/crc.hpp: CRC16-CCITT and CRC32 ISO-HDLC, not CRC32C.
- Interfaces/callback.hpp: static storage per lambda type and no concurrent bind/invoke; compare ETL delegate first.
- Interfaces/ringbuffer.hpp: volatile counters do not synchronize cross-core or ISR/worker access; use appropriate RTOS primitive or synchronized bounded container.
- Interfaces/obj_bank.hpp: useful when all fixed slots have shared constructor args and index; standard array sufficient otherwise.
- Interfaces/slot_pool.hpp: contiguous range allocator with relocation/compaction; unsuitable for stable live frame addresses without pinning; candidate for other variable-size ranges.
- mem/obj_registry.hpp, mem/list.hpp, comm/job.hpp: registry/intrusive job lifecycle are interesting, but no generation protection established, ownership and synchronization need audit. JobNet retries automatically with 8-bit txn; do not apply to non-idempotent RPC.
- mem/byte_writer.hpp: writer uses slot.hpp, reader pulls backwards; zero return on underflow and clear wipes full capacity; not a direct replacement for current forward wire decoder.
- dmx/dmx_data.hpp: excludes start code; fixed 512 levels lacks valid slot count; retain existing DmxBuffer.
- dmx/artnet/artnet.hpp: OpDmx over IUdp and binding registry, useful base for adapter; review protocol validation, source identity, slot length, ownership before import. showFile directory noted for later review, not audited in this change.

No changes to Status. No new dependency on the old STM/AVR board code.
