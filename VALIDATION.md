# Net Ghost 2.2.1 validation

Release images were built with PlatformIO Espressif32 6.12.0, ESP-IDF 5.5.0,
GCC 14.2.0 and LVGL 8.4, then installed and read-back verified on a 16 MB ESP32-S3
using the original round-display wiring. Version metadata, checksum and image
validation hash were checked. Public firmware hashes are in
[`firmware/SHA256SUMS`](firmware/SHA256SUMS) and the
[`manifest`](firmware/manifest.json).

The public images are the same three image files used for that verified install.
The app image is 2,073,616 bytes; linked static RAM is 95,992 bytes and linked
flash usage is 2,073,211 bytes of the 4 MB app partition. These linker figures do
not include additional runtime allocations.

## Hardware checks completed

| Check | Observed result |
|---|---|
| Board detection | Original GC9A01/CST816S wiring selected; display initializes at 40 MHz SPI with DMA |
| W5500 | Driver and Ethernet network interface initialize |
| BME688 | Detected at 0x77 on SDA 1 / SCL 2; live temperature, humidity, pressure and heater-valid gas resistance |
| Local web/API | HTTP 200 for `/`, `/api/status`, `/api/sensors`, `/api/cyber`, `/api/files` |
| AP survey | CSV created, appended, saved and downloaded |
| Wi-Fi capture | Five-second recording: 189 packet records / 45,320 bytes; complete PCAP structure and download size checked |
| Storage retention | Earlier 171-record and 135-record PCAP files remain readable across normal firmware updates |
| BLE observer | Repeated eight-second scans; up to 20 device records, hundreds of observed advertisements, CSV save/download |
| Post-scan regression | Full-result BLE scans followed by all five HTTP checks pass without reboot; BME688 samples continue |
| Bad input | Invalid file paths and unsupported sequence commands return HTTP 400 |
| Diagnostic sequence | TCP port 80 checked on the tester's own loopback interface |

BLE radio/host teardown returns free heap to roughly 67-70 KB before the scan
task releases its own stack. A 2.2.0 regression exposed excessive HTTP stack
usage after full BLE results. Version 2.2.1 serializes the BLE JSON directly into
the heap response buffer instead of using a 3.5 KB local array. Repeated
scan-to-dashboard cycles exercise this exact path.

## Host checks

`python tools/check_host.py` runs:

- PCAP Ethernet/Radiotap headers, timestamps, snapshot truncation and invalid
  record rejection.
- Existing PoE decoder tests for malformed/truncated TLVs, 802.3/LLDP-MED/CDP
  roles, class/pair fields and power scaling.
- JSON serialization for missing, valid, heater-warming and stale BME688 states.
- Syntax checks for both generated GUI scripts.
- Installer regressions for device-identity mismatch, corrupted image manifests
  and invalid application descriptors. These tests do not access real USB ports.

An isolated headless Edge smoke test at 390 px and 1000 px also exercised all ten
web tabs, units, AP/BLE rendering, file links and hostile labels remaining text.
The optional Windows helper is `tests/test_web.cjs`; it needs the host JSON
fixture executable at `tests/json-test.exe` and Edge installed.

GitHub Actions repeats host checks and a clean Ubuntu firmware build. The SENTRY
repository separately checks its CAD source and derived exports.

## Scope limits

Live Ethernet packet capture and Ruckus/FastIron SSH VLAN changes have not been
tested against a connected switch. Touchscreen taps and Bluetooth-GUI pairing
remain separate physical checks; the passive BLE advertisement scanner was
tested on the board. No DRC, calibration or certification claims are inferred
from these firmware tests.

Device-specific serial numbers, full flash backups, user credentials, captures
and raw logs stay local and are not part of this public validation record.

## Repeating board checks

See [flashing and local checks](FLASH_UBUNTU.md). After a BLE scan, run the local
HTTP check again. Use a network you are authorized to record and inspect the
downloaded PCAP in Wireshark. Each hardware layout and network/switch combination
needs its own bring-up check.

---

## Historical validation records

The records below describe older versions and their memory configurations.

# v1.6 validation

Done here (no hardware attached):
- Firmware builds with ESP-IDF 5.5 with zero warnings; image 1.88 MB of the 4 MB app partition,
  static internal RAM 60 %. TCP window 65534, AMPDU RX/TX, NimBLE bond storage confirmed in sdkconfig.
- Every screen page rendered in the desktop LVGL simulator (connected and disconnected data),
  checked against the round glass. PIN overlay and toasts rendered.
- Swipe navigation simulated with a virtual touch panel: left/right across column tops, up/down
  through every column, left/right from lower pages jumps to the next column top, edges stop.
