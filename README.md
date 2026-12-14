# DMX Tester

One PlatformIO project, two ESP-IDF firmwares. M0 skeleton only: boot identity and heap diagnostics, no application GPIO, Ethernet, physical DMX, display or interprocessor initialization. Do not expect working tester functionality.

## Build
Install PlatformIO Core, then run from the root:

    pio run -e display_s3
    pio run -e engine_eth01

Baseline: espressif32 6.13.0 / ESP-IDF 5.5.3, C++20. Display uses generic esp32-s3-devkitc-1 definition with 16 MB flash override and octal PSRAM; board-specific hardware remains to be verified. Display application console uses USB Serial/JTAG; ROM boot messages may still appear on UART0. Do not attach live DMX for initial bench bring-up. Verify actual flash/PSRAM, upload connection and console before flashing. Generated sdkconfig files are per environment; when changing defaults, review/regenerate corresponding generated config.

## Host tests

    cmake -S test/host -B build-host
    cmake --build build-host
    ctest --test-dir build-host --output-on-failure

Reusable code lives under src/lib, not PlatformIO's default top-level lib directory. It is an explicit CMake target. eRPC, ETL, HAL, LightingCore, networking and LVGL integration follow after the M0 build gate. No target build or hardware test claimed until verified.

## Architecture
See [system architecture](docs/architecture/system-architecture-v0.1.md) and [C++ rules](docs/architecture/cpp-design-rules.md).
