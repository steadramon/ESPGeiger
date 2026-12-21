---
layout: page
title: HTTP Endpoint Schemas
permalink: /dev/http-endpoints
nav_order: 50
parent: Testing & Development
---

# HTTP Endpoint Schemas

The HTTP endpoints of the web portal and the formats of the ones that return data.

If a web password is set, every endpoint here needs HTTP Basic auth, user `admin`.

## Endpoint list

The HTTP endpoints of the web portal, for integration, scripting or linking from a browser.

| Path | Description |
|---|---|
| `/` | Main home page |
| `/status` | Live readings, graph and console log |
| `/hist` | Rolling 24 h click history, lifetime totals and inter pulse interval histogram - see [History page](/output/history) |
| `/clicks` | JSON feed of the 24 h hourly bucket array plus today/yesterday totals and (when enabled) the lifetime block `{clk, fbt, secs}` - powers `/hist`. `secs` = tracked seconds (CPM denominator, advances only over persisted spans); `fbt` = first-boot epoch (install age). |
| `/json` | Machine-readable status snapshot - see [/json](#json) |
| `/lastdata` | GeigerLog-compatible CSV line - see [GeigerLog](/output/integrations#geigerlog) |
| `/metrics` | Prometheus text format - see [/metrics](#metrics) |
| `/vars.json` | Every template variable and its value now - see [Serial Output](/output/serial#variables) |
| `/pause?s=N` | Pause posts to outside services for N seconds - see [Pause Posts](/output/pause) |
| `/info` | Human-readable HTML page with full device + network identity - see [/info page](/output/webportal#info-page) |
| `/about` | Build and hardware identity, as JSON (useful for support) |
| `/ps` | The main loop's speed, memory, and each module's priority, longest recent loop, slow loops and what holds it up, as JSON |
| `/network` | WiFi + static IP + NTP configuration - see [/network page](/output/webportal#network-page) |
| `/outputs` | Whether each enabled upload service is working, as JSON |
| `/hv` | High-voltage tuning page (ESPGeiger-HW, ESPGeiger-HW32 and `*_hv` builds) |
| `/cpm?v=N` | Set target CPM on test geiger builds - see [Test build CPM setter](/dev#test-build-cpm-setter) |
| `/sd` | SD card logs: list and download the CSV files (SD card builds) - see [SD Output](/output/sdcard) |
| `/screen` | Live display preview (OLED and MAX7219/TM1637 builds) - see [OLED](/output/oled#browser-screen-viewer) |
| `/export` | Streaming base64+CRC32 dump of the prefs that differ from their defaults. Device-only prefs are skipped: `sys.web_pass`, `sys.cpu_mhz`, the `net` group, the hidden `wifi.*` tunables and the lifetime totals. UI lives on the Config page's Backup tab. A 409 naming the group while a stored pref in an exported group didn't load. |
| `/import` (POST) | Apply a previously-exported blob. Every pref except the device-only ones goes back to its default first, so keys not in the blob end up at their defaults. Restarts on success. Refused while a stored pref in an exported group didn't load. |
| `/life/reset` (POST) | Zero the lifetime clicks and tracked seconds; the first-boot timestamp stays. Button on `/hist`. |
| `/erase` (POST) | Wipe saved WiFi credentials, clear the `net` group (DHCP, as `resetnet`) and restart into the setup portal. Linked from `/network` > Advanced > Erase WiFi. |
| `/reset` (POST) | Factory reset. Every setting back to its default, WiFi credentials and the web password copy cleared; the lifetime totals and the station key are kept. Restarts into the setup portal. Button: `/network` > Advanced > Factory reset. |
| `/update` | Firmware update page; a POST takes the `.bin` |
| `/restart` | Restarts the device - use with care |

The `/json`, `/metrics`, `/outputs`, `/about`, `/ps` and `/json?raw=1` formats are below. Examples of using `/json` or `/lastdata` with other tools are on the [Integrations](/output/integrations) page.

## `/json`

The live readings as one JSON object. For example `http://192.168.1.100/json` returns:

```json
{"ut":66080,"c":30.00,"c5":26.19,"c15":27.55,"s":0.1714,"cs":0.50,"r":175.00,"tc":29099,"mem":22447,"rssi":-69,"tube":1,"sat":0,"warn":0,"alert":0,"health":"ok","hv":394,"hv_fault":0,"t":20.78,"tu":0,"h":48.20,"p":1027.40}
```

| Field | Description |
|---|---|
| `ut` | Uptime in seconds |
| `c` | Current CPM |
| `c5` | 5-minute smoothed CPM |
| `c15` | 15-minute smoothed CPM |
| `s` | Current µSv/h |
| `cs` | Current CPS |
| `r` | µSv conversion ratio |
| `tc` | Total clicks since boot |
| `mem` | Free heap memory in bytes |
| `rssi` | WiFi signal strength in dBm, `0` while the WiFi link is down |
| `tube` | `1` while counts are arriving, `0` once the tube has been silent longer than expected for its count rate |
| `sat` | `1` when the count rate is close to the tube's dead-time limit, so readings will under-report |
| `warn` | `1` when CPM is above the warning threshold (`counter.warn`) |
| `alert` | `1` when CPM is above the alert threshold (`counter.alert`) |
| `health` | `ok`, or what is wrong, comma split: `silent` (no counts), `storm` (an input flood, parked), `chatter` (the input rings, check tube/HV/wiring), `no_input` (serial or UDP source not reporting), `hv_low`, `hv_high`, `hv_fb` (HV builds). The device's own: `crashed` (this boot follows a crash), `power` (this boot follows a brownout), `noclock` (clock not synced 10 minutes after boot, with WiFi on), `savefail` (the last settings save failed), `lowheap` (free heap under 4 KB on ESP8266, 16 KB on ESP32). Names are cut to whole ones if too many are on. |
| `hv` | HV reading in whole volts (builds with HV feedback: ESPGeiger-HW, ESPGeiger-HW32, `*_hv`) |
| `hv_fault` | `1` while HV is held off: over the voltage limit, or HW32's feedback fault (same builds) |
| `count_ok` | ESPGeiger-HW32: `1` when the boot self-test saw its own pulse on the counter pin, `0` when it didn't (counting can't be trusted) |

### Environmental sensor

Present only when a BME280, BMP280, AHTxx or AHT20 + BMP280 combo sensor is detected. Each field is left out when the sensor does not measure it, for example `h` on a BMP280.

| Field | Description |
|---|---|
| `t` | Temperature, in the unit chosen in the sensor settings |
| `tu` | Temperature unit: `0` °C, `1` °F, `2` K |
| `h` | Relative humidity, % |
| `p` | Pressure in hPa, corrected to sea level when an elevation is set |

MQTT, WebAPI, the webhook and UDP always send temperature in °C; only `/json` follows the display unit.

### UDP receiver builds

| Field | Description |
|---|---|
| `quiet` | Seconds since the last packet from the source, `0` before the first |
| `rebind` | Times the receive socket was opened again after the feed went silent |
| `igmp` | Multicast group joins sent again after a WiFi reconnect or while the feed is silent |
| `igmpx` | Group joins that could not be sent (no network interface) |
| `loss` | Packet loss on the feed over the last 10 to 15 minutes, as a percentage (appears while clicks came in during that time) |

`/json?raw=1` adds memory and load diagnostics, see [below](#jsonraw1).

## `/outputs`

A JSON object keyed by output name, describing each enabled third-party output. Disabled or unconfigured modules are left out; `{}` means none are active. A module quarantined by the boot guard shows under its module short name as `{"quarantined":true}`. Each output's entry is sent on its own: one that would pass 255 bytes is left out, the rest still come.

Keys: `mqtt`, `radmon`, `thingspeak`, `gmc`, `webhook`, `webapi` and `udpblip` when Local Broadcast is on. `/ps` lists module short names, which differ for three of them: `whook`, `thgspk`, `wapi`.

```json
{
  "mqtt":       {"ok":true,  "age":42},
  "radmon":     {"ok":true,  "age":17},
  "thingspeak": {"ok":false, "age":91},
  "gmc":        {"ok":true,  "age":230},
  "webhook":    {"ok":false, "age":null}
}
```

| Field | Meaning |
|---|---|
| `ok` | `true` if the last submission was accepted. For MQTT this means connected plus a successful recent publish. |
| `age` | Seconds since the last submission attempt completed, or `null` if none has been attempted yet. |

`udpblip` has a different shape: `{"mode":N,"group":"239.x.x.x","port":N,"fails":N,"skipped":N}`. `skipped` counts sends not made since boot: WiFi down, no socket or a failed send, plus a whole stats cycle for each one missed while it was not running.

Use it as a lightweight health check for dashboards, scripts or Home Assistant REST sensors.

## `/about`

Identity of the device and firmware, and the chip and WiFi details the `/info` page leaves out. Made to paste into a bug report: nothing that locates the network (no gateway, subnet or access point). Live values (uptime, memory, RSSI) are in `/json`, the modules in `/ps`.

In safe mode only the core routes exist: `/json`, `/status`, `/hist` and `/webcmd` answer 404; `/about`, `/ps`, `/outputs` and `/metrics` still work.

```json
{
  "ver": "0.14.0",
  "git": "06a2d9d",
  "env": "espgeigerlog",
  "date": "Apr 15 2026 12:34:56",
  "chip": "ESPG-LOG",
  "flash": "ef4016 DIO 40MHz",
  "mac": "AABBCCDDEEFF",
  "host": "ESPGeiger-a1b2c3",
  "core": "3.1.2",
  "boot": 31,
  "fsize": 4194304,
  "freal": 4194304,
  "slot": 1044464,
  "mhz": 80,
  "tx": 20.50,
  "phy": "11n",
  "sleep": "Modem",
  "auto": true,
  "wifi": "online",
  "ntp_ppb": 12400,
  "ntp_off": -3,
  "g_mod": "genpulse",
  "g_type": "pulse",
  "g_test": false,
  "g_pcnt": false,
  "fl": 127,
  "health": "ok",
  "health_boot": "ok",
  "erases": 0
}
```

| Field | Meaning |
|---|---|
| `ver` | Firmware version (release) |
| `git` | Short git commit the firmware was built from |
| `env` | PlatformIO build environment name (e.g. `espgeigerlog`, `esp32_pulse`) |
| `date` | Build timestamp (compile-time `__DATE__ __TIME__`) |
| `chip` | Board name on ESPGeiger kits (`ESPG-HW`, `ESPG-HW32`, `ESPG-LOG`, `ESPG-LT`), else the chip model reported by the framework (`ESP8266` / `ESP32` / `ESP32-S2` etc.) |
| `flash` | Flash chip as booted: JEDEC id (ESP8266 only), mode and clock from the image header |
| `mac` | Device MAC address |
| `host` | Configured hostname |
| `core`, `boot` | ESP8266 only: Arduino core version and bootloader version |
| `model`, `rev`, `sdk`, `temp` | ESP32 only: chip model, chip revision, SDK version, die temperature in C (`null` if the chip can't read it) |
| `arch` | Linux only: the processor the program was built for, `amd64` or `arm64` |
| `fsize` | Flash size the image was built for, in bytes |
| `freal` | ESP8266 only: flash size the chip reports. `/info` warns when it differs from `fsize` |
| `slot` | Bytes the next update can take (the app slot, as the Firmware row on `/info` shows it). An image over this is refused. Not on Linux |
| `mhz` | CPU frequency |
| `tx` | WiFi transmit power in dBm, `null` if the core doesn't report it |
| `phy`, `sleep`, `auto` | WiFi PHY mode, radio sleep mode, and whether WiFi auto-reconnect is on |
| `wifi` | WiFi state: `boot`, `joining`, `portal`, `online`, `link_lost`, `offline`, `hotspot`, `ap_mode` or `off` |
| `ntp_ppb`, `ntp_off` | The crystal drift learned from the NTP syncs in parts per billion (`+` = it runs slow), and how far out the clock was at the last sync in ms. `0` until learned |
| `wear` | Flash wear of the file storage in percent, counted since 0.14 against a rating of 10,000 erases a block. An estimate from the firmware's own writes, high rather than low |
| `erases` | Flash block erases the firmware's writes cost since boot (the same estimate). A number that climbs fast while nothing is being changed points at a fault |
| `g_mod` | Geiger model name. On serial builds this identifies the protocol (`GC10`, `GC10Next`, `MightyOhm`, `ESPG`). |
| `g_type` | Counter input type: `"pulse"`, `"serial"`, or `"none"` (UDP receiver and internal test builds) |
| `g_test` | `true` on test / simulation builds |
| `g_pcnt` | `true` if pulses are counted by the ESP32 PCNT hardware counter |
| `fl` | Feature flags, the same bits WebAPI sends as `fl` |
| `health`, `health_boot` | [Health](#json) now, and every word that has been on since boot |
| `trace` | ESP32, after a crash: the last module runs before it, `["name", -ms]`, ms before the last one |

## `/ps`

The main loop and memory, then every module compiled into this firmware under `modules`, core ones included, keyed by its short name; three differ from the `/outputs` keys (`whook`, `thgspk`, `wapi`). Modules are listed in the order they start. Unlike `/json`, it answers in safe mode too.

```json
{"lps":58733,"tick":93,"t_max":410,"mem":25800,"frag":3,"lfb":25232,"lfblow":25232,"stack":752,"modules":{"counter":{"pri":9},"btn":{"pri":10,"peak":73},"ntp":{"pri":20,"peak":315},"sdcard":{"pri":50,"peak":620000,"stalls":2},"mqtt":{"pri":50,"peak":5380,"state":"wifi"},"sys":{"pri":50},"wifi":{"pri":50,"peak":1840}},"active":6}
```

| Field | Meaning |
|---|---|
| `lps` | Main-loop iterations per second, smoothed |
| `tick` | Smoothed microseconds spent in the once-per-second housekeeping pass |
| `t_max` | Worst `tick` in the last 60 seconds |
| `mem`, `frag`, `lfb`, `lfblow` | Free heap, fragmentation, largest free block and its low-water mark, as in [`/json?raw=1`](#jsonraw1) |
| `stack` | Lowest free stack since boot in bytes, as in `/about` |

Each module, a field left out when it has nothing to say:

| Field | Meaning |
|---|---|
| `pri` | Its start priority, lower starts first: 10 hardware, 20 network services, 50 the rest. Modules of the same priority keep the firmware's own order |
| `peak` | The module's longest recent loop in microseconds, halved every hour, so a one-off fades and a repeating one stays. Above 32 ms it's to the millisecond, up to 32 s. On ESP32 it can include time other tasks such as WiFi held the loop, so it can read higher than the module's own work |
| `stalls` | How many of its loops took over 10 ms since boot (`wapi` 250 ms, as the Stations signature takes ~180 ms on an ESP8266; `sdcard` 500 ms, an SD card's write timeout). Stops at 255, left out when 0 |
| `state` | Left out when it runs as normal. `off`: never started (WiFi off), `quarantined`: safe mode, `wifi` or `ntp`: waiting for it |

After the modules, `active`: how many run as normal, those without a `state`.

## `/json?raw=1`

By default `mem` is lightly smoothed and the device-load fields are left out to keep the frequently polled `/json` small. `?raw=1` reports `mem` un-smoothed and adds:

| Field | Description |
|---|---|
| `tick` | Smoothed microseconds spent in the once-per-second housekeeping pass. Lower is better. |
| `t_max` | Worst-case `tick` in the last 60 seconds. |
| `lps` | Main-loop iterations per second, un-smoothed (last full second). |
| `frag` | Heap fragmentation, percent |
| `lfb` | Largest contiguous free block in bytes |
| `lfblow` | Largest-free-block low-water mark since boot, in bytes |
| `cs_live` | CPS from the recent pulse times, `(N-1) / T` from the oldest to now; left out under 2 pulses |

`lfb` / `lfblow` are the honest measure of memory health: free heap can look fine while fragmentation shrinks the largest block that can be allocated.

## `/metrics`

Prometheus text format, always on. How to scrape it is on the [Integrations](/output/integrations#prometheus-native-metrics) page.

### Sample output

```
# HELP device_info Device metadata; value always 1. Join via on(chipid) for naming.
# TYPE device_info gauge
device_info{chipid="d5536d",name="Garage",model="ESPGeiger-HW",ver="0.14.0",env="espgeigerhw"} 1
# HELP device_uptime_seconds Seconds since boot
# TYPE device_uptime_seconds gauge
device_uptime_seconds{chipid="d5536d"} 90523
# HELP geiger_cpm Counts per minute (window label selects averaging period)
# TYPE geiger_cpm gauge
geiger_cpm{chipid="d5536d",window="1m"} 31.50
geiger_cpm{chipid="d5536d",window="5m"} 30.20
geiger_cpm{chipid="d5536d",window="15m"} 29.80
# HELP geiger_usv_per_hour Dose rate in microsieverts per hour
# TYPE geiger_usv_per_hour gauge
geiger_usv_per_hour{chipid="d5536d"} 0.2086
# HELP geiger_cps Instantaneous counts per second
# TYPE geiger_cps gauge
geiger_cps{chipid="d5536d"} 0.52
# HELP geiger_usv_ratio CPM per uSv/h conversion ratio
# TYPE geiger_usv_ratio gauge
geiger_usv_ratio{chipid="d5536d"} 151.00
# HELP geiger_lifetime_clicks_total Total clicks counted over device life
# TYPE geiger_lifetime_clicks_total counter
geiger_lifetime_clicks_total{chipid="d5536d"} 1845231
# HELP device_free_heap_bytes Free heap memory
# TYPE device_free_heap_bytes gauge
device_free_heap_bytes{chipid="d5536d"} 19432
# HELP device_wifi_rssi_dbm WiFi signal strength
# TYPE device_wifi_rssi_dbm gauge
device_wifi_rssi_dbm{chipid="d5536d"} -54
# HELP geiger_tube_alive 1 while counts arrive, 0 once silent longer than expected for the rate
# TYPE geiger_tube_alive gauge
geiger_tube_alive{chipid="d5536d"} 1
# HELP geiger_saturated 1 when the count rate is near the dead-time limit
# TYPE geiger_saturated gauge
geiger_saturated{chipid="d5536d"} 0
# HELP device_hv_volts Tube high voltage
# TYPE device_hv_volts gauge
device_hv_volts{chipid="d5536d"} 392
# HELP device_hv_fault 1 while HV is held off: over the voltage limit or a feedback fault
# TYPE device_hv_fault gauge
device_hv_fault{chipid="d5536d"} 0
# HELP env_temperature_celsius Temperature
# TYPE env_temperature_celsius gauge
env_temperature_celsius{chipid="d5536d"} 21.63
# HELP env_humidity_percent Relative humidity
# TYPE env_humidity_percent gauge
env_humidity_percent{chipid="d5536d"} 48.20
# HELP env_pressure_hpa Pressure, sea-level corrected when an elevation is set
# TYPE env_pressure_hpa gauge
env_pressure_hpa{chipid="d5536d"} 1026.38
# HELP geiger_pulse_interval_seconds Inter-pulse intervals in seconds, log2 buckets
# TYPE geiger_pulse_interval_seconds histogram
geiger_pulse_interval_seconds_bucket{chipid="d5536d",le="0.000064"} 0
geiger_pulse_interval_seconds_bucket{chipid="d5536d",le="0.000128"} 0
...
geiger_pulse_interval_seconds_bucket{chipid="d5536d",le="+Inf"} 1845231
geiger_pulse_interval_seconds_count{chipid="d5536d"} 1845231
```

### Metric list

| Metric | Type | Description |
|---|---|---|
| `device_info` | gauge | Always 1; labels carry name, model, firmware version and build |
| `geiger_cpm` | gauge | Counts per minute; `window` label is `1m`, `5m` or `15m` |
| `geiger_cps` | gauge | Counts per second |
| `geiger_usv_per_hour` | gauge | Dose rate in µSv/h |
| `geiger_usv_ratio` | gauge | CPM per µSv/h conversion ratio |
| `geiger_lifetime_clicks_total` | counter | Clicks over the device's life. Saved to flash every 6 hours and on every clean restart; a power cut loses the clicks since the last save, which Prometheus sees as a counter reset |
| `geiger_tube_alive` | gauge | `1` while counts arrive, `0` once the tube has been silent longer than expected for its count rate |
| `geiger_saturated` | gauge | `1` when the count rate is close to the tube's dead-time limit |
| `geiger_pulse_interval_seconds` | histogram | Time between pulses, cumulative since boot |
| `device_uptime_seconds` | gauge | Seconds since boot |
| `device_free_heap_bytes` | gauge | Free heap memory |
| `device_wifi_rssi_dbm` | gauge | WiFi signal strength |
| `device_hv_volts` | gauge | Tube high voltage (builds with HV feedback) |
| `device_hv_fault` | gauge | `1` while HV is held off: over the voltage limit, or HW32's feedback fault (builds with HV feedback) |
| `env_temperature_celsius` | gauge | Temperature, always °C |
| `env_humidity_percent` | gauge | Relative humidity |
| `env_pressure_hpa` | gauge | Pressure in hPa, corrected to sea level when an elevation is set |
| `geiger_udp_loss_percent` | gauge | Packet loss on the feed over the last 10 to 15 minutes (UDP receiver builds, while clicks came in during that time) |

The `env_` metrics appear only when a sensor is detected and each only if the sensor measures it.

## Audio test routes

For trying the [Audio Tick](/output/audiotick) sounds without a count:

* `/tick` plays the configured boot chime. `/tick?c=N` plays chime N (2-8). `/tick?click=0` or `/tick?click=1` plays one click with the Pool or Chirp engine.
* `/adpcm?w=alert` plays a single vocabulary word. `/adpcm?n=240` speaks a number.
* `/klaxon` plays the configured pattern. `/klaxon?t=0` through `/klaxon?t=4` plays the chosen one, immediately, ignoring the cooldown and quiet hours.
