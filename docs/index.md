---
layout: page
title: Home
seo:
  title: "ESPGeiger: Documentation"
permalink: /
nav_order: 0
---

# ESPGeiger

ESPGeiger is open-source firmware for ESP8266 and ESP32 boards. It also builds as a program for a Raspberry Pi or any Linux host, see [Linux](/install/linux).

It reads a Geiger counter that gives out pulses or a serial line. It shows the count rate in CPM and uSv/h on its own web page, with 1, 5 and 15 minute averages and 24 hours of history.

It can send the readings to MQTT and Home Assistant, to public maps such as Radmon.org, GMCMAP and ESPGeiger Stations, to ThingSpeak, to a webhook of your own and to an SD card. It can show them on an OLED, an LCD or a NeoPixel.

New here? [Getting started](/install) takes you from choosing a board to a working counter in five steps. After that:

* [Hardware](/hardware): supported boards, counters and kits
* [Configuration](/configuration): every setting
* [Outputs](/output): where the readings go
* [Troubleshooting](/troubleshooting)
* [Testing & Development](/dev): building from source, test builds, protocols

## Disclaimer

{: .highlight }
> The creators of ESPGeiger make no claims about the suitability of the firmware or hardware for measuring radiation in any serious or life threatening situation. ESPGeiger is created as an educational resource for hobbyists and makers alike.
> 
**Safety First:**
> Always avoid the high voltage elements on any Geiger Counter, many of which have exposed circuitry.
>
> Please use extreme caution and safe practice when handling and storing known radioactive sources.
>
> Stay safe!
