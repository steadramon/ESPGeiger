---
layout: page
title: Wire the counter
permalink: /install/wire
nav_order: 2
parent: Getting started
---

# Wire the counter

Step 3 of [Getting started](/install). Two wires: the signal and the ground. The ESPGeiger-HW and the Cajoe GC-ESP32 have the counter and the ESP on one board: skip this step.

| Counter wire | Goes to |
|---|---|
| Pulse output (a serial counter's TX) | The RX pin of the board |
| GND | GND |

Switch the power off before you wire. Check the counter's hardware page for how it is powered. An ESPGeiger Log, for example, can be powered from a CAJOE counter.

The RX pin default for each build is in the table in [step 1](/install#pick-the-type-and-build). On a Wemos D1 Mini, GPIO13 is `D7`. On C3-MINI-1 modules GPIO 11 to 17 are tied to the flash and cannot be used. Kits with a fixed pin say so on their pages. On other boards, change the pin under **Config > Input > RX pin** and restart.

The RX pin takes 3.3 V at most. If your counter's pulse output is 5 V, put a level shifter or a two-resistor voltage divider between it and the pin.

<img src="/img/D1mini-basicwiring.png" title="D1 mini basic wiring">

<img src="/img/cajoe-wemosd1.jpg" width="50%" title="CAJOE counter on a D1 mini">

Wiring for each counter is on the [Pulse Counters](/hardware/pulse), [Serial Counters](/hardware/serial) and kit pages under [Hardware](/hardware).

## Check it works

On ESP8266 and classic ESP32 boards the board's LED flashes on each count (**Blip LED**, on by default). ESP32-C3, S2 and S3 boards have no LED pin set: set **Status LED pin** under Config > System (advanced), then restart.

The counts also show on the Status page of the device.

Next: [Set the counter](/install/counter).
