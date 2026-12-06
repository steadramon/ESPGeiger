---
layout: page
title: OTA (Firmware Update)
permalink: /install/ota
nav_order: 30
parent: Install
---

# OTA Firmware Update

Once ESPGeiger is installed on a device, future updates are done over Wi-Fi
from your browser. No USB cable, no toolchain, no command line.

If you've never flashed the device before, use the [Web Installer](/install/webinstall)
instead - OTA only works on a device that's already connected to your Wi-Fi
and reachable on your network.

Set a [web password](/install/setup) first: without one, anyone on your network can flash the device, and an uploaded file is not checked for who made it.

## Update from the Update page

The **Update** page opens with a **Firmware** box: the build you run and its channel (stable, or preview on a release candidate), the latest version the update server has for this build, and when the last check was. **Check now** asks again. The device also checks by itself, the first time within 30 minutes of starting and then every 12 hours. It asks `fw.espgeiger.com` over plain HTTP for a short list for its own build. The list and the image are signed, and the device installs only an image that matches both.

When a newer version is open for this board, an **Install** button appears. New versions open for boards in stages over a number of days, each board at its own time. Until then the box says when it opens for this board, and **Install ... now anyway** goes sooner. With no clock set it can't say when, and offers the same button. Nothing new is offered in [safe mode](/configuration/safemode).

Install downloads the image, writes it as an upload does and restarts the device by itself. A progress bar shows the download. A new firmware, from here or from an upload, gets three boots to run for 10 minutes. If it can't, the device goes back to the firmware it had before, and the log says `Update: rolled back from ...`. Automatic install skips a version that failed this way.

A version can be withdrawn or recalled by the server. A withdrawn version shows a **Go back** button. A device that runs a recalled one goes back to the previous firmware by itself, in the install hours below, whatever the automatic setting.

### Automatic install

**Install updates automatically** is in the **Firmware update** box on Config, System. It is on for a new install and off on a device that already had settings, so an update to 0.15 leaves it as it was. It installs only between **Install window opens** and **Install window closes**, in the device's own time (the time zone on the Network Config page), 2 to 5 by default. Each device takes its own minute in the window and tries a version once per window. With no clock set it waits.

## Manual update

### 1. Download the firmware

