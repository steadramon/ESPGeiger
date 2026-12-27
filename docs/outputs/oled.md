---
layout: page
title: OLED and LCD
permalink: /output/oled
parent: Outputs
nav_order: 15
---

# OLED and LCD Display Output

![Img](../img/OLEDExample.png)

# Display type

OLED builds drive 128x64 panels (SSD1306, SH1106 1.3in, SSD1309), 128x32 SSD1306 panels and, on ESP32 builds, 72x40 "Tiny" panels. Pick yours with **Display type** (`display.type`, `9` for 128x32, `10` for the [LCD 2004](#lcd-2004)) on the [Config page](/configuration#display-settings-oled-builds) and restart. The list shows only the types the build has; a build with one type has no setting.

# LCD 2004

A 20x4 character LCD (HD44780) on a PCF8574 I2C backpack. Builds with free I2C pins have it: pick **LCD 2004** as the Display type, set the pins as under Pin configuration, and restart.

The backpack is looked for once, at boot, at address `0x27` and then `0x3F`, and is expected to be wired the usual way: RS, RW, EN and the backlight on P0 to P3, the data lines on P4 to P7. If the log says `LCD: No display at 0x27/0x3F`, check the address jumpers and restart.

The screen shows CPM, uSv/h, a bar and, on the last row, the temperature, humidity and pressure of a sensor, or the 5 and 15 minute means without one. The bar is full at twice the 15 minute average, or at 20 CPM if that is more, and at the alert level. A `!` after the CPM means the warning level is reached, a `#` the alert level. The time of day is top right once the clock is set. The setup portal and safe mode have their own text. On builds with an SD card or HV, a fault line (*SD card error* or *HV fault*) takes the last row until the fault ends or a tap clears it, see [Display behaviour](#display-behaviour).

The backlight is on or off, so **Brightness** `0` is off and any other value is on. The On/Off time and Idle time switch it off too. There is only the one screen. A tap wakes it, or clears a fault line.

Most backpacks pull SDA and SCL up to their 5 V supply. On a 3.3 V board move the pull-ups to 3.3 V first. Blank squares with the backlight on mean the contrast pot on the back needs turning.

# Display behaviour

Three settings in the **Display** section of the [Config page](/configuration#display-settings-oled-builds) control when the OLED is on:

- **Idle time (s)** *(push-button builds only)* - seconds of inactivity before the display turns off after a tap. `0` falls back to the On/Off time schedule below.
- **On time / Off time** - daily schedule; outside the window the display is off. Leave both blank for "always on". Window crosses midnight if `from > to` (e.g. `22:00`-`07:00`).
- **Brightness** - 0-100 %.

On page 1 a warning sign left of the CPM shows the warning level is reached; at the alert level the sign sits in a white box.

On builds **without** a push button, only the schedule applies. A tap from the [`/screen`](#browser-screen-viewer) page changes the page, and the OLED goes back to page 1 after 30 seconds.

On builds **with** a push button, the resolution order is:

1. Long-press override active: display always on.
2. Otherwise, if Idle time > 0: on for Idle time seconds after each tap.
3. Otherwise (Idle time = 0): follow the On/Off time schedule, with a 30-second wake window after any tap so you can check readings during off-hours.

On OLED and LCD builds with an SD card or HV, a fault puts one line on the screen: *SD card error* (the card failed or is full, not a card missing at boot) or *HV fault*. It goes when the fault does (the card mounts again, the HV limit trip is cleared by saving the settings) or at a tap, and that tap only clears it. No push button is needed. The fault wakes the display, but not in the off hours of the On/Off schedule: it shows at the next wake. LED displays (MAX7219, TM1637) show no fault line.

While the setup network is up and locked, the OLED shows its [setup code](/install/setup#setup-code) instead of the readings. A tap hides it. The LCD 2004 does not show it.

# Push-button operations

## Single press

Cycles through the information pages. If the display is off, the first tap turns it on and shows page 1.

A press clears a fault line first, see [Display behaviour](#display-behaviour).

## Long press

Toggles the always-on override. Long-press once to keep the display on; long-press again to return to the Idle time and schedule.

The screen shows **Screen always on** or **Screen auto off** for a moment. The status LED gives one long pulse for always on, two short blinks for auto off.

# Pin configuration

Set **SDA pin** and **SCL pin** in the **I2C Bus** section of the Config page (System tab), then restart. Not shown on kits with fixed pins.

# Browser screen viewer

Open **`/screen`** to see a live copy of the display in your browser, with a button for virtual taps. It works with no display attached, so a headless build still shows what the panel would. The page draws the LCD 2004 from its text, and **Tint** is its backlight colour.

| Path | Returns | Use |
|---|---|---|
| `/screen` | HTML viewer page | Interactive view in the browser |
| `/screen.bin` | 4 byte header (width, height, 16-bit little-endian) then the framebuffer | Scripting (column-packed pages, 1 bit per pixel). The LCD 2004 sends width 80, height 0, then its 80 characters, 4 rows of 20 |
| `/screen.bmp` | Monochrome BMP image | One-shot screenshot, not for the LCD 2004 |
| `/screen/tap` | `ok` | Virtual short press of the user button (push-button builds), snoozes an alarm as the button does |
