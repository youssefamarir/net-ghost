# Build and flash Net Ghost 2.2.1

These instructions apply to the 16 MB ESP32-S3/W5500 target with one of the
[supported display layouts](docs/HARDWARE.md). Select your own port and USB
serial explicitly; the checked installer does not guess among connected boards.

## Prebuilt firmware: Windows, Linux or macOS

Download [net-ghost-v2.2.1.zip](https://github.com/youssefamarir/net-ghost/releases/tag/v2.2.1) from the release assets.
Extract it and run these commands from the extracted directory. The source archives do not include the prebuilt images.

```sh
python -m pip install -r tools/requirements.txt
python -m serial.tools.list_ports -v
python tools/flash_verified.py --port YOUR_PORT --serial YOUR_USB_SERIAL
```

Replace both placeholders with the port and serial reported for the intended
board. For example, the port may be `COM9` on Windows or `/dev/ttyACM0` on Linux;
port names alone are not device identities. Close that board's serial monitor
before flashing. Other connected boards need not be unplugged.

The installer checks the image manifest and app version before opening a port.
It checks the USB identity before every esptool operation. On the first install
it saves a full 16 MB recovery image in the ignored `backups/` folder; an existing
backup must have the full size. Use `--backup PATH` to select one yourself.

It writes the three images with these settings, then verifies the written data:

| Image | Offset |
|---|---|
| `bootloader.bin` | `0x0` |
| `partition-table.bin` (or build output `partitions.bin`) | `0x8000` |
| `firmware.bin` | `0x10000` |

Chip: **esp32s3**. Flash: **DIO, 16 MB, 80 MHz**.
Ordinary updates retain NVS and the recording partition. `--erase` is an explicit
full-chip erase after backup and removes settings, CSV logs and captures.

## Build on Windows

Install the PlatformIO VS Code extension or PlatformIO CLI. In PowerShell:

```powershell
.\Build-NetGhost.ps1
python tools/flash_verified.py --port YOUR_PORT --serial YOUR_USB_SERIAL --images .pio/build/esp32s3-eth
```

The build helper creates an ignored placeholder `src/secrets.h` when needed,
regenerates both web pages and refreshes stale CMake version metadata. Use Python
with the packages in `tools/requirements.txt` for the flash step.

## Build on Ubuntu

```sh
sudo apt install python3-venv build-essential
bash build_ubuntu.sh
bash flash_ubuntu.sh /dev/ttyACM0 YOUR_USB_SERIAL
```

The helpers use local virtual environments. If access to the selected port is
denied, add your user to the appropriate serial-device group (commonly `dialout`)
and log out/in before retrying. Neither helper chooses another connected board.

## Direct PlatformIO uploads

The upload hook requires `NETGHOST_USB_SERIAL` to match the chosen port:

```sh
NETGHOST_USB_SERIAL=YOUR_USB_SERIAL pio run -e esp32s3-eth -t upload --upload-port YOUR_PORT
```

PowerShell equivalent:

```powershell
$env:NETGHOST_USB_SERIAL = 'YOUR_USB_SERIAL'
pio run -e esp32s3-eth -t upload --upload-port YOUR_PORT
```

This direct path performs the usual PlatformIO upload; the separate checked
installer also supplies full-flash backup and explicit read-back verification.

## Local checks

```sh
python tools/check_device.py --port YOUR_PORT --serial YOUR_USB_SERIAL --command check --seconds 12
python tools/check_device.py --port YOUR_PORT --serial YOUR_USB_SERIAL --command cybercheck --seconds 55
python tools/check_device.py --port YOUR_PORT --serial YOUR_USB_SERIAL --command ble --seconds 18
```

`check` requests the five local HTTP endpoints. `cybercheck` exercises a survey,
short passive Wi-Fi capture, local downloads, rejected invalid requests, a TCP
check against the tester itself and a BLE scan. `ble` repeats only the observer.
Run `check` after `ble` to exercise the post-scan dashboard regression.
Logs and backups can contain private information and are excluded from Git.
