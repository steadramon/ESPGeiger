---
layout: page
title: Update from the Command Line
permalink: /dev/ota-commands
nav_order: 80
parent: Testing & Development
---

# Update from the Command Line

The [Update page](/install/ota) is the usual way to put new firmware on a device. These two commands do the same from a shell.

## Via curl (web `/update`)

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

## Via espota.py (ArduinoOTA)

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
