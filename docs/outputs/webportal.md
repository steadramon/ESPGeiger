---
layout: page
title: Web Portal
permalink: /output/webportal
parent: Outputs
nav_order: 1
---

# Web Portal

ESPGeiger comes with a built-in Web Portal that lets you configure your device and view the live readings and status output from your laptop or mobile device.

![Img](../img/ESPGeiger-anim.gif)

## Configuring your device

The main page has buttons to reach each area of configuration:

* **Config** - all general device and output settings. See the [Configuration reference](/configuration) for the full list of options, value ranges and defaults.
* **Network Config** - Wi-Fi, static IP, time zone and NTP server. See [/network page](#network-page) and [Time and NTP](/configuration/ntp).
* **HV Config** - high-voltage tuning on ESPGeiger-HW, ESPGeiger-HW32 and the `*_hv` builds. See [HV Configuration](/configuration/hv).

## Live blip indicator on `/status`

The coloured dot next to the CPM reading on the `/status` page is a synchronised mirror of the [NeoPixel output](/output/neopixel) - it flashes at a rate proportional to the CPM-vs-CPM5 ratio and changes colour based on a Poisson z-score against the 5-minute baseline. See the [NeoPixel page](/output/neopixel#how-the-trend-colour-and-flash-rate-are-derived-modes-3-and-4) for the colour table and full derivation.

It's an "activity trend" indicator rather than a per-click visualization. For per-click visual feedback, see the blip LED on supported builds. On the page the dot flashes at most 3 times a second, in colour-blind safe shades of the same colours. On the graph CPM5 and CPM15 are dashed.

While CPM is over the warning or alert level, `/status` shows "Warning level reached" or "Alert level reached" under the graph. Screen readers announce it once, when the level changes.

If the device stops replying, `/status` shows "Not updating - no reply from the device." and the dot and the browser clicks stop until it answers again. `/hv` shows "(not updating)" next to the target.

## Console log

The Status page includes a live console tail of the device's log. Timestamps follow two formats:

* `HH:MM:SS` - wall-clock time (device has synced to NTP and applied its configured timezone). The web UI converts these to your browser's local timezone so they line up with the graph.
* `HH:MM:SS*` - uptime since boot. The trailing asterisk signals that NTP hasn't synced yet; the time is not wall-clock and the browser should not timezone-shift it. Once NTP syncs, new lines appear without the asterisk.

In [offline mode](/configuration/offlinemode) there is no wall-clock and no asterisk - timestamps are plain uptime. The web portal itself isn't reachable when WiFi is disabled, but the same format appears on the serial console.

## Pages and endpoints

The full list of paths is in [Endpoint list](/dev/http-endpoints#endpoint-list) in the developer docs. The `/info` and `/network` pages are described here.

### `/info` page

Human-readable HTML report grouped into expandable sections. Useful as the first stop when raising a support issue or debugging odd behaviour.

| Section | Contents |
|---|---|
| System | Health (`ok` or what is wrong right now; what was on since boot is in `/about`), uptime, where the time came from (NTP, an RTC chip, kept over a restart on ESP32, or not set; an ESP8266 loses it on a restart), chip ID, free memory, firmware size and the room for it, file space, flash wear, chip temperature (ESP32-C3, S2 and S3), restart reason. After a crash it adds the exception cause, PC and fault address, the extra registers and the saved stack: on ESP8266 only the code addresses in it, on ESP32 the backtrace, on ESP32-C3 the raw stack (with mcause and mtval); a Crashed in row names the module that was running. On ESP8266 an abort, an out of memory and a stack smash each have their own restart reason, and a soft watchdog shows its PC. A crash dump cut short by the reset shows as damaged. Rows that only matter when something's wrong show only then: safe mode, crash boots in a row, a flash size that doesn't match the chip, a web password restored from backup. |
| WiFi | Network and channel, signal (RSSI in dBm, with excellent / good / fair / weak), how long ago an output last got a send through (only with an output on), IP, hostname, MAC, DNS. The hotspot's SSID, IP and MAC while it's running. |
| About | Version (with the git hash and build date), build environment, Geiger model and (ESPGeiger-HW32) the board, `HW32 Proto` or `HW32 v1`. |

The chip, flash, core/SDK and WiFi radio details, stack headroom and feature flags are in `/about`, the module list in `/ps`.

For machine-readable equivalents see `/json` (live data) and `/about` (static identity).

### `/network` page

WiFi + IP + NTP configuration, all on a single page. Reachable from the home page or directly via `/network`.

| Setting | Notes |
|---|---|
| **Network** dropdown | Live-scanned list of nearby SSIDs. The **Rescan** button re-runs a fresh scan. |
| **SSID** | Manual SSID entry. Blank keeps the current network and its password (useful when only changing the IP settings). To change the password, enter the SSID again. |
| **Password** | WPA2 password, 8-63 characters or a 64 hex digit key. Blank for open networks. Anything else is refused with an error. |
| **Use static IP** | Toggle under **Network (advanced)**. When unchecked the device gets its address by DHCP. When checked the four IP fields below take effect after a restart. |
| **IP address / Gateway / Subnet mask** | IPv4 fields with client-side validation. Server re-validates at boot; invalid combinations fall back to DHCP. On the first boot after a change the device also checks it can look up the NTP server name (the default NTP host if the NTP server is an IP address). If that fails it puts the previous IP settings back and restarts. |
| **DNS server** | Optional. If blank, the gateway is used. |
| **Time / NTP** | Lazy-loaded section: timezone picker (with a **Detect** button that takes your browser's timezone) and NTP server. Pulls a ~4 KB JS payload only when expanded. |
| **Erase WiFi** | Under **Advanced**. Wipes saved credentials and the static IP settings, and restarts into the setup portal. Useful when no hardware reset button is available. |

After **Save and restart**, the device tries the new credentials. If the new network is unreachable, the previous one is restored automatically after about a minute; if that fails too, that boot opens the setup portal. Hotspot mode saves the same way and turns the hotspot off. When the new network fails, the setup portal, or this page once back on the previous network, shows a **Last try** line that says why.
