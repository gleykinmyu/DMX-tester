# DMX Tester — Hardware Architecture

**Document:** Hardware Architecture Specification  
**Version:** 0.1-draft  
**Status:** Hardware inventory captured from the current design discussion. Exact part numbers, electrical ratings and GPIO assignments remain to be verified.  
**Platform:** PlatformIO + ESP-IDF (both controllers)

## 1. Hardware design baseline

The physical device concept is already defined. This document records the known hardware and assigns functional ownership between the two controllers; it does not attempt to redesign the enclosure or power system.

### 1.1 Main assemblies

- Waveshare ESP32-S3-Touch-LCD-7 display/controller board.
- Wireless-Tag ESP32-ETH01 Ethernet/controller board.
- One isolated, auto-direction, half-duplex RS-485 transceiver module for the physical DMX connection.
- Two XLR connectors, DMX IN and DMX OUT, electrically wired in parallel for inline insertion into an existing DMX cable.
- Battery-powered device.
- Two flashlight/light outputs, each switched by a MOSFET and intended to support PWM dimming.
- One accelerometer for automatic display orientation.
- Two ambient-light sensors for automatic display brightness control.

## 2. Controller responsibility

### 2.1 ESP32-S3-Touch-LCD-7 — UI and storage

Owns functions that are local to the display and user interaction:

- LCD and LVGL;
- touch input;
- SD-card access and filesystem;
- show-file catalog and metadata;
- recording file writer;
- playback file reader / prefetch;
- accelerometer sampling and display orientation;
- ambient-light sensor sampling and display brightness policy;
- UI, configuration and user interaction.

The accelerometer and ambient-light sensors are recommended to be connected to the S3, because their primary consumers (display orientation and backlight brightness) are local to this controller. This avoids unnecessary RPC latency and makes these functions available even if the ETH01 link is down.

The Waveshare board already uses its I2C bus for the touch controller and CH422G GPIO expander (board pin mapping to be confirmed against the exact revision). Additional I2C sensors may share this bus only after checking address conflicts, voltage levels, pull-ups and bus loading. If addresses conflict, use a sensor address-select pin, a second I2C controller/bus on available pins, or an I2C multiplexer.

### 2.2 ESP32-ETH01 — Lighting Engine and peripheral I/O

Owns functions that interact with lighting protocols and external outputs:

- Ethernet / Art-Net / sACN;
- physical DMX interface;
- LightingCore and Universe routing;
- generator and playback scheduler;
- two MOSFET-switched flashlight outputs, with PWM capability;
- RPC endpoint for the S3;
- status and diagnostics.

The flashlight outputs are independent hardware outputs, not lighting-protocol modes. Their GPIO assignment, PWM channel/timer allocation, MOSFET topology, gate resistors, gate pulldowns and load-current requirements are TBD.

## 3. Physical DMX interface

### 3.1 Known topology

- One isolated RS-485 transceiver module with automatic direction control.
- Logic-side pins visible on the supplied module image: GND, RXD, VCC and TXD.
- Bus-side terminals visible on the supplied module image: A+, B−, shield and bus-side GND.
- The two XLR connectors are electrically connected in parallel, so the tester can be inserted inline in a DMX cable.
- The transceiver is connected as a tap to the shared differential pair.

The exact module manufacturer, model, supply range, isolation rating, maximum data rate and automatic-direction timing have not yet been verified. The IC markings in the supplied photograph are not sufficiently clear to use as a definitive part identification.

### 3.2 Electrical implications

- The parallel XLR wiring provides continuity/pass-through; it does not regenerate, buffer or isolate the DMX line.
- The RS-485 receiver is a tap on the shared line. Its input loading and any onboard bias/termination components must be checked.
- A 120-ohm termination must not be permanently enabled in an inline tester. If the module includes termination, it must be disabled for inline use; termination belongs at the physical end of the DMX bus.
- The auto-direction circuit controls when this module drives the bus. It does not arbitrate bus ownership and cannot prevent a collision with another active DMX transmitter.
- When this tester transmits DMX onto the parallel-through bus, any upstream transmitter must be silent, disconnected or isolated. If the product must inject DMX while an upstream source remains electrically connected and active, the hardware needs an additional source-isolation / bus-switching stage.
- Automatic-direction behavior must be tested against DMX512 BREAK, MAB, slot timing and continuous frame transmission. A module designed for ordinary asynchronous serial traffic is not automatically proven suitable for DMX512 or RDM.
- Confirm whether the module supports the required logic supply and 3.3-V UART levels. ESP32 GPIOs are not 5-V tolerant; do not connect a 5-V RXD output directly to an ESP32 input.
- Verify XLR pin mapping and A/B polarity against the module documentation and a known-good DMX fixture. Do not infer DMX polarity solely from generic RS-485 A/B naming.

