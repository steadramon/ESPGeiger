---
layout: page
title: Getting started
permalink: /install
nav_order: 1
has_children: true
---

# Getting started

Five steps take you from a bare board to a working counter.

1. Choose hardware and build (this page)
2. [Flash and connect](/install/flash)
3. [Wire the counter](/install/wire)
4. [Set the counter](/install/counter)
5. [Pick outputs](/install/outputs)

Linux is the alternative to steps 1 to 4: a Raspberry Pi or any Linux host can run ESPGeiger as a program, see [Linux](/install/linux).

## Choose hardware and build

You need:

* A Geiger counter with a pulse output or a serial output. [Pulse Counters](/hardware/pulse) and [Serial Counters](/hardware/serial) list the ones known to work.
* An ESP8266 or ESP32 board. The recommended boards are the [Wemos D1 Mini](https://s.click.aliexpress.com/e/_DmfPg5L) (ESP8266) and an ESP32 DevKit (classic ESP32). [ESP Hardware](/hardware/esphardware) covers the others.
* Jumper wires, a USB cable, and a PC or Mac with Chrome or Edge for the first flash.

An OLED, a 20x4 LCD or an environment sensor on the I2C pins are optional, see [Display](/output/oled) and [Environment sensors](/hardware/env).

The [ESPGeiger-HW](/hardware/espgeigerhw), [ESPGeiger Log](/hardware/espgeigerlog) and [Cajoe GC-ESP32](/hardware/cajoeiot) kits have their own installer entries, so you do not pick a build for them. The ESPGeiger-HW and the Cajoe GC-ESP32 also skip step 3, the counter is on the board.

### Pick the type and build

Choose **Pulse** unless your counter sends numbers over a serial line (GC10, GC10Next, MightyOhm, another ESPGeiger, or any line with a CPM in it): then choose **Serial**. The Serial build covers them all, and you pick the counter on the Config page after flashing. On an ESP8266, also say whether the board has an OLED. The ESP32 builds include OLED support. The installer picks the file for the chip it finds.

This table is the reference for the build names and for the RX pin, the pin the counter's output goes to in [step 3](/install/wire).

<!-- gen:builds only=esp8266_pulse,esp8266oled_pulse,esp32_pulse,esp32s3_pulse,esp32c3_pulse,esp32s2_pulse,esp8266_serial,esp8266oled_serial,esp32_serial,esp32s3_serial,esp32c3_serial,esp32s2_serial cols=chip,input,env,rx,oled -->

| Chip | Input | Build | RX pin (default) | OLED |
|---|---|---|---|---|
| ESP8266 | Pulse | `esp8266_pulse` | 13 | |
| ESP8266 | Pulse | `esp8266oled_pulse` | 13 | yes |
| ESP32 | Pulse | `esp32_pulse` | 13 | yes |
| ESP32-S3 | Pulse | `esp32s3_pulse` | 13 | yes |
| ESP32-C3 | Pulse | `esp32c3_pulse` | 4 | yes |
| ESP32-S2 | Pulse | `esp32s2_pulse` | 13 | yes |
| ESP8266 | Serial | `esp8266_serial` | 13 | |
| ESP8266 | Serial | `esp8266oled_serial` | 13 | yes |
| ESP32 | Serial | `esp32_serial` | 13 | yes |
| ESP32-S3 | Serial | `esp32s3_serial` | 13 | yes |
| ESP32-C3 | Serial | `esp32c3_serial` | 4 | yes |
| ESP32-S2 | Serial | `esp32s2_serial` | 13 | yes |

<!-- /gen -->

The other builds (receivers, high voltage, audio, test) are in the [build list](/dev/buildtargets).

Next: [Flash and connect](/install/flash).
