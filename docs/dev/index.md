---
layout: page
title: Testing & Development
permalink: /dev
has_children: true
nav_order: 50
---

# Testing & Development

Pull requests are welcomed! Please [visit GitHub](https://github.com/steadramon/ESPGeiger) if you would like to contribute to the project.

Host tests: `pio test -c test.ini -e native`. See `test/README.md`.

## Pulse Testing

![PWM module](img/pwmmodule.jpg)

PWM modules like the above have come in handy whilst developing the counting logic.

# Test Builds

ESPGeiger offers test builds specifically designed for ESP8266 and ESP32 microcontrollers. These builds enable the device to emulate various Geiger counter functionalities:

- __Pulse Counter__: Simulates the detection of radiation events by outputting a set number of pulses on the `TXPIN`
- __GC10 Serial Counter__: Emulates a GC10 Geiger counter, transmitting simulated radiation counts through the serial interface on the `TXPIN`
- __MightOhm Serial Counter__: Mimics a MightOhm Geiger counter, providing simulated radiation data in a MightOhm-compatible format via the serial port on the `TXPIN`

Simulated values follow a Poisson distribution, mimicking the random nature of real radioactive decay.

By default the Test output cycles through several ranges of reading, switch each 5 minute period:

- 0.5 CPS / 30 CPM
- 1 CPS / 60 CPM
- 1.66 CPS / 100 CPM
- 2 CPS / 120 CPM

| Target Name | Target Counter | Notes |
|---|---|---|
| `test` | n/a | Internal interrupt based counter, no pin output. |
| `testpulse` | Pulse | Poisson-distributed pulses on the TX pin. |
| `testpulseint` | Pulse | Timer-generated (PWM) pulses on the TX pin. |
| `testserial` | Serial | Emulated serial data on the TX pin. Format selectable on the Config page. |

ESPGeiger Log has its own `espgeigerlog_test`, `espgeigerlog_testpulse`, `espgeigerlog_testpulseint` and `espgeigerlog_testserial` builds; the test pulse comes out on the PLS pin.

A build option is available to count the number of CPM sent on the local device, note that if this option is enabled and the `RXPIN` and `TXPIN` of the same device are connected together, counted values will be doubled *unless the debounce window filters the duplicate* - see below.

## Test build CPM setter

Test builds (any target whose `GEIGER_TYPE` has the test bit set, e.g. `espgeigerlog_test`, `esp32_testpulse`) expose `/cpm` so you can steer the simulated counter from a browser or script. This is useful for exercising downstream integrations (MQTT, `/json`, the display, alert thresholds, dashboards) without needing a radiation source.

```
GET /cpm?v=<target_cpm>
```

| Parameter | Meaning |
|---|---|
| `v` | Target CPM, up to two decimals (`0.4`, `2.25`). Values ≤ 0 are ignored. |

The internal test counter retargets to generate pulses at the given rate (Poisson-distributed for pulse-type test builds). Response body is `OK` on success.

Example - set target to 150 CPM:

```
curl http://192.168.1.100/cpm?v=150
```

The endpoint is absent from non-test builds.

## Emulation and Communication

In these test build modes, you can connect the `TXPIN` (transmit pin) of one ESPGeiger device to the `RXPIN` (receive pin) of another ESPGeiger device, either the same unit or a different one. This setup allows you to create a closed-loop testing environment, mimicking real-world Geiger counter communication scenarios.

### TestPulse to esp8266_pulse cross-device setup

To sanity-check the end-to-end count pipeline, wire a `*_testpulse` device's TX pin (default GPIO 12 on ESP8266, configurable via the Input preferences) to an `esp8266_pulse` device's RX pin (default GPIO 13) and share GND between the two boards. Only the `esp8266_pulse` device posts (test builds never upload); the two CPM readings should agree within Poisson noise.

Notes:

- Idle line level is LOW; each simulated count is a ~500µs HIGH pulse. The receiver counts on the falling edge at pulse end. This is inverted-polarity from a real Geiger tube (idles HIGH, pulses LOW) but the count is the same.
- `GEIGER_COUNT_TXPULSE` is set on `esp8266_testpulse`, `esp32_testpulseint` and the ESPGeiger Lite/Log TX test builds, so the transmitting device also counts its own outgoing pulses internally. On a bridged TX-RX of the *same* device this would double-count except that the receiver-side `debounce` filter (default 200µs) drops the duplicate edge that arrives immediately after.

### Pushing the rate ceiling

Default settings give a practical ceiling of roughly 120k CPM on both sides:

- TX side: `pulse_width_us` pref sets the simulated pulse high-time (default 500µs). Below the pulse width, the Poisson inter-arrival sampler saturates rather than producing overlapping pulses - the long-run rate is Poisson-correct up to that floor, then plateaus.
- RX side: `debounce` pref discards edges arriving closer than its value (default 200µs).

To stress-test beyond 120k CPM:

1. Lower `pulse_width_us` on the transmitting device (e.g. 100µs gives a ~600k CPM ceiling).
2. Lower `debounce` on the receiving device to match or beat the new pulse cadence.
3. Optionally set `GEIGER_TEST_FIXEDCPM`, or pin the rate: `GET /cpm?v=250` (two decimals allowed) or the console command `target 250`. The rotation stops until the next restart, so you're testing a specific rate rather than the rotating 30/60/100/120.

The `*_testpulseint` variant uses a deterministic PWM (not Poisson) and scales cleanly to ~500k CPM without these knobs - useful when the goal is "does the counter keep up?" rather than "does the statistics look right?".

### Test build variants at a glance

| Build | Counting mechanism | Statistics | Max practical CPM |
|---|---|---|---|
| `*_test` | Poisson ISR, no GPIO | Real Poisson | ~120k (debounce auto-zeroed on this variant) |
| `*_testpulse` | Poisson ISR + real GPIO pulses | Real Poisson | ~120k default, higher with `pulse_width_us` lowered |
| `*_testpulseint` | Uniform PWM | Deterministic (not Poisson) | 500k+ |
| `*_testserial` | Per-second integer Poisson sampler + serial protocol | Real Poisson | not physically bounded |

### TestSerial TX↔RX self-loopback is limited to 9600-baud protocols

Bridging TX to RX on the same `*_testserial` device for a self-loopback sanity check works cleanly for **GC10** and **MightyOhm** (both 9600 baud) - you'll see matching `TestSerial TX:` and `TestSerial RX:` lines in the log as the codec round-trips.

For **GC10Next** and **ESPGeiger** (both 115200 baud) the self-loopback is unreliable. `EspSoftwareSerial` bit-banging *both* directions on one chip at 115200 (8.7µs per bit) collides with WiFi / MQTT / loop() CPU work, so the frames corrupt in transit and the parser rejects them. `TestSerial TX:` still shows the correct outgoing line, but no matching `TestSerial RX:` line appears.

This is a SoftwareSerial limitation, not a codec bug - the same `SerialFormat::parse_cpm` round-trips cleanly at 9600, so we know the format/parse pair is symmetric by construction. Real hardware counters emitting to our SoftwareSerial RX at 115200 work fine because their hardware UART has precise bit timing; only the self-loopback scenario hits the limit.

To validate the 115200 path specifically, either run TestSerial on one ESP8266 wired to a *second* ESP8266 running real `GeigerSerial`, or trust the 9600 round-trip as evidence of codec correctness.

_Note_: No values are submitted to public services with Test builds.

## Tick Profiling

For diagnosing performance issues in the 1Hz tick callback, add `-DTICK_PROFILE` to `build_flags` in your environment config. Once per minute the device logs a breakdown of where time is spent:

```
Tick profile: total=425 ctr=230 wifi=109 lps=58733 free=24120 min_free=22304 frag=12%
```

- `total` - worst single tick duration in the last 60 seconds (us)
- `ctr` - max time in the app's once a second work (the counter tick)
- `wifi` - max time in the WiFi tracking block
- `lps` - loop iterations per second, averaged (steady-state health indicator)
- `free` - free heap now (bytes)
- `min_free` - lowest free heap seen in the last 60 seconds
- `frag` - heap fragmentation

Zero overhead when the flag is not defined - all instrumentation compiles out.