Grab the latest `.bin` file for your board from the
[GitHub Releases page](https://github.com/steadramon/ESPGeiger/releases).

Every release includes one `.bin` per build variant. The filename tells you
which one you need - **it must match the variant you originally installed**.
For example:

- `esp8266_pulse-firmware.v1.2.3.bin` - ESP8266 with a pulse-output tube
- `esp8266_serial-firmware.v1.2.3.bin` - ESP8266 with a serial-output counter (GC10, MightyOhm, ...)
- `espgeigerhw-firmware.v1.2.3.bin` - ESPGeiger-HW board
- `espgeigerlog-firmware.v1.2.3.bin` - ESPGeiger Log with a pulse tube
- ...etc

ESP32 builds also have a `-firmware_merged` file. That is the full image for
a USB install; for OTA use the plain `-firmware` file.

Not sure which one you're running? The **Info** page shows it in the **Build** row - match that.

> ⚠️ Flashing the wrong variant will either refuse to boot or boot with the
> wrong hardware assumptions (wrong pins, wrong counter type). If this
> happens, recover with the [Web Installer](/install/webinstall) over USB.

### 2. Open the device's web portal

In a browser, go to your device's address. Either:

- `http://<ip-address>` - e.g. `http://192.168.1.167` (find it in your router's DHCP list), **or**
- `http://<hostname>.local` - e.g. `http://ESPGeiger-abcdef.local`

### 3. Click **Update** on the main menu

From the main portal page, click the **Update** button. This takes you to
the firmware upload page.

### 4. Choose the `.bin` file

Click **Browse...** and pick the `.bin` you downloaded in step 1.

The page checks the file before upload. **Looks compatible** means the file
names the build you run; a **Warning** means it doesn't, and you can still
upload if you are sure. A `_no_pcnt` device also accepts the plain
`_pulse` file (see [Build Targets](/install/buildtargets#pulse)).

Boards that drive the tube's high voltage (`espgeigerhw`,
`esp32_hv`, `esp8266_hv`, `esp8266oled_hv`) only take their own build:
another build would leave the HV pin floating or drive it wrong, so the page
says **Refused** and the device turns it down too. To move such a board to
another build on purpose (e.g. `esp8266_hv` to `esp8266oled_hv`), post it
with `?any=1`:

```
curl --data-binary @firmware.bin -H "Content-Type: application/octet-stream" "http://<device>/update?any=1"
```

Add `-u admin:<password>` if the portal has one. In [safe mode](/configuration/safemode) the Update page has an **Another build (an older firmware)** tick box that does the same. USB flashing always works.

### 5. Click **Upload**

Click **Upload**. The button stays greyed until a file is chosen. The device:

- Shows *"Update in progress..."* on its OLED (if fitted)
- Stops all regular activity (MQTT publishes, WebAPI posts, serial output)
  to avoid interfering with the flash write
- Receives the new firmware, writes it, verifies it and restarts

Total time is typically **15-30 seconds** depending on your Wi-Fi. Don't
close the browser tab until the upload bar finishes.

## After the update

The device restarts into the new firmware. Wait about 10 seconds (20 on an ESP8266, which copies the new image over at boot), the
page should refresh. The version on the **Info** page should show the
new release tag.

Your settings (Wi-Fi credentials, MQTT config, tube ratio, etc.) survive
the update - only the firmware code is replaced.

After an update, if a device with an OLED cannot join its Wi-Fi when it starts, the setup network it opens is locked with a code shown on its screen (or with the web password, if one of 8 or more characters is set), see [Setup code](/install/setup#setup-code). To keep that network open, turn off **Hotspot code** under System.

## ESP32 4 MB table move

Older ESP32 and ESP32-C3 boards make more room for future firmware once,
about an hour after updating to 0.14. They restart twice and keep all
their settings. There's nothing to do.

0.15 needs that move done: the **Firmware** row on the **Info** page must end
in *of 1920 KB*. A board still on *of 1280 KB* turns 0.15 down without writing
anything; update it to 0.14 first and give it the hour, or install 0.15 with
the [Web Installer](/install/webinstall).

## If it fails

- **"Update failed"** with a tiny bar - the device recovers automatically,
  you'll still be able to reach the portal on the old firmware. Try again.
- **Device unreachable after update** - usually the wrong `.bin` variant.
  See the warning in step 1. Recover with the Web Installer over USB.
- **Upload stalls partway** - usually Wi-Fi instability. Move closer to the
  router or use a wired-closer AP and retry.
- **"Update failed: table move not done"** - an ESP32 is in the middle of its
  [table move](#esp32-4-mb-table-move). Try again in a minute.

## Advanced: command-line OTA

### Via curl (web `/update`)

`/update` reads the raw firmware as the request body (not a multipart
upload). Send it with `--data-binary` so curl doesn't wrap the bytes in a
multipart envelope:

```
curl --data-binary @esp8266_pulse-firmware.v1.2.3.bin \
  -H "Content-Type: application/octet-stream" \
  http://192.168.1.167/update
```

> Don't use `-F image=@file` - that posts a `multipart/form-data` envelope
> and the device sees the boundary dashes (`----...`) as the first bytes,
> reads them as the entry-address and refuses the upload as
> wrong-platform (`entry=0x2d2d2d2d`).

If you've set a web password under **Config -> System -> Web password**,
include Basic Auth:

```
curl -u admin:<password> --data-binary @esp8266_pulse-firmware.v1.2.3.bin \
  -H "Content-Type: application/octet-stream" \
  http://192.168.1.167/update
```

The response body is the same status text the browser would show. The
device rejects wrong-platform binaries server-side (entry-address check),
so an ESP32 `.bin` sent at an ESP8266 device aborts before any flash
writes happen.

### Via espota.py (ArduinoOTA)

A separate path that doesn't go through the web stack. `espota.py` ships
with the Arduino ESP core. It's off by default: tick **Arduino OTA** under
System, Advanced, and restart. ESP8266 builds then listen on port 8266, ESP32
builds (including C3 and S3) on port 3232:

```
python espota.py -i 192.168.1.167 -p 8266 -f esp8266_pulse-firmware.v1.2.3.bin
```

If you've set a web password, ArduinoOTA uses it too. Add it with `-a`:

```
python espota.py -i 192.168.1.167 -p 8266 -a <password> -f esp8266_pulse-firmware.v1.2.3.bin
```

Without it the upload fails with an auth error. ArduinoOTA only reads the
password at boot, so after changing the web password restart the device
before using the new one with espota.

Useful if the web stack is wedged but ArduinoOTA is still alive.
