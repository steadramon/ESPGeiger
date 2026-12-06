---
layout: page
title: Linux
permalink: /install/linux
nav_order: 5
parent: Getting started
---

# Linux

ESPGeiger also builds as a program for a Raspberry Pi or any Linux host. It has the web pages, MQTT, Home Assistant and the uploads of the chip builds. There is no download yet: you build it from source with [PlatformIO](/dev/platformio).

One environment per input, from `linux.ini`:

| Environment | Input |
|---|---|
| `linux_serial` | A serial counter on a tty, see [Serial Counters](/hardware/serial) |
| `linux_gmc` | A GQ GMC counter on a tty, see [GQ GMC Counters](/hardware/serial#gq-gmc-counters) |
| `linux_gpio` | One line of a gpiochip, counted from the kernel's edge times (Linux 5.10 or newer) |
| `linux_udp` | Counts sent by other stations, as the UDP receiver builds |

Build one and the program is left as `.pio/build/<environment>/program`:

```
pio run -c linux.ini -e linux_gmc
```

Run it with a folder for its settings and keys:

```
./.pio/build/linux_gmc/program --data-dir /var/lib/espgeiger --bind 0.0.0.0 --port 8080 --geiger-tty /dev/ttyUSB0
```

* `--data-dir` is where the settings, the station key and the station's id are kept. It is `/var/lib/espgeiger` unless you give another folder, and only root can normally write there.
* The web pages answer on `127.0.0.1`, port `8080`, until `--bind` and `--port` say otherwise. Anyone who can reach the address can open the pages, so set a web password first.
* `--geiger-tty` and `--geiger-baud` give the serial port and its speed. `--geiger-gpio LINE` gives the GPIO line, with `--gpio-chip`, `--gpio-edge` and `--gpio-pull` for the rest.
* `--quiet` stops the status line the program prints every minute.
* A restart from the web page ends the program with exit code 3, and a web port that is already taken with exit code 4. Run it from systemd with `Restart=always` or similar to have it come back.
* There is no WiFi setup, no setup portal and no NTP: the network and the clock are the host's.
