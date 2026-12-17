# M1.1 — touchscreen diagnostics bench (BEN2)

Both firmware targets must be updated together: BEN2 is intentionally incompatible with BEN1 (different handshake contract). Remain on feature/intercpu-link. This is still a bench, not a lighting tester; no Art-Net, DMX or storage driver is enabled.

## Hardware and dependencies

Waveshare ESP32-S3-Touch-LCD-7 (800x480 RGB565, GT911, **not 7B**). Verify the actual board revision. Pin/timing/CH422G values are based on [vendor LVGL9 example](https://github.com/waveshareteam/ESP32-S3-Touch-LCD-7/tree/main/examples/ESP-IDF/09_lvgl_v9_demo) and the [Waveshare wiki](https://www.waveshare.com/wiki/ESP32-S3-Touch-LCD-7). Independent C++ hardware wrapper with ESP-IDF panel/touch drivers, pinned LVGL 9.2.2, Espressif esp_lvgl_port 2.6.3 and GT911 1.1.3. No code from Embedded imported. Two 800x480 RGB565 framebuffers in PSRAM (~1.46 MiB total) plus bounce buffers. Data cache line 64 B, 16 MHz panel PCLK. Actual panel/touch orientation, flicker and memory use require hardware validation.

Only S3 target resolves display dependencies via conditional IDF manifests. Separate component-manager lock files per chipset. Keep existing PlatformIO environments, toolchain and UART pinout. First build needs access to ESP Component Registry. If the saved sdkconfig predates LVGL, regenerate only the selected generated sdkconfig after backing up any local overrides.

## Class architecture

* WaveshareDisplay: hardware ownership and LVGL port initialization.
* Widget, MetricRow, StatusBadge, ActionButton: reusable project micro-UI widgets. Noncopyable wrappers, parent LVGL tree owns handles. They are not coupled to UART or application state. Current lifetime is the entire boot; page navigation and destruction policy will be added before multi-page use.
* NodeCard: composition of repeated metrics; DiagnosticsPage: composition of two cards plus action buttons and status. All actual widget updates occur in LVGL task timer every 200 ms; setup is performed under port lock.
* DiagnosticsModel: fixed single-slot FreeRTOS latest-value mailbox with copied snapshots, atomic command request (last command wins). LVGL never touches LinkEndpoint. No LVGL call from UART owner.
* DiagnosticsService: local counters and protocol counter baseline; DiagnosticsProxy: remote snapshot freshness and session guard. Explicit fixed-size LE snapshot wire representation, no struct memory layout on wire. BEN2 uses tagged diagnostic RPCs (echo, snapshot, reset), not production eRPC. Display reserves outgoing lane 0 for 5 Hz remote snapshot / one-shot reset, remaining two lanes for echo; ETH01 still has 3 echo lanes. The existing host stress tests continue to test 3+3 raw RPC transport.
* Reset counters updates local baseline and requests one remote reset. Acknowledged/failed displayed separately; no automatic reset replay. In-flight RPC completions may increment newly reset counters, so zero is not guaranteed while traffic runs. Console protocol counters are lifetime counters. Restart link resets only local session; both peers renegotiate. Remote stale/old-session data displays -- and NO DATA, never cached values presented as live.

## Bench steps

Build both environments as before (pio run -e display_s3 / pio run -e engine_eth01) and flash both. The screen should appear even without the ETH01 attached; if LCD init fails, UART bench and USB diagnostic log still run. Local card reads S3, remote card reads ETH01, initially NO DATA. After session handshake both cards should show READY and RPC OK should increase. Verify tap Reset counters -> acknowledgement and both visible counts restart. Tap Restart link -> WAITING / NO DATA then a new session and increasing counts. Disconnect/reset either peer and verify stale values disappear; restore link. Repeat ten minutes, check serial logs and GUI reduce to stable counters, no unexpected timeout/bad frames; log max RTT, heap/stack. No need to connect physical DMX.

PC verification covers serialization, malformed payload rejection, counter reset baseline, stale session and 32-bit tick wrap, plus prior endpoint tests. It does not attest actual LCD rendering, touch, UART or ESP32 memory timing. Host compiler and firmware CI results should be checked at the tested commit.
