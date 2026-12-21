[![Build](https://github.com/steadramon/ESPGeiger/actions/workflows/build.yml/badge.svg?branch=main)](https://github.com/steadramon/ESPGeiger/actions/workflows/build.yml) [![Issues](https://img.shields.io/github/issues/steadramon/ESPGeiger)](https://github.com/steadramon/ESPGeiger/issues) [![Stars](https://img.shields.io/github/stars/steadramon/ESPGeiger)](https://github.com/steadramon/ESPGeiger/stargazers)

# <img src="https://raw.githubusercontent.com/steadramon/ESPGeiger/main/docs/favicon.svg" width="30px"/> ESPGeiger

ESPGeiger is open-source firmware that turns an ESP8266 or ESP32 into a networked Geiger counter. It reads counters with a pulse or a serial output, shows CPM and uSv/h on its own web page with 24 hours of history, and sends the readings to MQTT, Home Assistant, Radmon.org, GMCMAP, ThingSpeak, a webhook of your own and more. It also builds as a program for a Raspberry Pi or any Linux host.

<img src="https://raw.githubusercontent.com/steadramon/ESPGeiger/main/docs/hardware/img/ESPGeigerLog.png" width="50%"/>
<img src="https://raw.githubusercontent.com/steadramon/ESPGeiger/main/docs/img/statuspage.png" width="50%"/>

## Install

The web installer flashes a board from Chrome or Edge over USB, with no compiler: **[install.espgeiger.com](https://install.espgeiger.com)**.

[Getting started](https://docs.espgeiger.com/install) walks through it in five steps, from choosing a board to picking outputs.

The Linux program is a `.deb` for Debian 12 and newer (amd64 and arm64) on the [releases page](https://github.com/steadramon/ESPGeiger/releases), see [Linux](https://docs.espgeiger.com/install/linux).

ESPGeiger is made for a local network. Do not port-forward it to the internet. See [Network and security](https://docs.espgeiger.com/install/setup#network-and-security).

## Updating

The Update page on the device checks for a new version and installs it, or takes a `.bin` you upload. See [OTA](https://docs.espgeiger.com/install/ota).

## Documentation

Everything else is at **[docs.espgeiger.com](https://docs.espgeiger.com/)**: [supported counters and kits](https://docs.espgeiger.com/hardware), [settings](https://docs.espgeiger.com/configuration), [outputs](https://docs.espgeiger.com/output) and [troubleshooting](https://docs.espgeiger.com/troubleshooting). To build the firmware yourself, see [Platform.io Build](https://docs.espgeiger.com/dev/platformio).

A counter that is not listed may still work if it sends its CPM in a line. If you have one, please [raise an issue](https://github.com/steadramon/ESPGeiger/issues).

## Contributions

Contributions are welcome - please feel free to raise a Pull Request or open an issue.

## Thanks 🙏

Supporting libraries:
- [ArduinoJson](https://github.com/bblanchon/ArduinoJson)
- [U8g2](https://github.com/olikraus/u8g2)
- [NeoPixelBus](https://github.com/Makuna/NeoPixelBus)
- [EspSoftwareSerial](https://github.com/plerup/espsoftwareserial)
- [SdFat](https://github.com/greiman/SdFat)
- [micro-ecc](https://github.com/kmackay/micro-ecc)
- [Improv sdk-cpp](https://github.com/improv-wifi/sdk-cpp) (WiFi setup over USB)
- [CircularBuffer](https://github.com/rlogiacco/CircularBuffer)
- [base64_arduino](https://github.com/Densaugeo/base64_arduino) (basis for the bundled EGBase64)
- [ESPNtpClient](https://github.com/gmag11/ESPNtpClient) (uptime tracking, now inlined)

Earlier versions used:
- [AsyncTCP](https://github.com/ESP32Async/AsyncTCP) / [ESPAsyncTCP](https://github.com/ESP32Async/ESPAsyncTCP)
- [async-mqtt-client](https://github.com/marvinroger/async-mqtt-client)
- [AsyncHTTPRequest_Generic](https://github.com/khoih-prog/AsyncHTTPRequest_Generic)
- [JLed](https://github.com/jandelgado/jled)

Inspiration:
- [OpenMQTTGateway](https://github.com/1technophile/OpenMQTTGateway)
- [tinyGS](https://github.com/G4lile0/tinyGS/)
- [FreqCountESP](https://github.com/kapraran/FreqCountESP)

With thanks to:
- [Mr Blinky](https://www.blinkyslab.co.uk/) - feedback, inspiration and support
- [Jander](https://r.jander.me.uk/) - tall robot guy
