---
layout: page
title: Configuration
permalink: /configuration
has_children: true
nav_order: 3
---

# Configuration

Most settings are available from the ESPGeiger [Web Portal](/output/webportal) - click **Config** on the main page.

Specialised pages with their own UI:

* **Network Config** - Wi-Fi, static IP, time zone and NTP server. See [Time and NTP](/configuration/ntp).
* **HV Config** - high-voltage tuning on ESPGeiger-HW, ESPGeiger-HW32 and the `*_hv` builds. See [HV Configuration](/configuration/hv).

Settings changed on the Config page take effect immediately (or on next submission cycle for output modules). Pin and serial type changes require a restart.

The Config page is split across five tabs: **System**, **Input**, **Output**, **Upload** and **Backup**.

### Pins

Pin settings take `-1` (off) or a GPIO number, but some pins are refused. The save stops and the page shows which setting and why:

* Pins wired to the flash, PSRAM or the USB port, and pins the chip doesn't have.
* Input-only pins (ESP32 GPIO 34-39) for an output.
* Each kit's fixed pins, such as the SD card, button, blip LED, buzzer, I2S audio and HV.
* A pin another pin setting already uses, for example `in use: led.pin`. To swap two pins, set one to `-1` first. A backup import is not checked this way, as it moves several pins at once.

Some pins save with a warning shown after the save:

* Pins the board shares: UART0 TX (GPIO 1) and RX (GPIO 3) on ESP8266 and classic ESP32 (RX only on builds that read serial commands), and the BOOT button pin on dev-board builds with a push button. The serial console or the button and your setting then share the pin, and the boot log says so, for example `PinSafety: pin=3 RX, shared with UART0`.
* Boot strap pins and pins with no internal pull-up, used as an input. A strap pin used as an output saves with no warning, so check what your load does to it at power-on (ESP8266 GPIO 15 must stay low, ESP32 GPIO 12 low on most boards).
* Pins that can't do what the setting needs: no interrupt for a counter input, no PWM, or no open-drain for I2C.

## System Settings

<!-- gen:prefs sys hidden=origin -->

