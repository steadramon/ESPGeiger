---
layout: page
title: "Counting: PCNT, Filter, Debounce"
permalink: /dev/counting
nav_order: 30
parent: Testing & Development
---

# Counting: PCNT, Filter, Debounce

How the pulse input is counted, with the numbers behind the settings in [Set the counter](/install/counter).

## PCNT

The `ESP32` range of MCUs feature an in-built [hardware pulse counter](https://docs.espressif.com/projects/esp-idf/en/v5.4/esp32/api-reference/peripherals/pcnt.html) (`PCNT`). The ESP32, ESP32-S2 and ESP32-S3 `_pulse` builds carry both counters: **Count with** in the Input tab's advanced settings (`counter.count_mode`) picks Hardware (PCNT, the default) or Interrupt, the same interrupt counter as the ESP8266 builds, and applies after a restart. The PCNT filter and PCNT pull settings show for Hardware, Debounce for Interrupt. The `_no_pcnt` builds are the same firmware defaulting to Interrupt; they are retired in 0.15, and a `_no_pcnt` device flashed with the `_pulse` build keeps counting by interrupt if it ran the 0.14 `_no_pcnt` build first. Straight from 0.13 it starts on Hardware: set **Count with** to Interrupt. The [web installer](/install/flash)'s Pulse option installs the `_pulse` build. The S2 has no `_no_pcnt` build. ESP32-C3 has no PCNT and always uses the interrupt counter.

Hardware is the better choice at high count rates: it has no dead time of its own, while the interrupt counter's debounce (below) drops pulses that come close together.

The PCNT input pin floats by default (None), as an internal pull-up can hold some modules' output high so no pulse gets through (the Cajoe IOT-GM v1.1, for one). Change **PCNT pull** in the Input tab's advanced settings to Pull-up for open-drain outputs, or Pull-down for active-high modules with no idle pull of their own.

## PCNT Filter

The PCNT hardware includes a glitch filter that can ignore pulses shorter than a configurable threshold. This helps filter out electrical noise and interference that could otherwise be counted as false radiation events.

The filter value can be configured from the ESPGeiger web interface under __Config__. The value ranges from 0 to 1023, representing APB clock cycles at 80MHz (each unit = 12.5ns). A value of 0 disables filtering.

| Filter Value | Pulse Duration Filtered | Use Case |
|---|---|---|
| 0 | Disabled | No filtering |
| 200 (default) | < 2.5 us | Filters electrical noise while passing all real geiger pulses |
| 500 | < 6.25 us | More aggressive filtering for noisy environments |
| 1023 | < 12.8 us | Maximum filtering |

Real Geiger-Muller tube pulses are typically 50-200 us in duration, so even the maximum filter value will not affect real readings. The filter only applies when an ESP32 counts with Hardware (PCNT).

Custom builds can change the starting value. See [Build Options](/dev/platformio#esp32-hardware-counter-pcnt).

## Interrupt Debounce

On builds that use software interrupt counting instead of PCNT (all ESP8266 and ESP32-C3 pulse builds, and ESP32, S2 and S3 builds set to **Count with** Interrupt), a debounce window rejects any edge that arrives within a configurable number of microseconds of the previously accepted pulse. This serves the same purpose as the PCNT filter - suppressing electrical noise and contact bounce without affecting real tube pulses.

The debounce value can be configured from the ESPGeiger web interface under __Config__. The value is in microseconds, with a range of 0 to 10000. A value of 0 disables the debounce.

| Debounce Value | Pulses Rejected | Use Case |
|---|---|---|
| 0 | Disabled | No debounce |
| 200 (default) | < 200 us apart | Suppresses typical switching noise, passes all real pulses |
| 1000 | < 1ms apart | More aggressive for noisier setups |

Real Geiger-Muller tube dead time is around 50-200 us, so the default sits just below the tube's own recovery time and passes real events at normal rates. At high rates it adds a dead time of its own (at 400 counts a second the 200 us default drops about 7%); the [dead time](/configuration/counter#tube-dead-time) correction uses the debounce when it is the longer of the two, so the reading allows for it. The debounce only applies to the software interrupt path; counting with PCNT uses the PCNT Filter above instead.

Custom builds can change the default. See [Build Options](/dev/platformio#geiger-counter-input).

## Interrupt Saturation Guard

On interrupt-counting builds, an input flooded with far more edges than any tube can produce is paused, for <!-- gen:const ISR_STORM_COOLDOWN_S s -->5 seconds<!-- /gen --> at first and up to <!-- gen:const ISR_STORM_MAX_S s -->5 minutes<!-- /gen --> while it goes on. The rest of the device keeps running. The log shows `ISR storm`. See [Troubleshooting](/troubleshooting#log-shows-isr-storm) for causes.
