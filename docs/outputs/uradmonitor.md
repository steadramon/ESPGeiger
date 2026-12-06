---
layout: page
title: uRADMonitor
permalink: /output/uradmonitor
parent: Outputs
nav_order: 10
---

# uRADMonitor Output

The [ESPGeiger-HW](/hardware/espgeigerhw) build can send its readings to [uRADMonitor](https://www.uradmonitor.com/), a network of community radiation monitors. No other build has it.

## Setup

1. Register on uradmonitor.com and note your **User ID** and **User key** on the dashboard.
2. On the [Config page](/configuration), open the **Upload** tab, tick **Enable** under **uRADMonitor** and enter the User ID and User key.
3. Leave **Device ID** empty. The first upload gets an ID from uRADMonitor and the device keeps it, and the log says `uRADMonitor: Device ID <id>`. To use an ID you already have, enter its 8 hex digits.

The device sends every 60 seconds by default (**Interval**, 60 to 1800 s). Up to 90 s it sends the 1-minute CPM, up to 450 s the 5-minute average, above that the 15-minute average. With a sensor fitted it adds temperature, pressure and humidity, and the HV volts on an HV build. Nothing is sent until the clock is set.

The request goes to `data.uradmonitor.com` over plain HTTP, with the User key in a header, so use a key you don't use anywhere else. The Device ID stays out of a config export.

The tube setting is not sent. The ids uRADMonitor uses for each tube are on the [pulse counters](/hardware/pulse#uradmonitor-tube-ids) page.
