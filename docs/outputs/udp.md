---
layout: page
title: UDP / OSC
permalink: /output/udp
parent: Outputs
nav_order: 13
---

# Local Broadcast (UDP/OSC)

ESPGeiger can broadcast click events and periodic stats to a UDP multicast group using the [Open Sound Control (OSC) 1.0](https://opensoundcontrol.stanford.edu/spec-1_0.html) wire format. Any OSC-aware tool on the same LAN (Pure Data, TouchDesigner, python-osc, Max/MSP, Node-RED) can subscribe and react to live radiation events without polling MQTT or HTTP.

A matching receiver firmware variant (`UDP-Receiver`) lets a tubeless ESP device mirror another ESPGeiger over the air. Display, MQTT, WebAPI, OLED and blip-LED all work as if a real tube were attached.

- Multicast group: <!-- gen:const UDPBLIP_DEFAULT_GROUP code -->`239.255.86.86`<!-- /gen --> (configurable)
- UDP port: <!-- gen:const UDPBLIP_DEFAULT_PORT code -->`57340`<!-- /gen --> (configurable)
- Service announced via mDNS as `_osc._udp`

## Quick Start

You need two devices on the same WiFi: one ESPGeiger with a tube (the **producer**) and one with a `*_udp` build (the **receiver**).

**On the producer:**
1. Note its 6-hex chipid, visible on the home page or `/info`.
2. Go to **Config > Local Broadcast**, set Mode to `2` (Telemetry + per-click), Save.

**On the receiver:**
1. Flash an `esp8266_udp` / `esp8266oled_udp` / `esp32_udp` / `esp32c3_udp` / `esp32s2_udp` / `esp32s3_udp` build via the [Web Installer](https://install.espgeiger.com).
2. Join your WiFi via the captive portal, same network as the producer.
3. Open the device's web UI and go to **Config > Input**.
4. (Optional) Set **Source chip ID** (`counter.udprx_chipid`) to the producer's 6-hex ID. Leave blank to auto-latch onto the first producer heard.
5. Set **Dose ratio** under Counter to the producer's: the receiver works out the dose itself.
6. Save.

Within a few seconds the receiver's OLED page 2 shows `RX <chipid>` and a loss percentage, the console says `UdpRx: Locked to <chipid>`, and `loss` appears in `/json`. The CPM should track the producer's.

### Not working?

- **Same WiFi network and subnet.** Multicast does not cross routers or guest networks; both devices need to be on the same AP / SSID.
- **Producer in Mode 2.** Mode 1 only sends stats every 30 s and produces no clicks.
- **Receiver actually flashed as `*_udp`.** Check `/info` on the receiver shows a UDP build target.
- **Loss percentage high or clicks missing (ESP32 receivers).** With RX sleep set to Light or Modem, a receiver can miss multicast packets on some access points. CPM still tracks, since each packet carries the running total, but clicks are lost. Set it to None (`counter.udprx_rxmode` `2`), or set the producer's group to the receiver's IP address: unicast isn't affected.
- **Wrong producer locked.** In auto-mode the receiver latches onto the first producer heard. Set the chipid explicitly if you have multiple.

## Output Modes (Producer)

Configured on the **Config > Local Broadcast** page.

| Mode | Behaviour |
|---|---|
| `0` (off) | No packets sent. Default. |
| `1` (telemetry only) | `/rad`, `/hv`, `/sys` periodic bursts. No per-click traffic. |
| `2` (telemetry + blips) | Periodic telemetry plus one `/click` per radiation event. |

## Source Modes (Receiver)

Configured on the **Config > Input** page (**Source mode**, `counter.udprx_mode`).

| Mode | Behaviour |
|---|---|
| `0` (specific) | Accept clicks from a specific producer. With `udprx_chipid` blank, auto-latch onto the first producer heard and lock to it. |
| `1` (sum) | Aggregate clicks from every producer heard. Up to <!-- gen:const UDPRX_PRODUCER_SLOTS -->8<!-- /gen --> tracked. |

## Builds and messages

The receiver builds are in the [build list](/dev/buildtargets#udp-receiver). The messages, a receive example and the mDNS record are in [UDP / OSC messages](/dev/udp-protocol).

## Reliability and tuning

- **Loss handling**: every `/click` carries a running counter so the receiver detects loss as a sequence gap and gap-fills automatically. Loss % over the last 10 to 15 minutes is on the OLED and in `/json` as `loss`; it is hidden while nothing has come in for that long.
- **Send throttle**: high-CPS producers cap `/click` emit rate at <!-- gen:const 1000/UDPBLIP_CLICK_MIN_INTERVAL_MS -->20<!-- /gen --> pps. Counter accuracy is preserved because each packet carries the producer's running total.
- **RX sleep mode** (`counter.udprx_rxmode`): `2` keeps the radio always on and is the ESP32 default: in modem sleep it misses most multicast on some access points. `1` (modem sleep) is the ESP8266 default. `0` saves more power. Unicast isn't affected.

## Build Flags

Custom builds can change the defaults (group, port, intervals, throttle). See [Build Options](/dev/platformio#udp--osc-output).
