# Hardware and detected wiring

Target: ESP32-S3 with 16 MB flash, W5500 Ethernet, a GC9A01 round LCD and CST816S
touch. The board layout is detected by probing the touch controller at 0x15.
GPIO numbers below are MCU signals, not connector positions.

| Signal | Current Net Ghost layout | Original monitor layout |
|---|---:|---:|
| LCD SCLK | 38 | 36 |
| LCD MOSI | 40 | 35 |
| LCD CS | 42 | 34 |
| LCD DC | 41 | 33 |
| LCD reset | 18 | 37 |
| LCD backlight | 15 | 21 |
| Touch SDA / SCL | 17 / 16 | 47 / 48 |
| Touch interrupt / reset | 43 / 44 | 38 / 39 |

The original monitor layout was verified on the recovered device. Both maps are
in `src/board.c`; detection occurs before the screen and services start.

| Peripheral | Connection |
|---|---|
| W5500 SPI | SCLK 13, MISO 12, MOSI 11, CS 14 |
| W5500 interrupt / reset | 10 / 9 |
| BME688 I2C | SDA 1, SCL 2; 3.3 V and GND |
| BME688 address | 0x77 first, then 0x76 |

Sensor discovery also checks the selected touch I2C bus as a fallback. A missing
or stale sensor is marked unavailable rather than replaced with synthetic data.
The Bosch BME68x forced-mode driver reports temperature, humidity, pressure and
raw gas resistance. Gas appears only with heater/gas-valid flags. It is not a
calibrated IAQ score, CO2 concentration or smoke detector.

## Memory and storage

PSRAM is disabled in this firmware because GPIO33-37 are used by the original
display. Wi-Fi/TCP buffers and LCD DMA buffers are sized for internal RAM.
The Bluetooth GUI starts off; enabling/disabling that mode restarts the tester.
Temporary BLE observation releases radio memory after each scan.

| Partition | Offset | Size |
|---|---|---|
| NVS | `0x9000` | `0x6000` |
| PHY init | `0xf000` | `0x1000` |
| Factory app | `0x10000` | `0x400000` |
| Internal recording storage (SPIFFS) | `0x410000` | `0xBF0000` |

New blank recording storage is formatted on its first boot. A nonblank
filesystem that fails to mount is not automatically erased. Normal image updates
preserve NVS and recording storage; a full-chip erase removes both.

W5500 supplies Ethernet access, not cable TDR, four-pair wiremap or direct PoE
voltage/current/power metering. PoE information comes from switch discovery
advertisements when available. Features requiring absent external modules have
not been added to this build.
