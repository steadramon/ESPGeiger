---
layout: page
title: ESP Hardware
permalink: /hardware/esphardware
parent: Hardware
nav_order: 1
---

# ESPGeiger Compatible Hardware

ESPGeiger is written to be compatible with both the ESP8266 and ESP32 range of MCUs.

## ESP8266

The [Wemos D1 Mini](https://s.click.aliexpress.com/e/_DmfPg5L) (4MB) is the recommended ESP8266 MCU for ESPGeiger.

The ESP8266 ESPGeiger build is the base firmware for the official ESPGeiger-based hardware __ESPGeiger-HW__ and __ESPGeiger Log__.

## ESP32

### Classic

The **[ESP32 DevKit / WROOM-32](https://s.click.aliexpress.com/e/_c4MWYcBT)** (classic ESP32) is the recommended ESP32 target. Any 4 MB board built on the original ESP32 (Tensilica dual-core, IDF target `esp32`) should work with the `esp32_*` builds. ESP32 / ESP32-S3 / ESP32-C3 / ESP32-S2 builds bundle SSD1306 OLED support and auto-detect the panel at boot, so the same env works whether or not a display is fitted.

### ESP-S3

For ESP32-S3, the **[ESP32-S3-WROOM-1 N16R8](https://s.click.aliexpress.com/e/_c40rZstr)** dev board (44-pin Type-C, 16 MB flash, 8 MB PSRAM, onboard NeoPixel on GPIO 48) is a target for the `esp32s3_*` builds.

### ESP-S2

S2 boards with native USB and 4 MB flash, like the **[Lolin S2 Mini](https://s.click.aliexpress.com/e/_c388T7W1)** (Wemos D1 Mini footprint) and **S2 Pico**, take the `esp32s2_*` builds. The first flash needs the board in download mode by hand: hold **0**, tap **RST**, let go of **0**, then press **RST** once the flash is done. After that, updates go over the web as on any other board, as long as the S2 has PSRAM (both of these have 2 MB). Without it there isn't enough free memory for a web update, so update over USB.

### ESP-C3

For a small ESPGeiger, the **[Seeed Studio XIAO ESP32-C3](https://s.click.aliexpress.com/e/_c3OtwhXJ)** (21x17.5 mm, USB-C, BLE 5.0, external u.FL antenna) takes the `esp32c3_*` builds. With power and a tube or a UDP feed it is a working monitor that fits in most enclosures.
<br>
<img src="img/xiao-esp32c3.png" width="240"/>

Other variants and devboards for the ESP classic, C3, S2 and S3 should all be supported. Most options are selectable runtime for various pins, OLED options, NeoPixel and LED.

### Variant support

| Variant | Status | Notes |
|---|---|---|
| **ESP32 (classic)** | Fully supported | All `esp32_*` build envs. PCNT hardware counter. SSD1306 OLED bundled and auto-detected. |
| **ESP32-S3** | Supported | Generic `esp32s3_pulse / _pulse_no_pcnt / _serial / _udp / _test` envs. As on ESP32 classic, `_pulse` uses the PCNT hardware counter and `_pulse_no_pcnt` uses the interrupt counter. SSD1306 OLED bundled and auto-detected. |
| **ESP32-C3** | Supported | `esp32c3_*` envs (RISC-V, no PCNT - software pulse counter). SSD1306 OLED bundled with default SDA=5 / SCL=6. |
| **ESP32-S2** | Supported | Generic `esp32s2_pulse / _serial / _udp / _test` envs for S2 boards with native USB and 4 MB flash (Lolin S2 Mini, S2 Pico). Console and Improv on the native USB port. `_pulse` counts with PCNT, or the interrupt counter from the Input tab. SSD1306 OLED bundled, SDA=8 / SCL=9. |
| **ESP32-C6 / H2** | Not supported | No build envs. RISC-V cores not tested. |

### Boards with onboard OLED

Several popular ESP32 / ESP8266 boards ship with an SSD1306 OLED soldered to the same PCB. ESP32 family envs bundle OLED support and auto-detect the panel; set SDA / SCL in the **I2C Bus** section (and the Display **Reset pin** if your board wires it) on the Config page after flashing. ESP8266 still uses dedicated `esp8266oled_*` builds.

| Board | MCU | OLED pins (SDA / SCL) | OLED RST | Build | Notes |
|---|---|---|---|---|---|
| **[NodeMCU + 0.96" OLED](https://s.click.aliexpress.com/e/_c3q9xiwZ)** | ESP8266 | 4 / 5 (default) | tied to 3V3 | `esp8266oled_*` | Works out of the box - matches firmware defaults. |
| **Heltec WiFi Kit 32 V2** | ESP32 classic | 4 / 15 | GPIO 16 | `esp32_*` | Set SDA=4 / SCL=15 / RST=16 from Config page after flashing. |
| **Heltec WiFi LoRa 32 V3** | ESP32-S3 | 17 / 18 | GPIO 21 | `esp32s3_*` | Set SDA=17 / SCL=18 / RST=21 from Config page after flashing. |
| **TTGO LoRa32 V1** | ESP32 classic | 4 / 15 | GPIO 16 | `esp32_*` | Same recipe as Heltec V2. |
| **Lolin S2 Pico** | ESP32-S2 | 8 / 9 (default) | GPIO 18 | `esp32s2_*` | 128x32 panel, shows random dots until it is set up. Set Display type to 128x32 and Reset pin to 18 from the Config page, or over USB: `set display.type 9`, `set display.rst 18`, `reboot`. |
| **LilyGo T-Beam** | ESP32 classic | 21 / 22 | none | `esp32_*` | Set SDA=21 / SCL=22 from the Config page after flashing (firmware default is 4 / 5). |
| **[MINI ESP32-S3-N16R8](https://s.click.aliexpress.com/e/_c3dXGAQt)** (sold as "XH-S3E-AI"; small purple board, onboard speaker + mic + button + NeoPixel + OLED header) <br><img src="img/xh-s3e-ai.png" width="240"/> | ESP32-S3 (16 MB flash, 8 MB PSRAM) | 41 / 42 (fixed) | none | `xh_s3e_*` | Dedicated env set; board pins fixed in build flags, counter RX/TX still settable. See [buildtargets](/dev/buildtargets#audio-tick-esp32-s3-only). |

Boards that wire the OLED's reset line to a GPIO (Heltec / TTGO) need that pin pulsed at boot. Set **Config > Display > Reset pin** (advanced) to the GPIO and restart; 255 means none. Custom builds can preset it with `-DOLED_RST=N`.

If your board isn't listed but matches one of these patterns, the same recipe applies - set `OLED_SDA`, `OLED_SCL` and `OLED_RST` (if relevant) in a custom build env.

### Counting

ESP32 boards count with the PCNT hardware counter or by interrupt. The settings and their defaults are in [Set the counter](/install/counter). The numbers behind them are in [Counting: PCNT, filter and debounce](/dev/counting).
