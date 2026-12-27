---
layout: page
title: Cajoe GC-ESP32
permalink: /hardware/cajoeiot
parent: Hardware
nav_order: 8
---
<style>
#espghwimg {
  max-height: 300px;
}
.espghwimg {
  max-height: 300px;
}
</style>

# Cajoe GC-ESP32 - IoT Geiger Counter

---

<img id="espghwimg" src="img/cajoeiot.png" alt="Cajoe GC-ESP32 - IoT Geiger Counter">

ESPGeiger is compatible with the Cajoe GC-ESP32 (IOT-GM), providing a custom firmware - extending the existing functionality with all of the additional features of ESPGeiger.

The Cajoe GC-ESP32 has a inbuilt ESP32 to which ESPGeiger can be installed. The ESP32 does not have a function in the running of the Cajoe geiger counter, this is very similar to a classic Cajoe counter, with the main counter circuit being independent from the ESP32.

## Disclaimer

{: .highlight }

>Please ensure you take a back up of the original firmware from the Cajoe GC-ESP32 in case you want to restore the original firmware.

## Install

- Follow the instructions for [installing ESPGeiger](/install/flash) using the web installer at [https://install.espgeiger.com](https://install.espgeiger.com)

The `esp32_cajoe_iotgm` build counts on GPIO 26, fixed, with the ESP32's PCNT counter. Leave **PCNT pull** on None (the default): a pull-up can hold the IOT-GM v1.1's output high so no pulse counts. See [PCNT](/dev/counting#pcnt).

The OLED on the board is an SSD1306 on SDA = GPIO 5, SCL = GPIO 4. From 0.15.1 those are the build's defaults. If the screen stays blank, set the two pins in the **I2C Bus** section of the Config page.

From 0.15.1 this build drives only that screen. To add an LED display or an LCD 2004, use the `esp32_pulse` build and set the counter pin to 26.

## User Images

### CAJOE GC-ESP32
<img class="espghwimg" src="img/cajoeiot-shyrwall.jpg" alt="Cajoe GC-ESP32">
<br/><sup>Image credit: [shyrwall](https://github.com/shyrwall)</sup>