### 3.3 Logical model

The physical DMX interface is one protocol block with RX and TX capabilities. It is not a device-wide operating mode. Because the physical layer is half-duplex and the XLRs share one pair, RX and TX cannot occur simultaneously on that same physical bus. This constraint belongs to the DMX adapter and its bus-ownership policy; Art-Net and sACN remain independently capable of simultaneous network RX/TX.

## 4. Inter-controller UART

The agreed logical connection is:

| Direction | ESP32-S3-Touch-LCD-7 | ESP32-ETH01 |
|---|---|---|
| S3 → ETH01 | UART0 TX, GPIO43 (provisional) | UART1 RX, GPIO35 |
| ETH01 → S3 | UART1 TX, GPIO4 | UART0 RX, GPIO44 (provisional) |
| Reference | GND | GND |

Initial target: 921600 baud, 8N1, full duplex.

The Waveshare UART selection switch and UART0 console/bootloader interaction must be validated on the actual board revision. A separate debug/logging path is required so diagnostic text cannot corrupt the binary inter-controller protocol.

## 5. Known peripheral inventory and recommended ownership

| Hardware | Function | Recommended controller | Interface / notes |
|---|---|---|---|
| LCD | User interface | ESP32-S3 | Existing RGB interface |
| Touch controller | Touch input | ESP32-S3 | Existing I2C |
| SD card | Show files and logs | ESP32-S3 | Existing board interface |
| Accelerometer | Automatic display orientation | ESP32-S3 | Prefer local I2C/SPI connection |
| Ambient-light sensor 1 | Brightness measurement | ESP32-S3 | I2C/ADC depends on selected part |
| Ambient-light sensor 2 | Brightness measurement | ESP32-S3 | Check address conflict if I2C |
| Ethernet PHY | Ethernet | ESP32-ETH01 | Existing RMII |
| DMX transceiver | Physical DMX RX/TX | ESP32-ETH01 | UART plus isolated RS-485 module |
| Flashlight output 1 | LED/light control | ESP32-ETH01 | MOSFET low-side/high-side topology TBD; PWM planned |
| Flashlight output 2 | LED/light control | ESP32-ETH01 | MOSFET topology TBD; PWM planned |
| Battery/power system | Power distribution | System-level | Battery chemistry, rails, regulators and monitoring TBD |

## 6. Hardware design constraints to preserve

1. Keep display, touch, SD and display sensors local to the S3.
2. Keep Ethernet, physical DMX and flashlight outputs local to the ETH01.
3. Keep the inter-controller UART separate from the physical DMX UART.
4. Treat the isolated RS-485 bus-side ground and logic-side ground as separate electrical domains. Do not join them casually; follow the module isolation design.
5. Do not add an inline 120-ohm termination unless it is explicitly switchable and disabled during pass-through operation.
6. Keep time-critical DMX processing independent of SD-card and LVGL activity.
7. All GPIO assignments must be checked against the exact ETH01 and Waveshare board revisions and their schematics before being frozen.

## 7. Open hardware verification items

### 7.1 RS-485 module

- Manufacturer / product link / exact model.
- Logic-side VCC range and UART output-high voltage.
- Isolation voltage and creepage/clearance rating.
- RS-485 transceiver exact part number and data-rate capability.
- Automatic direction detection method and hold/release timing.
- Presence and value of termination and bias resistors.
- ESD/surge protection and bus loading.
- XLR pin 1 / pin 2 / pin 3 mapping.

### 7.2 Sensors

- Accelerometer exact part number, interface and I2C address.
- Ambient-light sensor part numbers, interface and I2C addresses.
- Whether the two light sensors need separate optical fields of view and independent calibration.

### 7.3 ETH01 outputs

- Flashlight LED supply voltage and maximum current per output.
- MOSFET type and gate-drive topology.
- Required PWM frequency and resolution.
- GPIO availability after Ethernet, UART and DMX assignments.

### 7.4 Battery and power

- Battery chemistry, series cell count and voltage range.
- Regulated rails required by both boards, sensors, transceiver and flashlight loads.
- Peak current and brownout margin, especially with LCD backlight, Ethernet activity and both lights on.
- Charging and protection architecture.
- Battery voltage / state-of-charge measurement method.

## 8. Next design deliverables

1. Verified board-revision and GPIO allocation table.
2. DMX module electrical interface and timing validation note.
3. Power-tree and battery budget.
4. Sensor bus and address plan.
5. Flashlight MOSFET / PWM interface definition.
6. Final hardware block diagram and connector pinout.
