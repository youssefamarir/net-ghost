# Net Ghost

[![Net Ghost on the bench with the Ethernet link light on](images/field/cover.jpg)](https://youssefamarir.github.io/projects/net-ghost/#demo)

**A handheld Ethernet and Wi-Fi tester I built for my work as a field technician.**

Is the wall jack live? Is the switch offering Power over Ethernet (PoE)? If the device still won’t work, which switch port should the network engineer check?

I built Net Ghost so I could answer those questions at the jack. When a switch advertises its identity, port and VLAN, I can compare those details with the service the device needs. That has helped me spot misconfigured ports and give the engineer the right interface to check.

| Ethernet link | Switch PoE report | 2.4 GHz signal |
| --- | --- | --- |
| ![Net Ghost showing a 100 Mb/s full-duplex connection](images/field/link.jpg) | ![Switch reports PoE enabled and 13.6 W allocated](images/field/poe.jpg) | ![Signal history showing a strong Wi-Fi reading of −44 dBm](images/field/signal.jpg) |

[Watch the field demo](https://youssefamarir.github.io/projects/net-ghost/#demo) · [Read the illustrated field guide](docs/FIELD-GUIDE.md) · [See the hardware](docs/HARDWARE.md) · [Review test results](VALIDATION.md)

## What I check in the field

- **At the jack** I check link speed and duplex and watch for drops. AutoTest times DHCP and checks the gateway, DNS and internet access separately. In the [photo](images/field/autotest.jpg), DHCP took 9.5 seconds while the gateway answered in 1 ms.
- **At the switch** I use LLDP or CDP information when available. The power screen shows what the switch advertises. It can’t verify voltage at the jack or power under load. A missing PoE advertisement leaves power status unknown.
- **On Wi-Fi** I compare the 2.4 GHz signal at a known good spot and the problem location. A graph of recent signal strength in dBm makes it easier to spot a sustained drop. I check the access point identity separately so roaming doesn’t skew the comparison.

## Inside the tester

I wrote the firmware in C using ESP-IDF 5.5 on an ESP32-S3. The W5500 handles 10/100 Ethernet. LVGL 8.4 drives the round touchscreen. A local web dashboard and an optional Bluetooth interface offer more space for details. Net Ghost grew out of my [SENTRY environmental monitor](https://github.com/youssefamarir/sentry).

![Net Ghost dashboard showing the port, tools and device views](images/web-gui.png)

## Version 2.2.1

This release adds the Cyberdeck workbench and real BME688 environmental readings,
restores compatibility with the original round-display wiring, and fixes an
HTTP-task stack fault when viewing a full BLE scan result list.

| Area | Capabilities |
|---|---|
| Wired diagnostics | Link/DHCP/gateway/DNS/internet AutoTest, static addressing, live port statistics, port LED blink |
| Switch discovery | LLDP, LLDP-MED, CDP and FDP; switch name, port, management IP, VLANs, model and advertised PoE information |
| Wi-Fi | SSID/BSSID, RSSI, security, channel load, AP survey logs, bounded passive PCAP recording and BSSID filtering |
| BLE | Eight-second passive advertisement scan, up to 20 device records, RSSI/name/address/type and CSV export |
| Packet analysis | Existing protocol/top-talker analyzer plus bounded Wi-Fi/Ethernet files for Wireshark |
| Network tools | Ping, traceroute, DNS, TCP port checks, common-port scan, host inventory, link-quality sampling, Wake-on-LAN and bufferbloat sampling |
| Cyberdeck files | Internal flash storage, CSV/PCAP downloads, protected active recordings and explicit deletion |
| Command sequences | Up to six validated ping/DNS/TCP/trace steps with results in Tools |
| Environment | BME688 temperature, humidity, pressure and raw gas resistance; stale/unavailable handling |
| Switch configuration | Existing Ruckus ICX/FastIron SSH VLAN configuration with command preview and confirmation |

The read-only security tools check weak network settings: exposed services,
Wi-Fi security, suspected rogue APs, DNS, SNMP, UPnP, TLS, rogue DHCP and segment
isolation. The ARP inspection self-test announces only the tester's own address.
Use the tester on networks and devices you own or are authorized to check.

## Start using the device

1. Power the flashed board and wait for the interface to start.
2. Join its **NetGhost-XXXX** hotspot; the suffix comes from the device identity.
   The factory default password is **buster1234**. Change it in Settings.
3. Open **http://192.168.4.1/**. Ethernet or joined Wi-Fi URLs appear on Device.
4. Use **Device** for sensor values, **Cyberdeck** for logs/captures/BLE and
   **Config** for the existing SSH switch workflow.

On the round screen, swipe to the Wi-Fi column and down to Cyberdeck for survey,
30-second Wi-Fi recording and eight-second BLE-scan buttons. Environment is in
the Device column. The web interface provides file downloads and full controls.

The dashboard is local HTTP, so use it on trusted networks. Credentials entered
for switch SSH sessions are not saved by the switch-config feature. No user
captures, flash backups, local credentials or personal device logs are included
in this repository or release archive.

## Build and install

The target has **16 MB flash**. Two round-display layouts are detected; see
[hardware and pin maps](docs/HARDWARE.md). PSRAM remains disabled because the
original LCD uses GPIO33-37. Bluetooth GUI starts off to preserve internal RAM;
temporary BLE scanning releases its controller/host memory afterward.

### Build from source

Install PlatformIO, then:

```sh
cp src/secrets.example.h src/secrets.h
python tools/make_web.py
pio run -e esp32s3-eth
```

The example credentials are placeholders; Wi-Fi/MQTT/weather can also be set
later. Windows users can run `./Build-NetGhost.ps1`; Ubuntu users can run
`bash build_ubuntu.sh`. Generated application files are in
`.pio/build/esp32s3-eth/`. Flashing is a separate, explicit step.

### Install a release

Download and extract [net-ghost-v2.2.1.zip](https://github.com/youssefamarir/net-ghost/releases/tag/v2.2.1).
Run the commands below from the extracted directory. The installer validates hashes
and version metadata, matches the selected USB serial, saves a complete 16 MB
backup if one is not supplied, and verifies the written images.

```sh
python -m pip install -r tools/requirements.txt
python -m serial.tools.list_ports -v
python tools/flash_verified.py --port YOUR_PORT --serial YOUR_USB_SERIAL
```

For a local build, add `--images .pio/build/esp32s3-eth`. Normal updates preserve
settings and recorded files. `--erase` explicitly removes them after backup.
See [complete flashing instructions](FLASH_UBUNTU.md) for offsets, Windows/Linux
examples and the identity guard for direct PlatformIO uploads.

## What was verified

Version 2.2.1 was installed and read-back verified on the ESP32-S3. Checks covered
the original display initialization, BME688 samples, AP survey CSVs, passive
Wi-Fi PCAP recording/download, BLE scanning and repeated post-scan HTTP requests.
The final release images have the same hashes as those installed on the device.

Live Ethernet capture and SSH VLAN changes still require testing against a
connected switch. Physical touchscreen taps and Bluetooth-GUI pairing are also
separate from the tested BLE advertisement scanner. See the
[validation record](VALIDATION.md) for the test matrix and measured limits.

## Limits that matter

- Wi-Fi is **2.4 GHz**. Recording stays on the active channel and preserves
  encrypted payloads as received. It is not an offline Wi-Fi decryption tool.
- Captures use **512-byte snapshots**, a **2 MB file cap** and **5-300 second**
  duration bounds. Queue drops are visible. Ethernet sees frames delivered to
  its port, not the whole switched network.
- BLE discovery observes advertisements, not established Bluetooth connections.
- BME688 reports raw gas resistance, not a calibrated IAQ/CO2/smoke measurement.
- W5500 does not provide cable TDR, four-pair wiremap or direct PoE metering.
- There are no added GPS, SD, NFC, sub-GHz or IR module placeholders.

## Project map

| Path | Contents |
|---|---|
| `src/` | Firmware, LVGL UI, radio/network drivers, sensor driver, APIs and recording service |
| `src/board.c`, `src/board.h` | Detected display/touch wiring |
| `src/cyber.c`, `src/ble_scanner.c`, `src/pcap_file.c` | Survey/capture/files/sequence service, BLE observer and PCAP encoder |
| `src/switchcfg.c` | SSH switch configuration |
| `web/` | Web GUI source and generated Bluetooth page |
| `tools/` | Web generation, identity-checked flash/log helpers and manifest generator |
| `tests/` | Host C, JSON and installer regression tests; optional Windows browser smoke test |
| `firmware/` | Release manifest, SHA-256 checksums and validation log |
| `docs/` | Cyberdeck usage/API and hardware details |

Read [Cyberdeck usage](docs/CYBERDECK.md), [hardware](docs/HARDWARE.md),
[validation](VALIDATION.md) and the [changelog](CHANGELOG.md).
