# DMX Tester

One PlatformIO project, two ESP-IDF firmwares. M1.1 diagnostic UART bench: boot identity, link handshake, bidirectional bounded echo RPC, LVGL9 touchscreen diagnostics on S3. No Ethernet, physical DMX or other application peripheral I/O. Hardware validation required; not yet a functional lighting tester. See [LVGL bench checklist](docs/testing/diagnostics-lvgl-bench.md). Both controllers require BEN2 firmware; BEN1 is not compatible.

## Build
Install PlatformIO Core and initialize the pinned ETL submodule, then run from the root:

    git submodule update --init --recursive

    pio run -e display_s3
    pio run -e engine_eth01

Baseline: espressif32 6.13.0 / ESP-IDF 5.5.3, C++20. Display uses generic esp32-s3-devkitc-1 definition with 16 MB flash override and octal PSRAM; board-specific hardware remains to be verified. Display application console uses USB Serial/JTAG; ROM boot messages may still appear on UART0. Do not attach live DMX for initial bench bring-up. Verify the provisional UART pinout before flashing the M1 bench firmware. Verify actual flash/PSRAM, upload connection and console before flashing. Generated sdkconfig files are per environment; when changing defaults, review/regenerate corresponding generated config.

## Host tests

    cmake -S test/host -B build-host
    cmake --build build-host
    ctest --test-dir build-host --output-on-failure

Reusable code lives under src/lib, not PlatformIO's default top-level lib directory. It is an explicit CMake target. M0 host and both firmware builds passed in CI run 49334646697. ETL 20.48.1 is pinned as a Git submodule. Its integration probe is compiled into both firmware targets and runs at boot; the same probe is tested on host with ordinary allocation instrumentation. New integration requires CI verification; no hardware tests yet. M1 diagnostic echo is not production eRPC. eRPC, HAL, LightingCore, networking and LVGL follow.

## Architecture
See [system architecture](docs/architecture/system-architecture-v0.1.md) and [C++ rules](docs/architecture/cpp-design-rules.md).
