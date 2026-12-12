---
layout: page
title: Linux
permalink: /install/linux
nav_order: 5
parent: Getting started
---

# Linux

ESPGeiger also builds as a program for a Raspberry Pi or any Linux host. It has the web pages, MQTT, Home Assistant and the uploads of the chip builds. There is no download yet: you build it from source with [PlatformIO](/dev/platformio).

One program does all three inputs. You choose the input in the settings, it is not a different build.

## Build

```
pio run -c linux.ini -e linux
```

The program is left in `.pio/build/linux/`.

## Run

```
<program> --data-dir /var/lib/espgeiger --port 8080
```

* `--data-dir` is where the settings, the station key and the station's id are kept. The default is `/var/lib/espgeiger`, and only root can normally write there.
* The web pages answer on every address, port `8080`, until `--bind` and `--port` say otherwise. While there is no web password only this host and its LAN are served (10.x, 172.16-31.x, 192.168.x, 169.254.x and 127.x); anyone else is refused. Set a web password to serve other addresses, and before putting a reverse proxy on this host in front: its visitors arrive as 127.0.0.1.
* `--quiet` stops the status line the program prints every minute.
* A restart from the web page ends the program with exit code 3, and a web port that is already taken with exit code 4. Run it from systemd with `Restart=always` or similar to have it come back.
* There is no WiFi setup, no setup portal and no NTP: the network and the clock are the host's. The Time page sets the timezone. Updates are a new build; there is no Update page.
* There is no LED, no Serial out and no Arduino OTA.

## Choose the input

A new data dir has no input chosen. Nothing is counted and nothing is sent to the ESPGeiger Stations map until one is. Open **Input** in the menu (Config, Input tab) and pick one, then restart. The Info page shows what runs.

| Input | What it counts |
|---|---|
| Serial | A counter on a serial port, see [Serial Counters](/hardware/serial). The type is GQ GMC unless you change Serial type |
| UDP receiver | Counts sent by other stations, as the UDP receiver builds |
| GPIO line | One line of a gpiochip, counted from the kernel's edge times (Linux 5.10 or newer) |

On a first start the options below fill the Input tab for you. An option only fills a row that is still empty. After that the settings rule.

| Option | Fills |
|---|---|
| `--geiger-input serial`, `udp` or `gpio` | Input |
| `--geiger-tty PATH` | Serial port, and Input = Serial while none is chosen |
| `--geiger-baud N` | Baud |
| `--geiger-serial-type NAME` | Serial type: `gc10`, `gc10nx`, `mightyohm`, `espgeiger`, `template` or `gmc` |
| `--geiger-gpio LINE` | GPIO line, and Input = GPIO line while none is chosen. `--gpio-chip`, `--gpio-edge` and `--gpio-pull` fill the rest |

Changing the input takes a restart. Home Assistant keeps the entities the old input made: delete them there.

### Serial port

Name the port in the Serial port row, or with `--geiger-tty`. The row takes names under `/dev/serial/by-id/`, which stay the same when the adapter is plugged into another socket. Any other path, such as `/dev/ttyUSB0`, goes in `--geiger-tty`.

The program opens a real port for itself alone while it has it. Another program that opens it the same way gets "busy"; one that does not is not noticed.

Left blank, the Serial port row uses the port udev has linked in `/dev/espgeiger/`, if there is exactly one. A rule that links a CH340 adapter (USB id `1a86:7523`, the one GQ GMC units use):

```
SUBSYSTEM=="tty", ATTRS{idVendor}=="1a86", ATTRS{idProduct}=="7523", SYMLINK+="espgeiger/%k"
```

Put it in `/etc/udev/rules.d/`, plug the counter in again and the link is there. With no link, or more than one, the Info page says so and you set the port by hand.

With nothing chosen, one port in `/dev/espgeiger/` and a data dir that has never tried, the program asks that port once for its version (`<GETVER>>`, at 115200 and then 57600) and sends nothing else. A GQ GMC answers, so Serial, the GMC type and the port are saved and the program restarts. Anything else, or silence, changes nothing and it does not try again. Plug the counter in before the first start. If the host has other CH340 boards, such as an Arduino, choose the input by hand first: any choice skips the question. On Ubuntu, `brltty` can take CH340 adapters; remove it if the port never appears.

A GMC counter that runs at another speed than 115200 needs the Baud row (advanced). See [GQ GMC Counters](/hardware/serial#gq-gmc-counters) for the unit's own settings.

### GPIO line

GPIO line is a BCM number on a Pi, -1 = off. GPIO chip, edge and pull are in the same section. A blank GPIO chip is a Pi's own, else the first gpiochip.