| Setting | Key | Type | Default | Builds | Description |
|---|---|---|---|---|---|
| Friendly name | `sys.name` | String (32) | (empty) | all | Optional human label shown in the web UI title and `/about`. Blank falls back to the hostname (e.g. `ESPGeiger-a1b2c3`). |
| Web password | `sys.web_pass` | String (32) | (empty) | all | Optional HTTP Basic Auth password (user is `admin`), 8 or more characters; a shorter one set before keeps working. Blank disables auth. Sensitive. Restart to apply. |
| Hotspot code | `sys.ap_lock` | Boolean | `1` on | OLED builds | Lock the setup hotspot with a code shown on the screen (see [Setup code](/install/setup#setup-code)). A web password of 8+ chars is used instead. No screen, no code. Changing it does not touch a hotspot that is already up, it applies from the next hotspot start |
| Arduino OTA | `sys.espota` | Boolean | `0` off | all | Firmware uploads from PlatformIO (espota) or the Arduino IDE network port. The Update page works without it. Restart to apply. |
| Origin check | `sys.origin` | Boolean | `1` on | all | Refuse saves sent from other websites, and requests under a name that isn't the device's. |

<!-- /gen -->

**Origin check** refuses a save whose page came from another website, so a page you open elsewhere can't change the device through your browser. curl, Home Assistant and scripts send no origin and aren't affected, nor are the device's own pages. It also refuses a request whose Host is a name other than the device's: an IP address always passes, and so does the host name on its own or followed by names that end in `.local`, `.lan` or `.home`. That stops a page from pointing its own web name at the device (DNS rebinding). Behind a reverse proxy that changes the host name, or reached by any other name, requests come back 403 Forbidden. It has no checkbox: open the device by its IP address and type `set sys.origin 0` in the web console, or on the serial port.

A new web password works for the web pages at once; [espota](/dev/ota-commands#via-espotapy-arduinoota) only reads it at boot, so it takes the new one after a restart. A new friendly name shows in the web UI at once and reaches mDNS (the `fname` record) after a restart.

### Firmware update

The **Firmware update** box on the **System** tab has the automatic install settings: **Install updates automatically** (`fw.auto`), and the hours the install window opens (`fw.start`, default `2`) and closes (`fw.end`, default `5`), in the device's own time. See [Update from the Update page](/install/ota#update-from-the-update-page). Not on the Linux build.

### Location

Its own box on the **System** tab. **Find location** opens a map and fills both.

<!-- gen:prefs loc -->

| Setting | Key | Type | Default | Description |
|---|---|---|---|---|
| Latitude | `loc.lat` | Float -90 to 90 | `0` | Where the device is, for [ESPGeiger Stations](/output/webapi) and [Radmon](/output/radmon). Both 0 = not set, Stations then goes by your IP address. 0.13 kept it on the Stations page, an update moves it here. |
| Longitude | `loc.lon` | Float -180 to 180 | `0` | See Latitude. |

<!-- /gen -->

### Config import / export

On the **Backup** tab, **Export** copies every setting that differs from its default into the text box. The export also holds the passwords and keys of your outputs (MQTT, Radmon, ThingSpeak, uRADMonitor, Webhook) and your GMC account and counter IDs, so keep it private. Settings that belong to this device stay out of it: the web password, static IP settings, the advanced Wi-Fi tunables, `sys.cpu_mhz` and the lifetime totals. Paste a saved export and click **Import** to restore it: every other setting goes back to its default first, then the export is applied and the device restarts. If the flash can't take all of it, nothing changes. WiFi credentials and the device-only settings are kept. An export names the board it came from. Imported on a different board (an ESPGeiger-HW backup on an HW32, say), the HV generator and HV pin settings are skipped and this board's own stay, as the other board's calibration would read the tube voltage wrong; the import page lists them as refused. A setting left at its default isn't in the export, so on another firmware version it takes that version's default. If a stored setting didn't load (this firmware refused it), Export and Import both refuse and name it, so a backup never drops it: set it or reset its group first. In [safe mode](/configuration/safemode) Import still goes through when the backup replaces that group, so the refused value is gone. A device-only group (`net`, the Wi-Fi tunables, the lifetime totals) isn't in a backup, so it doesn't stop one.

### A setting that didn't load

After a firmware update a saved setting can fail the new firmware's checks, for example a webhook URL with a character the URL field no longer takes. That setting runs on its default and the boot log says so, for example `Prefs: webhook.url refused, default kept`. The saved value stays on the device, so going back to the older firmware still finds it; Export and Import are refused until you deal with it.

Until you deal with it, a save that touches that group is refused and says why, for example `Not saved: webhook.url didn't load, set it or reset webhook.` Enter a new value for that setting, or put the whole group back to defaults with `reset webhook` over [serial](/output/serial) or the Status-page command box.

A saved value that never meant anything to this firmware, text in a number setting or a blank option slot, isn't kept: the boot log says, for example, `Prefs: counter.pcnt_pull junk, default kept`, the default runs and the next save of that group writes it over the old value. A number this build doesn't allow, such as a display type it wasn't built with, is refused as above.

## Counter Settings

On the **Input** tab. Some settings only appear on specific builds. Pin, Count with and Serial type changes need a restart to apply; PCNT filter, PCNT pull and Debounce apply live.

<!-- gen:prefs counter skip=udprx_mode,udprx_chipid,udprx_group,udprx_port,udprx_rxmode -->

| Setting | Key | Type | Default | Builds | Description |
|---|---|---|---|---|---|
| Tube | `counter.tube` | `0` Other, `1` SBM-20, `2` SBM-19, `3` SBM-21, `4` STS-5, `5` SI-22G, `6` J305, `7` J321, `8` M4011, `9` LND 712, `10` VacuTec 70 013, `11` RD003 | `0` Other | not test builds | The GM tube, sent to [ESPGeiger Stations](/output/webapi). Changes nothing on the device, the [tube table](/hardware/pulse#tube-setting) has starting figures. |
| Geiger model | `counter.geiger_model` | String (32) | varies by build | not test builds | Your counter's name (e.g. GC10, ESPGeiger-HW), sent to Stations and shown in `/about` as `g_mod`. Defaults to the build's name; blank puts it back. Hidden when `-D GEIGER_MODEL_FIXED` (UDP receivers, or a kit whose name is fixed in firmware). |
| α Alpha | `counter.tube_alpha` | Boolean | `0` off | not test builds | The tube detects alpha radiation. Informational; passed to upstream aggregators. |
| β Beta | `counter.tube_beta` | Boolean | `0` off | not test builds | The tube detects beta radiation. Informational. |
| γ Gamma | `counter.tube_gamma` | Boolean | `0` off | not test builds | The tube detects gamma radiation. Informational. |
| Counts from | `counter.input` | `0` Not chosen, `1` Serial, `2` UDP receiver, `3` GPIO line | `0` Not chosen | the Linux build | Nothing counts or is shared until one is chosen |
| Serial type | `counter.serial_type` | `1` GC10, `2` GC10Next, `3` MightyOhm, `4` ESPGeiger, `5` Template | `1` GC10 | serial builds | Serial counter protocol, see [Serial Counters](/hardware/serial). The Linux build also has `6` GMC, see [GQ GMC Counters](/hardware/serial#gq-gmc-counters). Reboot required. |
| Serial port | `counter.tty` | String (128) | (empty) | serial builds, the Linux build | A name in /dev/serial/by-id. Blank = the --geiger-tty option, else the one port udev links in /dev/espgeiger |
| Baud | `counter.baud` | Int 0-4000000 | `0` | serial builds, the Linux build | 0 = the serial type's own |
| RX pin | `counter.rx_pin` | Int -1 to max GPIO | varies by build | boards without fixed pins | Geiger counter input pin. On the Linux build it is shown as GPIO line when the input is GPIO line: a BCM number on a Pi, -1 = off. `--geiger-gpio LINE` fills it, and chip, edge and pull, on the first start only; after that the settings rule. Reboot required. |
| GPIO chip | `counter.gpio_chip` | String (47) | (empty) | the Linux build, GPIO line input | Blank = a Pi's own (the RP1 chip on a Pi 5, else the BCM one), else the first gpiochip. A number (4), gpiochip4, a /dev path, or part of its label. Needs Linux 5.10 or newer. Reboot required. |
| GPIO edge | `counter.gpio_edge` | `0` Falling, `1` Rising, `2` Both | `0` Falling | the Linux build, GPIO line input | Falling like the chips. Both counts every pulse twice. Reboot required. |
| GPIO pull | `counter.gpio_pull` | `0` As the board has it, `1` Pull-up, `2` Pull-down | `0` As the board has it | the Linux build, GPIO line input | Pull on the line. Reboot required. |
| TX pin | `counter.tx_pin` | Int -1 to max GPIO | varies by build | builds with a TX pin | Transmit pin. Reboot required. |
| Dose ratio | `counter.ratio` | Float 1-100000 | `151.0` | all | CPM to uSv/h conversion factor |
| Warning CPM | `counter.warn` | Int 0-9999 | `50` | all | CPM threshold for warning state |
| Alert CPM | `counter.alert` | Int 0-9999 | `100` | all | CPM threshold for alert state |
| Track lifetime | `counter.life_en` | Boolean | `1` on | all | Persist total clicks + first-boot timestamp + tracked seconds across reboots. Tracked seconds advance only over spans where clicks were persisted, so the lifetime CPM on `/hist` stays accurate across crashes. Toggling off pauses the counter without losing the saved value. View totals and reset from `/hist`. |
| Background (uSv/h) | `counter.bg_usvh` | Float 0-1 | `0.1` | all | Typical background here, 0.01-1. Use 0.1 if unsure. |
| No count warning after (min) | `counter.quiet_min` | Int 5-360 | `30` | all | At least this long with no counts. Slow tubes need more. |
| Count with | `counter.count_mode` | `0` Hardware, `1` Interrupt | varies by build | ESP32 / ESP32-S2 / ESP32-S3 pulse builds | Hardware uses the chip's pulse counter. Interrupt counts in software, with the Debounce filter. Reboot. |
| PCNT filter | `counter.pcnt_filter` | Int 0-1023 | `200` | ESP32 PCNT builds | Glitch filter threshold. `0` disables. See [PCNT Filter](/dev/counting#pcnt-filter). |
| PCNT pull | `counter.pcnt_pull` | `0` None, `1` Pull-up, `2` Pull-down | `0` None, unless the board sets a pull | ESP32 PCNT builds | PCNT input pin pull. None suits modules that drive the line both ways; a pull-up can hold some (the Cajoe IOT-GM v1.1) high so no pulse counts. Pull-up is for open-drain outputs, and keeps an unconnected pin quiet. Pull-down is for active-high modules without their own idle pull. |
| Debounce (us) | `counter.debounce` | Int 0-10000 | `200` | pulse builds (interrupt counting) | Software interrupt debounce in microseconds. Filters electrical noise; 100-300 is typical. |
| Pulse width | `counter.pulse_width_us` | Int 10-2000 | `500` | `test`, `testpulse` | Width of the simulated pulse on the TX pin, in microseconds. |
| CPM window (CPM-only counters) | `counter.cpm_window` | Int 1-60 | `30` | serial builds | Applies to CPM-only counters (GC10, GC10Next, ESPGeiger-serial). Rolling CPM window in seconds; lower values track the counter's display more closely during rate changes, higher values smooth out natural variance. Ignored for MightyOhm, which uses a 60s window since its CPS feed is already exact. Reboot required. See [Serial Counters](/hardware/serial#cpm-window-option). |
| CPM mode | `counter.cpm_mode` | `0` Fast start, `1` Live ring, `2` Fixed 60s, `3` Bucket, `4` Adaptive fast | `3` Bucket | all | How the 1-minute CPM is computed. See [CPM Calculation Mode](/configuration/cpm-mode). |
| Tube dead time (us) | `counter.dead_time_us` | Int 0-1000 | `100` (`0` on test builds) | pulse builds | GM tube dead time in microseconds, used to compensate the rate at high CPS. `0` disables. Set from the tube's datasheet: SBM-20 = 190; the J305 and M4011 datasheets give none (see [Counter](/configuration/counter)). |

<!-- /gen -->

**Count with** is on the ESP32, ESP32-S2 and ESP32-S3 pulse builds. Hardware shows PCNT filter and PCNT pull, Interrupt shows Debounce. See [PCNT](/dev/counting#pcnt).

## Blip LED Settings

<!-- gen:prefs led -->

| Setting | Key | Type | Default | Builds | Description |
|---|---|---|---|---|---|
| Blip LED | `led.blip_led` | Boolean | `1` on | all | Flash the onboard LED on each detected count. Hidden on builds with `-D DISABLE_INTERNAL_BLIP`, unless the board has its own count LED (`GEIGER_BLIPLED`). |
| Mode | `led.mode` | `0` Pulse, `1` Fade | `0` Pulse | all | `Pulse` switches the LED off after the pulse width; `Fade` ramps it down. |
| Pulse width (ms) | `led.pulse_ms` | Int 1-50 | `20` (`2` on ESPGeiger-HW) | all | How long the LED stays lit per count, in milliseconds. |
| Fade rate | `led.fade_shift` | `0` Fast, `1` Medium, `2` Slow | `1` Medium | all | Fade mode only. |
| Blip brightness | `led.blip_bright` | Int 0-100 | `80` (`100` on ESPGeiger-HW) | all | Onboard LED brightness as a percentage (PWM duty). Also applies to network-activity blinks (MQTT/WebAPI/etc.). |
| Quiet from | `led.quiet_from` | Time HH:MM | (empty) | not ESPGeiger-HW | Silence the blip LED + beeper from this time. The alert and HV fault alarms still sound. Leave blank to disable quiet hours. Requires NTP sync; if time isn't known, quiet hours are ignored. |
| Quiet to | `led.quiet_to` | Time HH:MM | (empty) | not ESPGeiger-HW | End of quiet window. Window crosses midnight if `from > to` (e.g. `22:00`-`07:00`). |
| Status LED pin | `led.pin` | Int -1 to max GPIO | varies by build | ESP32 | GPIO of the board's own LED, `-1` = off. Defaults to `2` on ESP32 and `-1` on C3, S2 and S3, which have no plain LED on GPIO 2. ESP8266 is fixed at GPIO 2. A pin another setting already uses stays with that setting and the LED stays off. Restart to apply. |
| Polarity | `led.polarity` | `0` Active high, `1` Active low | varies by build | ESP32 | `Active low` for an LED that lights when its pin is low, such as the C3 SuperMini (GPIO 8) or Lolin32 Lite (GPIO 22). Restart to apply. |

<!-- /gen -->

## UDP Receiver Input (UDP-Receiver builds)

UDP-Receiver builds (`*_udp` targets) listen for [Local Broadcast](/output/udp) traffic from another ESPGeiger and feed the received clicks into the same Counter pipeline as a real tube. These prefs replace the Pulse / Serial input fields above.

<!-- gen:prefs counter only=udprx_mode,udprx_chipid,udprx_group,udprx_port,udprx_rxmode -->

| Setting | Key | Type | Default | Description |
|---|---|---|---|---|
| Source mode | `counter.udprx_mode` | `0` Specific device, `1` Sum all sources | `0` Specific device | `0` = specific producer (auto-latches the first one heard if **Pin chipid** is blank, otherwise locks to the chipid given). `1` = sum mode, totalises clicks from every producer heard (up to 8). |
| Source chip ID | `counter.udprx_chipid` | String (6) | (empty) | 6-hex chip ID of the producer to lock to. Only used in Source Mode `0`. Blank = auto-latch. |
| Group / listen IP | `counter.udprx_group` | String (15) | `239.255.86.86` | 239.x = multicast, else unicast listen. |
| Port | `counter.udprx_port` | Int 1-65535 | `57340` | UDP port. Must match the producer. |
| RX sleep | `counter.udprx_rxmode` | `0` Light (low power), `1` Modem (balanced), `2` None (always on) | varies by build | WiFi sleep while receiving. None on ESP32, Modem on ESP8266. See [Reliability and tuning](/output/udp#reliability-and-tuning). |

<!-- /gen -->

## MQTT Configuration

<!-- gen:prefs mqtt -->

| Setting | Key | Type | Default | Description |
|---|---|---|---|---|
| Server | `mqtt.server` | String (64) | (empty) | MQTT broker address or IP. Leave empty to disable MQTT. |
| Port | `mqtt.port` | Int 1-65535 | `1883` | MQTT broker port |
| User | `mqtt.user` | String (64) | (empty) | MQTT username |
| Password | `mqtt.password` | String (64) | (empty) | MQTT password (sensitive) |
| Root topic | `mqtt.topic` | String (28) | `ESPGeiger-{id}` | Root publish topic. `{id}` is replaced with the chip ID. |
| Interval | `mqtt.interval` | Int 5-3600 | `60` | Publish interval in seconds |
| HA autodiscovery | `mqtt.hass_enabled` | Boolean | `1` on (`0` on test builds) | Publish Home Assistant autodiscovery on connect |
| HA autodiscovery topic | `mqtt.hass_topic` | String (32) | `homeassistant` | HA discovery prefix |

<!-- /gen -->

## Radmon.org Configuration

<!-- gen:prefs radmon -->

| Setting | Key | Type | Default | Description |
|---|---|---|---|---|
| Enable | `radmon.send` | Boolean | `0` off | Upload to radmon.org |
| Username | `radmon.user` | String (32) | (empty) | Radmon.org username |
| Password | `radmon.password` | String (64) | (empty) | Radmon.org password (sensitive) |
| Location | `radmon.loc` | Boolean | `0` off | Sets the station's place on the radmon.org map from the System location, see [Radmon](/output/radmon). |
| Conversion factor | `radmon.factor` | Boolean | `0` off | Sets the station's radmon.org conversion factor to 1 / ratio, see [Radmon](/output/radmon). |
| Warn/alert | `radmon.alerts` | Boolean | `0` off | Sets radmon.org's warning and alert levels to the Warning and Alert CPM and turns its alerts on; both 0 turns them off. |
| Fuzz location | `radmon.loc_fuzz` | Boolean | `1` on | Advanced. Sends the location to about 1 km (2 decimal places and a third fixed per device), off = 3 decimal places, about 100 m. |
| Interval | `radmon.interval` | Int 30-1800 | `60` | Upload interval in seconds |

<!-- /gen -->

## ThingSpeak Configuration

<!-- gen:prefs thingspeak -->

| Setting | Key | Type | Default | Description |
|---|---|---|---|---|
| Enable | `thingspeak.send` | Boolean | `0` off | Upload to ThingSpeak |
| Channel key | `thingspeak.channel_key` | String (16) | (empty) | ThingSpeak channel write API key (sensitive) |

<!-- /gen -->

## GMC Configuration

<!-- gen:prefs gmc -->

| Setting | Key | Type | Default | Description |
|---|---|---|---|---|
| Enable | `gmc.send` | Boolean | `0` off | Upload to gmcmap.com |
| Account ID | `gmc.aid` | String (20) | (empty) | gmcmap.com account ID (numeric) |
| Geiger Counter ID | `gmc.gcid` | String (20) | (empty) | gmcmap.com geiger counter ID (numeric, sensitive) |

<!-- /gen -->

## Webhook Configuration

<!-- gen:prefs webhook -->

| Setting | Key | Type | Default | Description |
|---|---|---|---|---|
| Enable | `webhook.send` | Boolean | `0` off | POST measurements to a webhook |
| URL | `webhook.url` | String (255) | (empty) | Webhook endpoint (http only) |
| Key | `webhook.key` | String (255) | (empty) | Optional shared secret sent as "key" in payload (sensitive) |
| Interval | `webhook.interval` | Int 10-3600 | `60` | POST interval in seconds |

<!-- /gen -->

## uRADMonitor Configuration

On the **Upload** tab. Not on the test builds or the Linux gateway. See [uRADMonitor](/output/uradmonitor).

| Setting | Key | Type | Default | Description |
|---|---|---|---|---|
| Enable | `uradmon.send` | Boolean | `0` off | Upload to uRADMonitor |
| User ID | `uradmon.user_id` | String (16) | (empty) | From the uRADMonitor dashboard |
| User key | `uradmon.user_hash` | String (64) | (empty) | From the uRADMonitor dashboard (sensitive) |
| Device ID | `uradmon.device_id` | 8 hex digits | (empty) | Empty gets one from uRADMonitor. Not in an export |
| Interval | `uradmon.interval` | Int 60-1800 | `60` | Send interval in seconds |

## SD Card Settings (SD-enabled builds)

<!-- gen:prefs sdcard -->

| Setting | Key | Type | Default | Description |
|---|---|---|---|---|
| Sync interval (min) | `sdcard.sync_min` | Int 1-5 | `1` | Minutes between syncs to the card. `1` syncs on every write (safest). Higher values reduce SD wear at the cost of up to `N - 1` minutes of data loss on a power cut. File is always flushed at day rollover and before cleanup. See [SD Output](/output/sdcard). |

<!-- /gen -->

## I2C Bus

One bus for the OLED, the [environment sensor](/configuration/env) and an [RTC chip](/configuration/ntp#without-ntp).

<!-- gen:prefs i2c -->

| Setting | Key | Type | Default | Description |
|---|---|---|---|---|
| SDA pin | `i2c.sda` | Int 0-max GPIO | varies by build | Restart to apply |
| SCL pin | `i2c.scl` | Int 0-max GPIO | varies by build | Restart to apply |

<!-- /gen -->

## Display Settings (OLED builds)

<!-- gen:prefs display -->

| Setting | Key | Type | Default | Builds | Description |
|---|---|---|---|---|---|
| Display type | `display.type` | `0` SSD1306, `1` SH1106 (1.3in), `2` SSD1309, `3` Tiny SSD1306, `4` Tiny SH1106, `5` 7-Seg (MAX7219), `6` Round (Mottram MAX7219), `7` Matrix (MAX7219), `8` 7-Seg (TM1637), `9` 128x32, `10` LCD 2004 | `0` SSD1306 | builds with more than one display type | OLED panel or LCD, or an LED display on builds with MAX7219 support: `3` Tiny SSD1306 and `4` Tiny SH1106 (ESP32), `5` 7-Seg (MAX7219), `6` Round (Mottram MAX7219), `7` Matrix (MAX7219), `8` 7-Seg (TM1637), `9` 128x32 SSD1306 (every OLED build), `10` LCD 2004 (every OLED build with free I2C pins). A build can pick its own with `-DDISPLAY_TYPES`, a bitmask of type numbers (`0x201` = SSD1306 + 128x32). Restart to apply. |
| Brightness | `display.brightness` | Int 0-100 | `25` | all | Display brightness. On the LCD 2004, `0` is backlight off and any other value is on. |
| Reset pin | `display.rst` | Int 0-255 | `255` | boards without fixed pins | GPIO toggled at boot to reset the OLED, 255 = off. Not for the LED displays or the LCD 2004. Restart to apply. |
| Flip 180° | `display.flip` | Boolean | varies by build | all | Restart to apply. Not for the LED displays or the LCD 2004. |
| Idle time (s) | `display.timeout` | Int 0-99999 | `120` | push-button builds | Display turns off after this many seconds of inactivity. `0` falls back to On Time / Off Time below. |
| On time | `display.on_time` | Time HH:MM | (empty) | all | Display on-time. On push-button builds, only takes effect when Timeout is `0`. Blank means always on. |
| Off time | `display.off_time` | Time HH:MM | (empty) | all | Display off-time. Same rules as On Time. Window crosses midnight if `from > to`. |

<!-- /gen -->

On push-button builds the long-press gesture toggles a permanent override that keeps the display on regardless of Idle time or schedule. Re-toggle to restore the configured behaviour.

### MAX7219

Shown while Display type is a MAX7219 layout: `7-Seg` (up to 8 digits), `Round` (4 digits and a 24-LED arc) or `Matrix` (1 to 8 chained 8x8 panels), or a `7-Seg (TM1637)` module. Pages step through CPM, µSv/h, a CPM graph on the matrix and, with an environment sensor, temperature and humidity. The Round starts on a VU meter page before those.

The TM1637 has two wires: its DIO goes on the Data pin and its CLK on the CLK pin. CS is not used.

The `Round` arc (MottramLabs MAX7219 Power Display) lights green up to the System **warn** CPM, orange up to **alert** and red up to twice **alert**. On the VU page the digits hold CPM and each count kicks the arc, which falls back like a needle and auto-ranges so the usual rate bobs around the green/orange border. The board is built for 5V logic: from an ESP, power it from 3V3 or put a level shifter on DIN, CLK and CS.

<!-- gen:prefs max7219 -->

| Setting | Key | Type | Default | Description |
|---|---|---|---|---|
| Data pin (DIN/DIO) | `max7219.din` | Int -1 to max GPIO | `-1` | Restart to apply |
| CLK pin | `max7219.clk` | Int -1 to max GPIO | `-1` | Restart to apply |
| CS pin | `max7219.cs` | Int -1 to max GPIO | `-1` | Restart to apply |
| Pages | `max7219.mode` | `0` Cycle, `1` Fixed | `1` Fixed | Cycle auto-advances; Fixed holds until the button is pressed |
| Digits | `max7219.count` | Int 1-8 | `8` | 7-seg digit count. TM1637 takes 2-6, anything over 6 shows as 4 |
| Panels | `max7219.panels` | Int 1-8 | `4` | 8x8 panels in the chain |
| uSv/h decimal places | `max7219.decimals` | Int 0-3 | `2` | Decimal places on the µSv/h page. |
| Level bar (decimal-point row) | `max7219.bar` | Boolean | `1` on | Light the decimal points as a level bar (7-seg, CPM only) |
| Bar sensitivity | `max7219.bar_gain` | Int 1-10 | `2` | Bar fills at this multiple of the recent average |
| Bar baseline | `max7219.bar_win` | `0` 5 min, `1` 15 min | `1` 15 min | The recent average the bar scales against. |
| Matrix module | `max7219.orient` | `0` FC-16, `1` Generic, `2` FC-16 upside down, `3` Generic upside down | `0` FC-16 | Matrix layout only. FC-16 is the common 4-in-1 strip; Generic the single 8x8 kit with the chip beside the matrix (untested on hardware). Upside down also runs the chain backwards. If text is garbled or mirrored, try the others. |
| Reverse digits | `max7219.reverse` | Boolean | `0` off | 7-seg: for modules that show 56781234 |
| TM1637 points | `max7219.points` | `0` Dots, `1` Colon only | `0` Dots | Colon only: page letters (C U t H), the colon is the uSv point |

<!-- /gen -->

## NeoPixel Settings (NeoPixel builds)

<!-- gen:prefs neopixel -->

| Setting | Key | Type | Default | Builds | Description |
|---|---|---|---|---|---|
| Pin | `neopixel.pin` | Int -1 to max GPIO | varies by build | boards without fixed pins | WS2812 data pin. `-1` leaves the module inert (no LED wired). Set to the GPIO your pixel is on. Restart to apply. |
| Brightness | `neopixel.brightness` | Int 0-100 | `15` | all | NeoPixel brightness, 0 disables and unloads the module. Too low a value can cause inaccurate colours. |
| Mode | `neopixel.mode` | `0` Off, `1` Blip, `2` Blip+status, `3` Trend pulse, `4` Trend+status | `4` Trend+status | all | Render mode. See [NeoPixel output](/output/neopixel) for behaviour. |
| Blip colour | `neopixel.color` | `0` Green, `1` Red, `2` Blue, `3` Yellow, `4` Cyan, `5` Magenta, `6` White, `7` Orange | `0` Green | all | Colour for mode 1 only. |
| Fade rate | `neopixel.fade` | `0` Off, `1` Fast, `2` Medium, `3` Slow | `0` Off | all | Blip mode only. |
| Swap R/G | `neopixel.swap` | Boolean | varies by build | all | Enable if green appears as red on RGB-ordered LED chips. |

<!-- /gen -->

## Alert Out Settings

Drives a GPIO when CPM crosses the alert threshold. See [Alert Out](/output/alertout) for wiring options.

<!-- gen:prefs alert -->

| Setting | Key | Type | Default | Description |
|---|---|---|---|---|
| GPIO | `alert.pin` | Int -1 to max GPIO | `-1` | Output pin. `-1` disables the module. Restart to apply. |
| Polarity | `alert.polarity` | `0` Active high, `1` Active low | `0` Active high | Output level while alerting. |
| Mode | `alert.mode` | `0` Steady level, `1` 1 Hz pulse | `0` Steady level | Hold the level while alerting, or toggle it as a 1 Hz square wave. |

<!-- /gen -->

## Advanced Wi-Fi Tunables

These do not appear on the Config page. The defaults suit almost every deployment; the table is here for the rare case where you need to override one (for example a router on a channel disabled by the device's default country code, or to reduce TX power on a battery build).

Set a value via the command box on the Status page (or over USB serial at 115200 baud) using the `set <module>.<key> <value>` form:

```
set wifi.tx_power 8
set wifi.country GB
reboot
```

Most take effect on the next restart. `wifi.sleep` applies at once; `wifi.down_max` and `wifi.hs_hold` from the next time the WiFi is lost.

<!-- gen:prefs wifi hidden -->

| Setting | Key | Type | Default | Builds | Description |
|---|---|---|---|---|---|
| `sleep` | `wifi.sleep` | Int 0-2 | `1` | all | Wi-Fi radio power save. `0` = light sleep (lowest power, ping varies the most), `1` = modem sleep (DTIM aligned, balanced), `2` = none (radio always on, snappiest ping, around 30 mA more current). USB-powered ESP32 devices benefit from `2`; battery builds usually prefer `1`. UDP-Receiver builds use the **RX sleep** setting on the Input tab instead of this one. |
| `tx_power` | `wifi.tx_power` | Int 0-20 | `0` | all | Transmit power in dBm. `0` keeps the platform default (typically around 20 dBm). Lower values can reduce coupling with sensitive analogue circuitry on the same board and save power on battery builds, at the cost of effective range. |
| `country` | `wifi.country` | String (3) | (empty) | all | ISO 2-letter country code (for example `GB`, `US`, `DE`, `JP`). Empty uses the platform default, which restricts channels in some regions. Set this if your router is on channel 12 or 13 (EU) or 14 (JP) and the device cannot see or connect to it. |
| `phy_mode` | `wifi.phy_mode` | Int 0-3 | `0` | all | Wi-Fi PHY lock-down. `0` lets the device negotiate (recommended). `1` = 802.11b only, `2` = b/g, `3` = b/g/n. Use this only as a workaround for routers that fail to negotiate higher rates cleanly. |
| `mcast_wait` | `wifi.mcast_wait` | Int 0-500 | `100` | ESP32 builds on the IDF 5 core | Milliseconds the radio stays awake for multicast after a beacon while Wi-Fi sleep is on. `0` keeps the SDK's own 15. The default `100` keeps a sleeping device reachable for multicast, such as UDP clicks or mDNS lookups. |
| `mode` | `wifi.mode` | Int 0-2 | `0` | all | `0` = join the saved network, `1` = no Wi-Fi at all, `2` = its own hotspot with the web UI (see [Serial](/output/serial#its-own-hotspot)). |
| `ap_hide` | `wifi.ap_hide` | Boolean | `0` off | all | Hide the hotspot name in `wifi.mode` `2`. |
| `down_max` | `wifi.down_max` | Int 0-1440 | `60` | all | Minutes the saved network can be gone before the device restarts to try again. It keeps retrying every 30 s meanwhile. `0` never restarts for an outage. |
| `roam` | `wifi.roam` | Boolean | `1` on | all | Move to another access point of the same network when the one it is on keeps losing the device's sends (timeouts, judged after about 30 minutes; the loss shows as **Send loss** on the Info page). It never moves to one with weaker security (an open copy of the name). `0` stays on whichever the router gives. A restart forgets the move. |
| `hs_hold` | `wifi.hs_hold` | Int 0-1440 | `10` | all | Minutes the setup hotspot stays up with no phone or laptop on it, after the saved network fails. Then the hotspot turns off and the device keeps counting offline. `0` keeps the hotspot up. |
| `ap_code` | `wifi.ap_code` | String (32) | (empty) | OLED builds | The [setup code](/install/setup#setup-code) the setup hotspot is locked with. Made on the device, kept, never shown here, left out of an export. `reset wifi.ap_code` makes a new one at the next setup network. |

<!-- /gen -->

With `wifi.country` set to `US` or `CA` the device uses channels 1-11 only, so a router on channel 12 or 13 is not seen. On ESP8266 any other code allows 1-13 and `JP` 1-14; ESP32 boards use the channel list of the country given.

If the saved network does not answer with any of `tx_power`, `country` or `phy_mode` set, the device tries once more without them for that boot and logs `WiFi: Retrying without wifi tx_power ...` naming the ones set. If it then joins, one of those rows is the likely cause; the settings themselves are kept.

## CPU Frequency (ESP32 only)

Hidden `sys.cpu_mhz` pref forces the CPU clock. `0` (default) leaves the board's default in place; `80`, `160` or `240` override (ESP32-C3 silicon caps at 160 MHz). Any other value is refused. 240 on a C3 changes nothing and the console says `System: CPU 240 MHz not taken, 80/160/240`. Lowering the clock noticeably reduces power draw and die temperature on hot-running boards such as the ESP32-C3 Zero, at the cost of LPS headroom. The setting is per-device and is not included in config export blobs.

Set via the Status-page command box or USB serial:

```
set sys.cpu_mhz 80
reboot
```

## Upload backoff

Radmon, GMC, ThingSpeak, uRADMonitor and Webhook back off when a send fails: after two failures in a row the next interval is skipped, then three, doubling up to <!-- gen:const sys.backoff s -->5 minutes<!-- /gen --> between tries. One good send goes back to every interval; saving that upload's settings (a fixed password, say) or a restart tries again at the next interval. Hidden `sys.backoff` sets the longest wait in seconds (default <!-- gen:const sys.backoff code -->`300`<!-- /gen -->, `0` = try every interval):

```
set sys.backoff 900
```

## Login brake

With a web password set, <!-- gen:const EGHTTP_BRAKE_TRIES -->5<!-- /gen --> wrong logins in a row stop all logins for <!-- gen:const EGHTTP_BRAKE_MS ms -->10 seconds<!-- /gen -->, the right password included, so a script can't try passwords quickly. The log says when it starts. A right login, a restart or a settings save starts the count again. Hidden `sys.brake` turns it off:

```
set sys.brake 0
```