- `ble.html` tested in headless Chrome against a fake Bluetooth device that relays to a mock API:
  connect, retry while pairing, every tab polling, settings save, link drop and auto-reconnect.

Check on the hardware:
- Wi-Fi and Ethernet speed tests (Tools column) against v1.5's numbers.
- Phone pairing: PIN appears on the tester, phone accepts it, reconnect without PIN, Forget phones.
- Bluetooth GUI from GitHub Pages in Chrome (Android) and Bluefy (iPhone).
- PoE page with a switch that sends LLDP-MED or CDP power TLVs.

# v1.5 validation

## Completed

- **ESP32-S3 target build passed** using PlatformIO Espressif32 6.12.0,
  ESP-IDF 5.5.0, GCC 14.2.0 and LVGL 8.4.0. Full successful output is in
  `firmware/BUILD_LOG.txt`.
- Linked static RAM: **75,828 bytes**. Linked flash usage: **1,848,795 bytes**
  of the 4 MB application partition. These are linker figures, not measured
  runtime free heap. Wi-Fi, TLS and UI allocate additional heap at runtime.
- `firmware.bin` is **1,849,200 bytes**. esptool 5.6.0 image inspection validates
  its checksum/hash, ESP32-S3 target, 16 MB flash setting, application version
  `1.5.0` and ESP-IDF `5.5.0`.
- Partition table checked: NVS `0x9000..0xefff`, PHY initialization at `0xf000`,
  4 MB factory app at `0x10000`. The flash script writes separate bootloader,
  partition and application files; it does not write or erase the NVS range.
- **PoE decoder tests passed** with AddressSanitizer/UndefinedBehaviorSanitizer:
  short/malformed TLVs, role flags, unknown class/pairs, 802.3 power scaling,
  LLDP-MED power, CDP available-power offset, minimum CDP length and integer range.
- **Status JSON stress fixture passed**: 24 APs, 10 alerts and escaped text;
  7,448-byte valid JSON in a 16,384-byte buffer. This is a stress fixture,
  not an exhaustive proof for every possible state/string combination.
- **Browser GUI checks passed** at 390-pixel mobile width: all eight tabs,
  no page errors/horizontal document overflow, Wi-Fi-test action, settings-save
  request, large-text rendering and hiding disconnected/stale PoE data.
- **Native LVGL software render passed** for all 19 round-display pages at
  both Standard and Large text sizes. New detail pages use vertical scrolling;
  long status values scroll horizontally within their allocated space.
- Ubuntu shell scripts pass `bash -n`; esptool 5.6.0 supports the flash command's
  options and segmented address/file format.
- The original display driver, pin definitions, packet analyzer, battery
  monitor and main runtime source remain unchanged.

The preview/test fixture uses synthetic example networks and speed values.
Those values are not real measurements and are not compiled into the firmware.
Only the application source files listed in `src/CMakeLists.txt` are compiled.

## Still requires the physical tester

No board was attached during this update. After flashing:

1. Confirm the original LCD, touch, Ethernet, QR/hotspot and existing tools work.
2. Join upstream Wi-Fi in the GUI, then run **Wi-Fi Speed** with Ethernet also
   connected. The firmware binds the HTTP data socket to the station interface;
   verify actual behavior on your network.
3. Check disconnected Wi-Fi, loss of internet, stop/cancel and scan-in-progress
   behavior. Throughput values must come from your device, not this document.
4. Check LLDP/CDP power details on a known switch that sends the power TLVs.
   Verify that details become unavailable when unplugged or expired.
5. Change text size/contrast, reboot, and confirm the saved setting remains.

Cable length, four-pair wiremap and actual PoE voltage/current/watts cannot be
validated as measurements because this hardware does not measure them.

## Run the host decoder and JSON checks yourself

From the project directory on Ubuntu with GCC installed:

```bash
gcc -std=c11 -Wall -Wextra -Werror -I src src/poe_decode.c tests/test_poe.c -o /tmp/buster-poe-test
/tmp/buster-poe-test
gcc -std=c11 -Wall -Wextra -Werror -Wno-format-truncation -I src src/json.c src/poe_decode.c tests/json_fixture.c -o /tmp/buster-json-test
/tmp/buster-json-test | python3 -m json.tool > /tmp/buster-status-fixture.json
```

## Build environment note

The initial SDK setup in this isolated environment could not use a newer
component-manager process-discovery helper. The build used the SDK-compatible
`idf-component-manager==2.2.0` in the IDF build environment. This did not change
application code or hardware settings. Ordinary Ubuntu process access should
not require that workaround.
