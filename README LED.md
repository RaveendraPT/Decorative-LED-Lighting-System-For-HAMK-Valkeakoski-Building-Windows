# Smart Window Lighting System

<div align="center">

!\[HAMK](https://img.shields.io/badge/HAMK-Bachelor%20Thesis%202026-1F3864?style=for-the-badge)
!\[ESP32](https://img.shields.io/badge/ESP32--C3-Firmware%20v7.2-097479?style=for-the-badge)
!\[Node--RED](https://img.shields.io/badge/Node--RED-v4.1.8-8F0000?style=for-the-badge)
!\[MQTT](https://img.shields.io/badge/MQTT-Eclipse%20Mosquitto-FF8C00?style=for-the-badge)
!\[License](https://img.shields.io/badge/License-MIT-green?style=for-the-badge)

**MQTT-based IoT architectural lighting system for 18 window facades**

*Raveendra Thudugala — HAMK Häme University of Applied Sciences — 2026*

*Supervisor: Juha Sarkula | Commissioner: Jussi Horelli*

</div>

\---

## Overview

The Smart Window Lighting System controls 18 ESP32-C3 SuperMini boxes mounted on the B building facade at HAMK Valkeakoski. Each box drives 16 WS2815 12V addressable RGB LEDs arranged as a border frame around a window pane. All 18 boxes communicate via MQTT over WiFi to a Raspberry Pi 4 hub running Eclipse Mosquitto broker and Node-RED dashboard.

The 18 boxes together form a **24×12 pixel combined matrix display** capable of scrolling text across the entire building facade.

\---

## Features

* **21 animated lighting patterns** with smooth 600ms cross-fade transitions
* **< 150ms** broadcast delivery to all 18 boxes simultaneously
* **Browser-based dashboard** — no app installation needed on any device
* **Automatic scheduling** with time-based pattern changes
* **Temperature monitoring** with automatic override at thresholds
* **ArduinoOTA** wireless firmware updates — no USB cable needed after initial setup
* **Remote restart** of any box or all boxes from the dashboard
* **Auto recovery** after power loss — retained MQTT commands restore patterns automatically
* **Last Will Testament** offline detection — dashboard updates within 15 seconds of box disconnect
* **24×12 pixel matrix text display** — scrolling text across all 18 windows combined

\---

## System Architecture

```
┌─────────────────────────────────────────────────────────────────┐
│  BROWSER (any device)                                           │
│  HTTP → loads dashboard page from Pi port 1880                  │
│  WebSocket (RFC 6455) → real-time bidirectional updates         │
└────────────────────┬────────────────────────────────────────────┘
                     │ WiFi 2.4GHz
┌────────────────────▼────────────────────────────────────────────┐
│  RASPBERRY PI 4  (192.168.1.100)                                │
│  ├── Eclipse Mosquitto  port 1883  (MQTT broker)                │
│  └── Node-RED           port 1880  (dashboard + control logic)  │
└────────────────────┬────────────────────────────────────────────┘
                     │ MQTT over WiFi 2.4GHz IEEE 802.11 b/g/n
┌────────────────────▼────────────────────────────────────────────┐
│  18 × ESP32-C3 SuperMini boxes                                  │
│  Each drives 16 WS2815 12V LEDs in border frame                 │
│  Runs 21 patterns locally — no Pi needed for animations         │
└─────────────────────────────────────────────────────────────────┘
```

### Protocol Stack

|Layer|Protocol|Port|Between|
|-|-|-|-|
|Presentation|HTTP|1880|Browser → Node-RED (page load)|
|Presentation|WebSocket (RFC 6455)|1880|Browser ↔ Node-RED (live updates)|
|Application|MQTT (OASIS v3.1.1)|1883|Node-RED ↔ Mosquitto ↔ ESP32|
|Transport|TCP/IP|—|All parties|
|Physical|WiFi IEEE 802.11 b/g/n|—|2.4GHz wireless|

\---

## Repository Structure

```
smart-window-lighting/
│
├── ESP32\\\\\\\\\\\\\\\_MQTT.ino                  # ESP32-C3 firmware v7.2
├── smartwindow\\\\\\\\\\\\\\\_mqtt\\\\\\\\\\\\\\\_flow.json      # Node-RED flow (157 nodes, 5 tabs)
├── README.md                       # This file
│
└── docs/
    ├── Setup\\\\\\\\\\\\\\\_Guide.docx            # Complete step-by-step setup guide
    ├── User\\\\\\\\\\\\\\\_Manual.docx            # End-user dashboard guide
    ├── System\\\\\\\\\\\\\\\_Building\\\\\\\\\\\\\\\_Recommendations.docx  # Scaling guide
    └── Examination\\\\\\\\\\\\\\\_QA.docx         # Thesis examination Q\\\\\\\\\\\\\\\&A
```

\---

## Quick Start

### Prerequisites

* Raspberry Pi 4 Model B (4GB RAM) with MicroSD card 32GB
* Dedicated 2.4GHz WiFi router (AP isolation **disabled**)
* Arduino IDE 2.x on your laptop
* Git installed on your laptop

### 1 — Clone this repository

```bash
git clone https://github.com/\\\\\\\\\\\\\\\[your-username]/smart-window-lighting.git
cd smart-window-lighting
```

### 2 — Set up Raspberry Pi

Flash **Raspberry Pi OS Lite 64-bit** using Raspberry Pi Imager. In the imager settings configure hostname `raspberrypi`, enable SSH, set username `pi`, and enter your WiFi credentials. Then SSH to the Pi and run:

```bash
# Update system
sudo apt update \\\\\\\\\\\\\\\&\\\\\\\\\\\\\\\& sudo apt upgrade -y

# Install Node.js 20
curl -fsSL https://deb.nodesource.com/setup\\\\\\\\\\\\\\\_20.x | sudo -E bash -
sudo apt install -y nodejs

# Install Node-RED and Dashboard
sudo npm install -g --unsafe-perm node-red
sudo npm install -g --unsafe-perm @flowfuse/node-red-dashboard

# Install Mosquitto
sudo apt install -y mosquitto mosquitto-clients
sudo systemctl enable mosquitto

# Configure Mosquitto
echo -e "listener 1883\\\\\\\\\\\\\\\\nallow\\\\\\\\\\\\\\\_anonymous true" | sudo tee /etc/mosquitto/conf.d/smartwindow.conf
sudo systemctl restart mosquitto

# Set static IP for Pi
echo -e "\\\\\\\\\\\\\\\\ninterface eth0\\\\\\\\\\\\\\\\nstatic ip\\\\\\\\\\\\\\\_address=192.168.1.100/24\\\\\\\\\\\\\\\\nstatic routers=192.168.1.1\\\\\\\\\\\\\\\\nstatic domain\\\\\\\\\\\\\\\_name\\\\\\\\\\\\\\\_servers=8.8.8.8" | sudo tee -a /etc/dhcpcd.conf
sudo reboot
```

### 3 — Deploy Node-RED flow

```bash
# From your laptop — copy flow to Pi
scp smartwindow\\\\\\\\\\\\\\\_mqtt\\\\\\\\\\\\\\\_flow.json pi@192.168.1.100:/home/pi/

# SSH to Pi
ssh pi@192.168.1.100

# Install flow
mkdir -p /home/pi/.node-red
cp /home/pi/smartwindow\\\\\\\\\\\\\\\_mqtt\\\\\\\\\\\\\\\_flow.json /home/pi/.node-red/flows.json
sudo chattr +i /home/pi/.node-red/flows.json

# Start Node-RED
node-red-pi \\\\\\\\\\\\\\\&
```

### 4 — Flash ESP32 firmware

Open `ESP32\\\\\\\\\\\\\\\_MQTT.ino` in Arduino IDE. Edit the configuration section:

```cpp
const char\\\\\\\\\\\\\\\* WIFI\\\\\\\\\\\\\\\_SSID     = "SmartWindow-IoT";    // your router SSID
const char\\\\\\\\\\\\\\\* WIFI\\\\\\\\\\\\\\\_PASSWORD = "your-wifi-password";  // your router password
const char\\\\\\\\\\\\\\\* MQTT\\\\\\\\\\\\\\\_BROKER   = "192.168.1.100";       // Pi static IP
const int   WINDOW\\\\\\\\\\\\\\\_ID     = 1;   // change for each box: 1 to 18
#define OTA\\\\\\\\\\\\\\\_PASSWORD  "smartwindow2026"
```

**Arduino IDE settings:**

|Setting|Value|
|-|-|
|Board|ESP32C3 Dev Module|
|CPU Frequency|160 MHz|
|USB CDC On Boot|Enabled|
|Flash Size|4MB|

Upload to each box with a unique `WINDOW\\\\\\\\\\\\\\\_ID` (1–18). After the first upload, use ArduinoOTA for all future updates.

### 5 — Open the dashboard

```
http://192.168.1.100:1880/dashboard
```

\---

## Hardware

### Per Box

|Component|Specification|
|-|-|
|Controller|ESP32-C3 SuperMini, RISC-V 160MHz, 400KB SRAM|
|LEDs|16 × WS2815 12V addressable RGB, GRB byte order|
|LED driver|RMT hardware peripheral via neopixelWrite()|
|Temperature|10kΩ NTC thermistor, Steinhart-Hart equation|
|Button|GPIO9 (confirmed empirically on SuperMini)|
|Status LED|GPIO8 (active LOW)|
|Power|LM2596S-5V buck converter from 12V supply|

### LED Wiring Order (per box)

```
Start: bottom-right corner, clockwise

RIGHT edge  (bottom→top):  LEDs  0,  1,  2,  3
TOP   edge  (right→left):  LEDs  4,  5,  6,  7
LEFT  edge  (top→bottom):  LEDs  8,  9, 10, 11
BOTTOM edge (left→right):  LEDs 12, 13, 14, 15

Interior 2×2 positions have no physical LED (marked -1)
```

### Grid Layout

```
18 boxes arranged as 6 columns × 3 rows
Combined matrix: 24 pixels wide × 12 pixels tall

┌──┬──┬──┬──┬──┬──┐
│ 1│ 2│ 3│ 4│ 5│ 6│  ← Row 1
├──┼──┼──┼──┼──┼──┤
│ 7│ 8│ 9│10│11│12│  ← Row 2
├──┼──┼──┼──┼──┼──┤
│13│14│15│16│17│18│  ← Row 3
└──┴──┴──┴──┴──┴──┘
```

\---

## MQTT Topics

|Topic|Direction|QoS|Retain|Purpose|
|-|-|-|-|-|
|`hamk/window/{id}/command`|Pi → Box|1|Yes|Individual pattern/brightness command|
|`hamk/window/all/command`|Pi → All|1|Yes|Broadcast to all 18 boxes|
|`hamk/window/{id}/status`|Box → Pi|1|Yes|Temperature, pattern, IP, RSSI every 10s|
|`hamk/window/{id}/lwt`|Broker → Pi|1|Yes|Last Will Testament — offline detection|
|`hamk/window/{id}/text`|Pi → Box|0|No|Pixel frame for matrix text display|

### Command Payload Example

```json
{
  "transition\\\\\\\\\\\\\\\_ms": 600,
  "pattern": 2,
  "brightness": 255,
  "auto\\\\\\\\\\\\\\\_mode": false,
  "mode": "pattern"
}
```

### Remote Restart

```json
{ "restart": true }
```

Publish to `hamk/window/all/command` to restart all boxes, or to `hamk/window/{id}/command` for one box. After restart, retained command restores pattern automatically.

\---

## Lighting Patterns

|#|Name|Description|
|-|-|-|
|0|Solid White|Warm daylight white — used by ALL WHITE button|
|1|Ocean Waves|Blue rolling shimmer|
|2|Aurora Borealis|Green and purple slow drift|
|3|Fireplace|Dark amber glowing embers|
|4|Starlight|Random twinkling pixels|
|5|Comet|Fast white streak with fading trail|
|6|Mood Lamp|Slow random colour transitions|
|7|Curtain|Light opens and closes from centre|
|8|Pulse Ring|Pink wave travelling across LEDs|
|9|Waterfall|Blue-white drops falling downward|
|10|Candy Cane|Red and white chasing|
|11|Matrix Rain|Green digital rain on black|
|12|Sunset|60-second gold to twilight journey|
|13|Lightning|Dark sky with sudden white flashes|
|14|Neon Breathing|Cyan and magenta anti-phase pulse|
|15|Christmas|Red and green chasing|
|16|Police|White and blue alternating flash|
|17|RGB Cycle|Full facade rotating through rainbow|
|18|Bounce|Coloured ball bouncing left and right|
|19|Spectrum|Full rainbow slowly shifting|
|20|Finland|Finnish flag blue and white breathing|

All patterns use 600ms ease-in-out cubic cross-fade transitions: `t = t²(3−2t)`

\---

## Node-RED Dashboard

**URL:** `http://192.168.1.100:1880/dashboard`

|Tab|Contents|
|-|-|
|Lighting Control|21 pattern buttons, brightness slider, ALL OFF / ALL WHITE, auto mode toggle|
|Windows|Live status table for all 18 boxes, restart controls, individual overrides|
|Temperature|Live gauge and 10-minute history chart per box|
|Automation|Schedule editor, temperature override settings|
|Settings|WiFi credential push, network status|

\---

## OTA Firmware Updates

After the initial USB upload, all future updates use ArduinoOTA:

1. All boxes powered on and connected to WiFi
2. Arduino IDE → Tools → Port → Network Ports
3. Select `esp32-window-{id} at 192.168.1.xxx`
4. Upload — enter password `smartwindow2026` when prompted
5. Box downloads update, reboots, reconnects automatically

**LED feedback:** Blue = downloading · Blinking = progress · Green = done · Red = error

\---

## Key Technical Discoveries

### RISC-V MCAUSE Crash

Direct GPIO register writes inside `noInterrupts()` cause a load access fault (`MCAUSE = 0x00000005`) on the ESP32-C3 RISC-V core. **Solution:** Use `neopixelWrite()` which drives the RMT hardware peripheral without CPU interrupt involvement.

### GPIO9 Button

The onboard button on the ESP32-C3 SuperMini is on **GPIO9**, not GPIO3 as assumed from initial documentation. Confirmed by empirical testing of all GPIO pins.

### HAMKvisitor 5GHz Incompatibility

The HAMKvisitor campus WiFi operates exclusively at 5GHz (802.11ax, channel 52). The ESP32-C3 supports only 2.4GHz (802.11 b/g/n). **Solution:** Dedicated 2.4GHz router connected to campus Ethernet.

\---

## Scaling Guide

|LEDs per controller|Strip length|Recommended board|
|-|-|-|
|Up to 120|2m|ESP32-C3 SuperMini|
|Up to 300|5m|ESP32-S3|
|Up to 720|12m|ESP32-S3 with PSRAM|

Only change needed for more LEDs: `#define NUM\\\\\\\\\\\\\\\_LEDS 300` — all patterns scale automatically.

> \\\\\\\\\\\\\\\*\\\\\\\\\\\\\\\*Note:\\\\\\\\\\\\\\\*\\\\\\\\\\\\\\\* No ESP32 currently supports 5GHz WiFi. The ESP32-C5 with dual-band WiFi 6 was announced but is not commercially available as of 2026.

\---

## Network Requirements

* Dedicated 2.4GHz WiFi router (not shared campus network)
* AP isolation **disabled** — boxes must reach Pi at 192.168.1.100
* One Ethernet port from campus IT for router WAN connection
* Pi connected via Ethernet to router LAN port (wired, stable)
* DHCP reservation: Pi MAC → 192.168.1.100 (never changes)

\---

## Validation Results

|Test|Result|
|-|-|
|MQTT broadcast latency to all 18 boxes|< 150ms ✅|
|Pattern restoration after power loss|< 1 second ✅|
|LWT offline detection|Within 15 seconds ✅|
|Temperature accuracy vs reference|±1°C ✅|
|WiFi fallback to compile-time defaults|Working ✅|
|All 21 patterns without animation stutter|Working ✅|
|OTA update all 18 boxes wirelessly|Working ✅|
|Remote restart from dashboard|Working ✅|
|**Total validation tests**|**15/15 passed ✅**|

\---

## Documentation

|Document|Description|
|-|-|
|`docs/Setup\\\\\\\\\\\\\\\_Guide.docx`|Complete step-by-step setup guide for new users|
|`docs/User\\\\\\\\\\\\\\\_Manual.docx`|End-user guide for operating the dashboard|
|`docs/System\\\\\\\\\\\\\\\_Building\\\\\\\\\\\\\\\_Recommendations.docx`|Guide for scaling to real permanent installation|
|`docs/Examination\\\\\\\\\\\\\\\_QA.docx`|24 thesis examination questions with model answers|

\---

## License

MIT License — free to use, modify, and distribute with attribution.

\---

## Author

**Raveendra Thudugala**
Bachelor of Engineering — Electrical and automation engineering
HAMK Häme University of Applied Sciences — Valkeakoski, Finland — 2026

Supervisor: Juha Sarkula
Commissioner: Jussi Horelli

\---

<div align="center">
<em>Built with ESP32-C3 · Node-RED · Eclipse Mosquitto · WS2815 LEDs · Raspberry Pi 4</em>
</div>

