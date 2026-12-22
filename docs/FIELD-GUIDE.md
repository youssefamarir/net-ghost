# At the wall jack with Net Ghost

When someone tells me a desk phone has gone dark, I have two questions before I call the network engineer. Can I get a link at that jack? Does the switch say it’s offering power? I built Net Ghost to answer those questions where the problem is happening. I can start on the [home screen](../images/field/home.jpg) and swipe through the results with one hand.

[Project overview](../README.md) · [Hardware](HARDWARE.md) · [Firmware validation](../VALIDATION.md)

## 1. Check the link and the power offer

| Cable & Link | PoE Power |
| --- | --- |
| ![Net Ghost reports a 100 Mb/s full-duplex Ethernet link](../images/field/link.jpg) | ![The switch advertises PoE enabled and 13.6 W allocated over LLDP](../images/field/poe.jpg) |

**Link.** The tester negotiated 100 Mb/s full duplex. Its W5500 supports 10/100 Ethernet, so this is the fastest link the tester can negotiate. A gigabit-capable switch can look exactly like this. If I get no link, I check the patch lead and the jack against a known working connection before reporting a disabled port.

**Power.** In this photo the switch reports power offered, PoE enabled and 13.6 W allocated. Net Ghost reads the advertisement from the switch. I still need a suitable power tester to verify voltage or power under load. If a switch sends no power information, I record the result as unknown.

## 2. Give the engineer a port to check

| Switch | AutoTest | Port Stats |
| --- | --- | --- |
| ![Switch screen with identifying values covered](../images/field/switch.jpg) | ![AutoTest flags a 9.5 second DHCP result while gateway and DNS checks respond](../images/field/autotest.jpg) | ![Port statistics show full duplex and zero link flaps](../images/field/stats.jpg) |

I look for the switch name, port ID and advertised VLAN in LLDP or CDP. I compare them with the intended service at the jack. That comparison has helped me catch misconfigured ports. Some switches report a MAC address as the port ID. I pass the ID along exactly as received so the engineer can map it to the right interface.

The yellow warning in this AutoTest is useful. The link came up, DHCP took 9.5 seconds, and the gateway, DNS and internet checks responded. That points me toward address assignment for the next check. This one reading alone can’t explain the delay.

The [traffic counters](../images/field/traffic.jpg) showed 208 frames, with 91% classified as link control. This is a snapshot of what reached this port. It tells me very little about traffic elsewhere on the switch.

### What goes in my ticket

| Field | What I send privately |
| --- | --- |
| Location | Room, jack label, time and device that should work there |
| Switch | Advertised switch name and port ID, plus the source protocol |
| Service | Expected service and VLAN, observed VLAN if available, PoE offer or unknown |
| Tests | Link rate and duplex, link drops, DHCP time, gateway, DNS and internet results |
| Request | Ask the engineer to check the port configuration against the expected service, then retest at the same jack |

## 3. Check Wi-Fi where people use it

| Signal history | Nearby networks |
| --- | --- |
| ![Signal graph with a current reading of −44 dBm and average of −42 dBm](../images/field/signal.jpg) | ![Wi-Fi channel view with network names covered](../images/field/scan.jpg) |

The tester showed **−44 dBm** at the time of the photo. The recent readings ranged from −48 to −35 dBm, with a −42 dBm average. That’s a strong signal at this spot. The separate Wi-Fi scan found nine networks. A channel with several networks is worth a closer look, but the count alone doesn’t tell me how busy the channel is.

On **Signal**, I watch the current reading and the graph, then compare the minimum, average and maximum at the problem spot and a known good spot. I use the same tester in the same orientation and check that it’s still on the same access point. If it roams, I record that separately.

A reading closer to zero is stronger. For example, −55 dBm is stronger than −75 dBm. Net Ghost’s Signal screen labels readings of −55 dBm or better as excellent, −67 to −56 as good, −75 to −68 as fair, and anything below −75 as poor. Those labels are a guide for this tester. A strong reading can still come with a slow connection, so I check latency and loss separately. The ESP32-S3 measures 2.4 GHz Wi-Fi only.

## 4. Open the dashboard on a phone

| Wi-Fi dashboard | Environment |
| --- | --- |
| ![The dashboard shows −44 dBm on channel 1](../images/field/dashboard.jpg) | ![BME688 sensor readings in the dashboard](../images/field/sensor.jpg) |

I use the larger display to check the frequency and channel width. Here the tester reports 2412 MHz and a 20 MHz channel. The BME688 also lets me record temperature and relative humidity near equipment. Its raw gas resistance reading requires separate calibration to infer air quality.

*These photos show my own device. I covered network identifiers before publishing them and kept the setup QR code private.*
