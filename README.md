# DMX Tester

One PlatformIO project, two ESP-IDF firmwares. Development integration: boot diagnostics, bounded eRPC runtime and a separately enabled intercontroller UART bench. No Ethernet, physical DMX, or display functionality yet.

## Build
Install PlatformIO Core and native erpcgen prerequisites (make, C++ compiler, bison, flex and libfl-dev on Ubuntu 24.04), then run from the root:

    git submodule update --init --recursive

    make -C third_party/erpc/erpcgen -j2 build=release install PREFIX=/tmp/dmx-erpc-tools
    python3 tools/generate_rpc.py --erpcgen /tmp/dmx-erpc-tools/bin/erpcgen

    pio run -e display_s3
    pio run -e engine_eth01

Baseline: espressif32 6.13.0 / ESP-IDF 5.5.3, C++20. Display uses generic esp32-s3-devkitc-1 definition with 16 MB flash override and octal PSRAM; board-specific hardware remains to be verified. Display application console uses USB Serial/JTAG; ROM boot messages may still appear on UART0. Do not attach live DMX for initial bench bring-up. Verify actual flash/PSRAM, upload connection and console before flashing. Generated sdkconfig files are per environment; when changing defaults, review/regenerate corresponding generated config.

## UART bench (not the default firmware)

After confirming the wiring and console settings:

    pio run -e display_s3_rpc_bench
    pio run -e engine_eth01_rpc_bench

These explicit environments enable the echo bench and 1000 Hz FreeRTOS tick.
Do not flash before verifying pinout; see [bench instructions](docs/protocols/rpc-uart-bench-v0.1.md).

## Host tests

    cmake -S test/host -B build-host
    cmake --build build-host
    ctest --test-dir build-host --output-on-failure

For generated RPC tests after generation:

    cmake -S test/rpc -B build-rpc/host
    cmake --build build-rpc/host
    ctest --test-dir build-rpc/host --output-on-failure

Reusable code lives under src/lib, not PlatformIO's default top-level lib directory. It is an explicit CMake target. M0 host and both firmware builds passed in CI run 49334646697. ETL 20.48.1 is pinned as a Git submodule. Its integration probe is compiled into both firmware targets and runs at boot; the same probe is tested on host with ordinary allocation instrumentation. New integration requires CI verification; no hardware tests yet. Physical validation, HAL, LightingCore, networking and LVGL remain open.

## Architecture
See [system architecture](docs/architecture/system-architecture-v0.1.md) and [C++ rules](docs/architecture/cpp-design-rules.md).
