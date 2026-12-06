---
layout: page
title: Pick outputs
permalink: /install/outputs
nav_order: 4
parent: Getting started
---

# Pick outputs

Step 5 of [Getting started](/install). The readings show on the device's own [web page](/output/webportal) straight away, and the last 24 hours on its [History](/output/history) page. Everything else is optional.

To feed Home Assistant or your own broker, set up [MQTT](/output/mqtt). Home Assistant discovery is on by default, see [Home Assistant](/output/ha). To show the readings on the device, see [OLED and LCD](/output/oled).

To share them on a public map, [ESPGeiger Stations](/output/webapi) is on by default and posts CPM readings. Turn it off, or down to a heartbeat, on its page. [Radmon.org](/output/radmon), [GMCMAP](/output/gmc) and [ThingSpeak](/output/thingspeak) are off until you enter your account in **Config**. Test builds never upload.

[Pause Posts](/output/pause) stops the uploads for a set time, for example while you swap a tube. It covers Stations, Radmon, GMCMAP, the webhook, ThingSpeak and uRADMonitor, not MQTT.

The [Outputs](/output) menu has the rest: JSON, Prometheus, webhook, UDP / OSC, serial, NeoPixel, SD card, Pulse Out, Alert Out and Audio Tick (the `xh_s3e_*` and `esp32s3_audio_*` builds only).

When this works, [Configuration](/configuration) lists every setting and [Troubleshooting](/troubleshooting) covers the common faults.
