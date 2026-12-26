---
layout: page
title: ESPGeiger-HW32
permalink: /hardware/espgeigerhw32
parent: Hardware
nav_order: 4
nav_exclude: true
---

# ESPGeiger-HW32
{: .no_toc }

<details open markdown="block">
  <summary>
    Table of contents
  </summary>
  {: .text-delta }
- TOC
{:toc}
</details>

---

ESPGeiger-HW32 is the ESP32-C3 version of [ESPGeiger-HW](/hardware/espgeigerhw): a WiFi connected Geiger counter with an on-board HV supply, OLED and buzzer, running ESPGeiger.

Firmware: the `espgeigerhw32` build from the release.

## What's on the board

All pins are fixed by the board, so the Config page doesn't offer them.

| Part | GPIO |
|---|---|
| Tube pulse input | 6 |
| HV PWM | 7 |
| HV feedback (ADC) | 4 |
| OLED SDA / SCL | 1 / 3 |
| Push button | 0 |
| Status LED (also flashes on each count) | 10 |
| Buzzer | 5 |
| microSD CS / SCK / MOSI / MISO | 2 / 20 / 21 / 8 |

Differences from ESPGeiger-HW:

- ESP32-C3, so counting uses the pin interrupt (the C3 has no PCNT).
- HV has its own limits: on-time capped at 46 us, target up to 450 V, over-voltage cut-off at 520 V and a feedback fault check. It ramps up over 4 seconds at boot. If the trim reaches its limit and the HV is still under the target, the `/hv` page says so. The trim is off until you set a target (default `0`). See [HV Configuration](/configuration/hv#protection).
- A buzzer for event sounds, see below.
- An OLED that can be an SSD1306 or an SH1106: set **Display type** on the Config page.
- A microSD socket for logging. Insert the card before power-up: a missing card is looked for once at boot. A card that fails later is remounted by itself. The SD pins share the header's RX/TX, so the header UART isn't used.
- No [Pulse Out](/output/pulseout) or [Alert Out](/output/alertout).

## If it won't start

A bad update normally goes back to the old firmware by itself. If the board still won't start, put ESPGeiger back over USB:

1. Plug the USB-C port into a computer and open [install.espgeiger.com](https://install.espgeiger.com) in Chrome or Edge.
2. Pick **ESPGeiger-HW32** and click Install.
3. Leave **Erase device** unticked, so the settings and WiFi are kept.

Tick **Erase device** only if that doesn't help. It wipes everything, the HV settings too, so take an [export](/configuration#config-import--export) first if its web page still opens.

## Board revision

The firmware tells the Proto and v1 boards apart at boot from a pull-up on the button pin that only v1 has. The `/info` page shows **Board: HW32 Proto** or **HW32 v1**. If it can't tell, it says Proto.

The revision only changes how the buzzer is driven. The Proto drives it at 25 % duty and cuts any tone after 2 seconds, then rests it for 2 seconds. v1 drives it at 50 % with no limit.

## Buzzer and sounds

The buzzer plays a short sound on these events:

| Event | Key | Built-in sound |
|---|---|---|
| Boot | `sound.startup` | A short tune |
| [Setup portal](/install/setup) opens, no WiFi saved yet | `sound.setup` | Three short beeps |
| WiFi connected | `sound.wifi` | Ding |
| CPM reaches the alert level (`counter.alert`) | `sound.alert` | Two-tone alarm, again every `sound.repeat` seconds while it lasts |
| CPM back under the alert level | `sound.alert_end` | Two notes |
| [HV feedback fault](/configuration/hv#protection) | `sound.hvfault` | Two low beeps |
| SD card error (builds with an SD card only) | `sound.sd_error` | Two low beeps |
| Firmware update starts | `sound.ota` | Rising notes |
| Firmware update fails | `sound.ota_fail` | Two low beeps |
| Button press | `sound.button` | Short tick |
| Each count | `sound.click` | A short low pip |

While the alert lasts the status LED flashes three times each second.

A short button press snoozes the alarm: it and the LED flashes stop and stay quiet until CPM falls back under the warning level, with no all-clear notes. The alert still shows on the status page, `/json` and MQTT.

Volume, clicks, chimes and the alarm are on the Config page (Output, **Sound**). Alarms and the HV fault always play at full volume.

The sounds are hidden: set them over [serial](/output/serial) or the Status-page command box. Leave one empty for the built-in sound, set it to `off` to silence it, or give your own. `play` plays one by name, or any tune, to try it:

```
set sound.wifi 2700:100,p50,2700:100
play wifi
play 1500:2
```

A sound is a list of steps, comma separated:

- `2700:100` a tone, Hz:ms. `@25` after it sets the duty in %.
- `1500>3000:200` a sweep from 1500 to 3000 Hz over 200 ms.
- `p50` (or `0:50`) a 50 ms rest.
- `c` or `c2` a click, the number is ms (up to 10).
- `t` or `t4` a short burst at the buzzer's own pitch, the number is cycles (2-5).
- `x3(...)` plays the bit in brackets 3 times.

RTTTL ringtones work too, for example `tune:d=4,o=5,b=100:c,e,g`. A sound is up to 64 steps and 15 seconds, and about 235 characters typed with `set` (a console line is 255). If one doesn't parse, the console says where and the built-in sound plays instead, so a typo can't silence an alarm.

Your own sounds stay on the device: a settings export leaves them out, and an import keeps the ones already there.

<!-- gen:prefs sound hidden -->

| Setting | Key | Type | Default | Description |
|---|---|---|---|---|
| Volume (%) | `sound.volume` | Int 0-100 | `100` | Tones only. Alarms and HV faults always play full, 0 = only those |
| Click per count | `sound.clicks` | Boolean | `1` on | |
| Chimes | `sound.chimes` | Boolean | `1` on | Startup, WiFi and button sounds |
| Alarm sound | `sound.alarm` | Boolean | `1` on | Off, the LED, pages and MQTT still alert |
| Alert repeat (s) | `sound.repeat` | Int 0-3600 | `60` | Play the alert again while it lasts, 0 = once |
| `startup` | `sound.startup` | String (255) | (empty) | Hidden, the boot sound. |
| `setup` | `sound.setup` | String (255) | (empty) | Hidden, the setup portal sound. |
| `wifi` | `sound.wifi` | String (255) | (empty) | Hidden, the WiFi connected sound. |
| `alert` | `sound.alert` | String (255) | (empty) | Hidden, the alert sound. |
| `alert_end` | `sound.alert_end` | String (255) | (empty) | Hidden, the alert over sound. |
| `hvfault` | `sound.hvfault` | String (255) | (empty) | Hidden, the HV feedback fault sound. |
| `sd_error` | `sound.sd_error` | String (255) | (empty) | Hidden, the SD card error sound. |
| `ota` | `sound.ota` | String (255) | (empty) | Hidden, the update start sound. |
| `ota_fail` | `sound.ota_fail` | String (255) | (empty) | Hidden, the update failed sound. |
| `button` | `sound.button` | String (255) | (empty) | Hidden, the button press sound. |
| `click` | `sound.click` | String (255) | (empty) | Hidden, the count click sound. |

<!-- /gen -->

If the buzzer pin is found stuck high, the buzzer is switched off until restart and the console says so.
