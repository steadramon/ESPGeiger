---
layout: page
title: Flash and connect
permalink: /install/flash
nav_order: 1
parent: Getting started
---

# Flash and connect

Step 2 of [Getting started](/install). The first flash goes over USB. After that the device joins your WiFi and updates itself over the network.

## Flash

The web installer at [install.espgeiger.com](https://install.espgeiger.com) flashes the board from the browser. It needs the PC or Mac version of Chrome or Edge. If your board is not detected, the installer page offers some guidance on drivers.

1. Plug the board into your computer. An ESP32-S2 goes into download mode by hand for its first flash: hold **0**, tap **RST**, let go of **0**.
2. Choose the type. Pulse suits most counters, Serial suits serial counters, Hardware holds ESPGeiger-HW and CAJOE-IOT GM, and ESPGeiger Log has its own entry (direct links: [ESPGeiger-HW](https://install.espgeiger.com?board=espgeigerhw), [ESPGeiger Log](https://install.espgeiger.com?board=espgeigerlog)). Where it asks, say whether the board has an OLED.

   ![Web installer](img/webinstall_1.png)

3. Click **Install** and confirm the version.

   ![Install](img/webinstall_2.png)

4. On a first install, erasing the device is recommended. It removes any settings on it.

   ![Erase device](img/webinstall_4.png)

5. Confirm the options and wait. It takes a few minutes.

   ![Installing](img/webinstall_6.png)

When it is done, the device opens a WiFi network named **ESPGeiger-XXXXXX**, unless you connect it to your WiFi from the installer (see below). That network appearing shows the install worked.

![Completed](img/webinstall_7.png)

## Connect to WiFi

The installer offers to connect the device to your WiFi. If you accept, it sends the network name and password over the USB cable (Improv) and the device joins. The installer then shows a link to the device (its address, which the firmware sends). Open it. This does not work on ESPGeiger Log, whose serial RX pin is its button: use the setup network below.

Otherwise, use the setup network:

1. On a phone or computer, join the **ESPGeiger-XXXXXX** network. XXXXXX is the device's 6 character id. A device with an OLED asks for a password: it is the code on its screen, see [Setup code](/install/setup#setup-code). Other new devices leave the network open while it is up.
2. The setup page opens by itself. If it does not, browse to [http://192.168.4.1/](http://192.168.4.1/). A computer with a fixed DNS server may not get the automatic page: switch it to DHCP DNS, or use the address.

   ![Setup page](img/initialsetup.png)

3. Pick your network from the list, or type its name. Type the password (8 to 63 characters, or a 64 digit hex key, or nothing for an open network). Click **Save**.

The device saves the network and restarts to join it. If it cannot join, the setup network comes back with a **Last try** line that says why: network not found, password refused, connection refused or no reply. Fix it there and save again.

Once joined, open [http://ESPGeiger-XXXXXX.local](http://ESPGeiger-XXXXXX.local), or the address your router gave the device.

Once it is online, [ESPGeiger Stations](/output/webapi) posts CPM readings to the public map by default. To turn it off, or down to a heartbeat, set **Sharing** on the device's `/webapi` page.

Forgot a web password, or stuck in the setup network? See [Setup code, recovery and security](/install/setup).

Next: [Wire the counter](/install/wire).
