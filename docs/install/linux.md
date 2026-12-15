---
layout: page
title: Linux
permalink: /install/linux
nav_order: 5
parent: Getting started
---

# Linux

<img src="img/linux.png" alt="" width="128" align="right">

ESPGeiger also builds as a program for a Raspberry Pi or any Linux host. It has the web pages, MQTT, Home Assistant and the uploads of the chip builds. It comes as a `.deb` package for Debian, or you build it from source with [PlatformIO](/dev/platformio).

One program does all three inputs. You choose the input in the settings, it is not a different build.

## Install

The package is for Debian 12 and newer, and for distributions based on it, such as the 64-bit Raspberry Pi OS. There is one for `amd64` (`uname -m` says `x86_64`) and one for `arm64` (`aarch64`). A 32-bit system has no package.

Download `espgeiger_<version>_amd64.deb` or `espgeiger_<version>_arm64.deb` of the newest release from the [GitHub Releases page](https://github.com/steadramon/ESPGeiger/releases), then install it from the folder it is in:

```
sudo apt install ./espgeiger_<version>_arm64.deb
```

The install asks which input this station has: GMC on USB, Serial, GPIO line, UDP receiver or Not now. A GQ GMC counter that is plugged in is offered first. Serial also asks for the [serial type](/hardware/serial), GMC unless you change it, and the port, from those plugged in (Not now leaves it to the [Serial port](#serial-port) row). GPIO line asks for the line number. Then it asks for the web port, `8080` unless you change it. Without a terminal there are no questions: no input is chosen and the port is `8080`. `sudo dpkg-reconfigure espgeiger` asks them again. The input answers only fill settings that are still empty, as the [options](#choose-the-input) do: after that, change them on the web page. Nothing is counted and nothing is sent until an input is chosen, here or on the web page.

The package:

* installs the program as `/usr/bin/espgeiger` and a systemd service named `espgeiger`
* adds a system user `espgeiger`, in the groups `dialout` and `gpio`, which the service runs as
* keeps the settings, the station key and the station's id in `/var/lib/espgeiger`
* adds a udev rule that links a CH340 adapter (a GQ GMC's) in `/dev/espgeiger/`, see [Serial port](#serial-port)
* loads the USB serial drivers (`usbserial`, `cdc_acm`) at boot, so a counter plugged in after the service started can be opened

The service starts at once and again at every boot. Open `http://<host>:8080` in a browser on the same network, or `http://127.0.0.1:8080` on the host itself (with the port you gave), and set a web password. The web pages are served to this host and its LAN until a password is set, see [Run](#run). The service can open USB serial ports (`ttyUSB`, `ttyACM`), a Pi's own header UART (`/dev/serial0`) and gpiochips, and nothing else in `/dev`. For the header UART, turn the serial console off and the serial port on in `raspi-config`.

```
systemctl status espgeiger
journalctl -u espgeiger -f
sudo systemctl restart espgeiger
```

To update, install the newer `.deb` the same way. The settings stay and the service restarts. There is no Update page.

```
sudo apt remove espgeiger
sudo apt purge espgeiger
```

`remove` stops the service and keeps the settings. `purge` also deletes `/var/lib/espgeiger`, with the station key and id. The `espgeiger` user stays.

## Build

```
pio run -c linux.ini -e linux
```

The program is left in `.pio/build/linux/`.

## Run

```
<program> --data-dir /var/lib/espgeiger --port 8080
```

* `--data-dir` is where the settings, the station key and the station's id are kept. The default is `/var/lib/espgeiger`, and only root can normally write there. The package's service uses it as the `espgeiger` user.
* The web pages answer on every address, port `8080`, until `--bind` and `--port` say otherwise. While there is no web password only this host and its LAN are served (10.x, 172.16-31.x, 192.168.x, 169.254.x and 127.x); anyone else is refused. Set a web password to serve other addresses, and before putting a reverse proxy on this host in front: its visitors arrive as 127.0.0.1. A proxy that passes on its own host name gets 403 from the [origin check](/configuration/configuration#system-settings): turn it off with `set sys.origin 0` in the web console.
* `--quiet` stops the status line the program prints every minute.
* A restart from the web page ends the program with exit code 3, a web port it can't listen on (already taken, or under 1024, see [Port 80](#port-80)) with exit code 4, and a data dir it can't use (another copy has it, or other users can write to it) with exit code 5. The package's service brings it back after 3 and leaves it stopped after 4 and 5. If you start it from systemd yourself, use the same: `Restart=on-failure` and `RestartPreventExitStatus=4 5`.
* There is no WiFi setup, no setup portal and no NTP: the network and the clock are the host's. The Time page sets the timezone. Updates are a new build; there is no Update page.
* There is no LED, no Serial out and no Arduino OTA.

### Port 80

Answer `80` to the install's port question, or run `sudo dpkg-reconfigure espgeiger`. The pages are then at `http://<host>/`. The package gives the service the one right it needs for a port under 1024, the rest of its limits stay as they are.

Run as another user, the program can't listen on a port under 1024: `--port 80` alone stops it with exit code 4, and the log says `Permission denied (a port under 1024 needs CAP_NET_BIND_SERVICE)`. In your own systemd unit:

```
[Service]
AmbientCapabilities=CAP_NET_BIND_SERVICE
CapabilityBoundingSet=CAP_NET_BIND_SERVICE
```

## Choose the input

A new data dir has no input chosen. Nothing is counted and nothing is sent to the ESPGeiger Stations map until one is. Open **Config**, the **Input** tab, and pick one, then restart. The Info page shows what runs.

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

Name the port in the Serial port row, or with `--geiger-tty`. The row takes the whole path of a name under `/dev/serial/by-id/`, which stays the same when the adapter is plugged into another socket. Any other path, such as `/dev/ttyUSB0` or a Pi's `/dev/serial0`, goes in `--geiger-tty`.

The package's service reads its options from `ESPGEIGER_ARGS`. To add one, run `sudo systemctl edit espgeiger` and write:

```
[Service]
Environment="ESPGEIGER_ARGS=--geiger-input serial --geiger-tty /dev/serial0"
```

This takes the place of the answer the install saved, and stays when the package is upgraded or reconfigured.

The program opens a real port for itself alone while it has it. Another program that opens it the same way gets "busy"; one that does not is not noticed.

Left blank, the Serial port row uses the port udev has linked in `/dev/espgeiger/`, if there is exactly one. It looks again every second while there is none, so the counter can be plugged in after the start, and a counter pulled out and plugged back in is opened again. A rule that links a CH340 adapter (USB id `1a86:7523`, the one GQ GMC units use):

```
SUBSYSTEM=="tty", ATTRS{idVendor}=="1a86", ATTRS{idProduct}=="7523", SYMLINK+="espgeiger/%k"
```

The package has this rule. Without it, put it in `/etc/udev/rules.d/`, plug the counter in again and the link is there. The Info page says when there is no link yet. With more than one, nothing is opened until you set the port by hand.

With nothing chosen, one port in `/dev/espgeiger/` and a data dir that has never tried, the program asks that port once for its version (`<GETVER>>`, at 115200 and then 57600) and sends nothing else. A GQ GMC answers, so Serial, the GMC type and the port are saved and the program restarts. Anything else, or silence, changes nothing and it does not try again. Plug the counter in before the first start. If the host has other CH340 boards, such as an Arduino, choose the input by hand first: any choice skips the question. On Ubuntu, `brltty` can take CH340 adapters; remove it if the port never appears.

A GMC counter that runs at another speed than 115200 needs the Baud row (advanced). See [GQ GMC Counters](/hardware/serial#gq-gmc-counters) for the unit's own settings.

### GPIO line

GPIO line is a BCM number on a Pi, -1 = off. GPIO chip, edge and pull are in the same section. A blank GPIO chip is a Pi's own, else the first gpiochip.
