---
layout: page
title: Set the counter
permalink: /install/counter
nav_order: 3
parent: Getting started
---

# Set the counter

Step 4 of [Getting started](/install). On the device's web page, open **Config** and the **Input** tab.

## Dose ratio and tube

**Dose ratio** (`counter.ratio`) turns CPM into uSv/h and depends on the tube. The default, <!-- gen:const GEIGER_RATIO -->151.0<!-- /gen -->, is for the M4011 tube on most cheap kits. For another tube, enter its ratio: the [tube table](/hardware/pulse#tube-setting) has starting figures. **Tube** and **Geiger model** only name the tube and the counter, the same page says more.

## Serial counters

Set **Serial type** to your counter: GC10, GC10Next, MightyOhm, ESPGeiger or Template. Each type has its own baud rate, see [Serial Counters](/hardware/serial).

## How pulses are counted

A pulse build counts in one of two ways:

* ESP8266 and ESP32-C3 count by interrupt, in software. A debounce drops any pulse that comes within **Debounce** of the one before it. The default is <!-- gen:const counter.debounce -->200<!-- /gen --> us.
* ESP32 and ESP32-S3 count with the chip's PCNT hardware counter. Its glitch filter ignores pulses shorter than **PCNT filter** steps of 12.5 ns. The default is <!-- gen:const counter.pcnt_filter -->200<!-- /gen -->, which is 2.5 us.

Debounce, PCNT filter, **Tube dead time** and **CPM mode** are all under **Advanced** on the Input tab, as is **Count with**. On ESP32 and ESP32-S3 only one of PCNT filter and Debounce shows, the one that matches Count with.

Leave them as they are to start. If the counts look low or noisy with Count with set to Hardware, set it to Interrupt and restart. With interrupt counting, a background CPM that is suspiciously high and falls sharply with shielding means the debounce may be too low. A count that flattens out at a too-low value near a strong source means it may be too high. [Counter](/configuration/counter) has the debounce and dead time in full, and [Counting](/dev/counting) the numbers behind the filter.

## Dead time and CPM mode

Tube dead time corrects the rate at high counts. Set it from the tube's datasheet. The default is <!-- gen:const GEIGER_DEAD_TIME_US -->100<!-- /gen --> us.

CPM mode picks how the displayed CPM is worked out. Leave it on Bucket to start, see [CPM Mode](/configuration/cpm-mode).

## When settings apply

The pin, the serial type and Count with apply after a restart. PCNT filter and Debounce apply at once.

Next: [Pick outputs](/install/outputs).
