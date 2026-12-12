# Cyberdeck workbench

The web GUI's Cyberdeck tab provides recording and analysis using the tester's
built-in Wi-Fi/BLE radio, W5500 Ethernet interface and internal flash. There are
no placeholder menus for expansion modules that are not fitted.

## AP survey

Start Survey records scan results every 15 seconds until stopped. The live list
shows SSID, BSSID, channel and RSSI. Download `wifi-survey.csv` after stopping.
Columns are epoch seconds, uptime milliseconds, SSID, BSSID, channel, RSSI dBm
and security mode. Epoch seconds stay zero until the device clock synchronizes.
The log stops at its approximately 2 MB limit; download/delete it to begin a new log.

## Packet recording

Choose Wi-Fi or Ethernet and a 15, 30, 60 or 300 second duration in the GUI.
The API accepts 5-300 seconds. Each file has a hard 2 MB limit and a 512-byte
per-packet snapshot; longer frames are truncated with their original lengths
preserved in the PCAP record. A bounded queue reports dropped frames rather
than doing filesystem writes in the radio callback.

Wi-Fi uses Radiotap PCAP (link type 127), with the received channel and signal
strength. It remains on the active 2.4 GHz channel so the hotspot is usable.
Selecting an AP on another channel asks you to join that network first.
Optional BSSID filtering matches the MAC addresses in captured 802.11 frames.
Background scans pause while recording. The counters report observed
deauthentication, disassociation and probe-request frames; the recorder does
not transmit them. Encrypted payloads remain encrypted.

Ethernet uses PCAP link type 1. A switched port exposes the traffic delivered to
that interface, not every conversation on the network. No port mirroring is
configured automatically. Open downloaded files with Wireshark.

## BLE observer

Scan BLE listens passively for eight seconds. Up to 20 device records show
advertised names, address/type, current RSSI and observation counts. Random
addresses can rotate; a record is not proof of a unique person's identity.
Download `ble-latest.csv` for the most recent scan. This is advertisement
discovery, not a sniffer for established Bluetooth connections.

With the Bluetooth GUI disabled, the scanner initializes its own host/controller
and deinitializes them afterward. Captures and active network tools must stop
before starting a BLE scan. The default Bluetooth GUI setting is off to preserve
internal RAM for the dashboard, SSH and other network tools.

## Files and diagnostic sequences

Recorded files stay in the internal flash filesystem through ordinary updates
and resets. Active recordings cannot be downloaded or deleted until stopped.
The file manager supports download and explicit confirmed deletion.

A diagnostic sequence contains at most six non-comment lines and 1 KB of text:

```text
# Check an authorized lab host
ping 192.0.2.1
dns example.com
port 192.0.2.1:443
trace 192.0.2.1
```

Replace the documentation addresses with your own targets. The entire sequence
is validated before execution. Results appear in Tools, and the latest sequence
is stored as `last-sequence.ng`. This is a small command sequencer, not a general
shell or arbitrary script interpreter.

## API

| Method | Path | Purpose |
|---|---|---|
| GET | `/api/cyber` | Storage, capture counters, BLE results and sequence state |
| POST | `/api/cyber?action=survey-on` | Begin logging scan snapshots |
| POST | `/api/cyber?action=survey-off` | Stop the survey |
| POST | `/api/cyber?action=capture-wifi&seconds=30&bssid=` | Start bounded Wi-Fi capture |
| POST | `/api/cyber?action=capture-eth&seconds=30` | Start bounded Ethernet capture |
| POST | `/api/cyber?action=capture-stop` | Flush and close the capture |
| POST | `/api/cyber?action=ble-scan` | Start the passive BLE observer |
| GET | `/api/files` | List filenames, sizes and recording flags |
| GET / DELETE | `/api/file?name=FILENAME` | Download or delete a local file |
| POST | `/api/sequence` | Submit plain-text diagnostic commands |

Cyberdeck files and full controls use the Wi-Fi/Ethernet HTTP interface. The
round touchscreen provides survey, 30-second Wi-Fi recording and BLE buttons.
These file controls are omitted from the Bluetooth-only GUI.
