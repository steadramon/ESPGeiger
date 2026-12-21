---
layout: page
title: UDP / OSC Messages
permalink: /dev/udp-protocol
nav_order: 60
parent: Testing & Development
---

# UDP / OSC Messages

What the [Local Broadcast](/output/udp) output sends. The group and port are the defaults, both can be changed in the settings.

## OSC Message Schema

### `/espg/<chipid>/click`

Emitted on every accepted click in mode 2.

```
,ii
  counter : int32   monotonic click number on the producer
  ts_ms   : int32   producer millis() at emit
```

### `/espg/<chipid>/rad`

Radiation telemetry. Periodic heartbeat (~30 s).

```
,ffsi
  cpm          : float    CPM as the device shows it (follows the CPM mode)
  usv          : float    µSv/h
  state        : string   "warming" | "healthy" | "nocounts" | "warning" | "alert"
  total_clicks : int32    producer's clicks since it booted
```

`nocounts` means no clicks for far longer than background allows (tube or source problem). `alert` and `warning` still win over it.

### `/espg/<chipid>/hv`

HV telemetry (HV-equipped builds only, same cadence as `/rad`).

```
,ffii
  reading_v  : float    measured HV in whole volts, NaN without an HV ADC
  target_v   : float    HV setpoint
  duty       : int32    PWM duty (0-1023)
  trim       : int32    autotrim adjustment in duty units (signed)
```

### `/espg/<chipid>/sys`

System telemetry. Every other `/rad` (~60 s).

```
,iiii
  uptime_s      : int32   producer seconds since boot
  rssi          : int32   WiFi signal strength
  lps           : int32   main loops per second
  tick_max_us   : int32   peak once-a-second tick in the last 60 s, microseconds
```

### `/espg/<chipid>/env`

Environment telemetry. Only emitted when a supported [environment sensor](/configuration/env) is wired in. Same cadence as `/sys` (~60 s).

```
,fff
  temp_c      : float    Temperature in °C, NaN when absent
  humidity    : float    Relative humidity %, NaN on BMP280-only builds
  pressure    : float    Atmospheric pressure in hPa, NaN on AHT-only builds
```

Fields that the local sensor doesn't provide are encoded as IEEE 754 NaN, not omitted - the tag string is always `,fff`. Receivers should check `isnan()` on each value.

## Receive Examples

### python-osc

```python
from pythonosc import dispatcher, osc_server

def on_click(addr, counter, ts_ms):
    print(f"{addr} counter={counter} ts_ms={ts_ms}")

def on_rad(addr, cpm, usv, state, total_clicks):
    print(f"{addr} {cpm:.1f} CPM ({usv:.3f} uSv/h) {state}")

d = dispatcher.Dispatcher()
d.map("/espg/*/click", on_click)
d.map("/espg/*/rad",   on_rad)

server = osc_server.ThreadingOSCUDPServer(
    ("239.255.86.86", 57340), d, multicast=True)
server.serve_forever()
```

### Pure Data / TouchDesigner / Max

Subscribe to multicast group `239.255.86.86` on port `57340`. Filter on path `/espg/*/click` for live events, `/espg/*/rad` for radiation telemetry, `/espg/*/hv` for HV readings, or `/espg/*/sys` for system health.

## Discovery (mDNS)

When mode > 0 the producer announces an `_osc._udp` service with the configured port. TXT records: `id` (6-hex chipid), `fname` (friendly name), `group` (multicast IP). Discovery is optional; pre-configured receivers just need the group and port.
