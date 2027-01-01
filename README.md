# SmartBMS Simulator

[![Release](https://img.shields.io/github/v/release/s1m0n-x/SmartBMS_Simulator?color=f2741f&label=Release)](https://github.com/s1m0n-x/SmartBMS_Simulator/releases)
[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](LICENSE)
[![Hardware](https://img.shields.io/badge/Board-Waveshare%20ESP32--C3--Zero-22c55e)](https://www.waveshare.com/wiki/ESP32-C3-Zero)
[![Web Flasher](https://img.shields.io/badge/Web%20Flasher%20%26%20Live%20UI-Open%20in%20Browser-f2741f)](https://s1m0n-x.github.io/SmartBMS_Simulator/)
[![Protocol Wiki](https://img.shields.io/badge/Docs-GitHub%20Wiki-38bdf8)](https://github.com/s1m0n-x/SmartBMS_Simulator/wiki)

**5-in-1 Bluetooth Smart-BMS Simulator & BLE MITM Sniffer for the Waveshare ESP32-C3-Zero — test BMS apps, dashboards, custom BLE integrations, ESPHome setups, alarms, and cell balancing safely on your desk without a live high-voltage battery pack.**

<p align="center">
  <img src="docs/assets/smartbms_5in1_modes.gif" alt="SmartBMS Simulator 5-in-1 WebUI & Official BMS Apps Showcase (JBD, ANT, Daly, JK, BLE MITM)" width="100%">
</p>

---

## 🚀 Quick Start — Flash & Control in 30 Seconds (No IDE Required)

Everything runs directly in **Google Chrome** or **Microsoft Edge** via WebSerial — no drivers, no compiler, and no wiring needed:

1. Plug a **[Waveshare ESP32-C3-Zero](https://www.waveshare.com/wiki/ESP32-C3-Zero)** into your PC via USB-C.
2. Open the **[1-Click Web-Flasher & Live Controller](https://s1m0n-x.github.io/SmartBMS_Simulator/)**.
3. Click **Flash Firmware** and select the ESP32-C3 USB port.
4. Once flashing finishes, the board reboots and **automatically connects** to the browser **Live Controller** (English & German UI built in).

> **Standalone / Powerbank Mode:** Because the active BMS mode and all battery parameters are stored in ESP32 NVS flash, you can also unplug the board from your PC and power it from any 5 V USB powerbank — it boots straight into your last configured BMS in `0 ms`.

---

## 🔋 5-in-1 Operating Modes & App Compatibility

All 5 modes are packed into **one single firmware** and can be switched with one click in the WebUI Top-Bar (or via `mode <jbd|ant|jk|daly|mitm>`). Each mode automatically derives its own Bluetooth MAC offset (`+0..+4`) so Android and iOS GATT caches never collide when switching protocols, and maintains its own independent NVS profile.

| Mode | BLE Name | Status | Compatible Apps & Clients | Protocol & Register Wiki |
| :--- | :---: | :---: | :--- | :--- |
| **JBD (Xiaoxiang)** | `JBD-vBMS` | **Stable** | Official Xiaoxiang / JBD apps, ESPHome & custom BLE clients | [BLE Protocol](https://github.com/s1m0n-x/SmartBMS_Simulator/wiki/JBD-BLE-Protocol) · [BMS Spec](https://github.com/s1m0n-x/SmartBMS_Simulator/wiki/JBD-BMS-Specification) |
| **ANT Smart BMS** | `ANT-vBMS` | **Stable** | Official ANT BMS **v1 & v2** apps, ESPHome & custom BLE clients | [BLE Protocol](https://github.com/s1m0n-x/SmartBMS_Simulator/wiki/ANT-BLE-Protocol) · [BMS Spec](https://github.com/s1m0n-x/SmartBMS_Simulator/wiki/ANT-BMS-Specification) |
| **JK Smart BMS** | `jK-vBMS` | **Stable** | JK BMS App (legacy & modern / `JK02_24S` & `JK02_32S` protocols), ESPHome & custom BLE clients | [BLE Protocol](https://github.com/s1m0n-x/SmartBMS_Simulator/wiki/JK-BLE-Protocol) · [BMS Spec](https://github.com/s1m0n-x/SmartBMS_Simulator/wiki/JK-BMS-Specification) |
| **Daly Smart BMS** | `DL-vBMS` | **Beta** | Official Daly Smart BMS apps (Modbus V2 & Classic) & BLE clients | [BLE Protocol](https://github.com/s1m0n-x/SmartBMS_Simulator/wiki/Daly-BLE-Protocol) · [BMS Spec](https://github.com/s1m0n-x/SmartBMS_Simulator/wiki/Daly-BMS-Specification) · [Registers](https://github.com/s1m0n-x/SmartBMS_Simulator/wiki/Daly-Protocol-Register-Map) |
| **BLE MITM Sniffer** | `PROXY-*` | **Beta** | Live BLE Man-in-the-Middle proxy & hex/telemetry decoder between official app and real BMS hardware | [CLI Reference](https://github.com/s1m0n-x/SmartBMS_Simulator/wiki/CLI-Reference) |

*(Looking for CAN-bus BMS specifications? See the [VESC BMS CAN Specification](https://github.com/s1m0n-x/SmartBMS_Simulator/wiki/VESC-BMS-CAN-Specification) in our Wiki.)*

---

## ✨ Key End-User Features

- **Live Telemetry & Cell Configurator:** Adjust cell string count (`4S–32S`, up to `48S` on Daly), pack capacity (`Ah`), cell voltage spread (`mV` Cell-Diff), individual cell voltages, pack current (`±150 A` slider / `±500 A` input), SoC (`0–100 %`), MOSFET & NTC temperatures, and chemistry presets (**Li-Ion / NMC**, **LiFePO4**, **LTO**) in real time.
- **Real-Time Threshold Protection & MOSFET Cutoff (`Live Protection`):** Just like real BMS hardware, dragging voltages, currents, cell delta, or temperatures past the configured NVS/EEPROM limits automatically triggers OVP, UVP, OCP, OTP, UTP, or Cell-Diff alarms with recovery hysteresis and opens the Charge or Discharge MOSFETs. Need manual fault injection instead? Toggle **Live Protection** off and click any fault/warning pill directly.
- **Two-way NVS Flash Persistence:** Settings written from official smartphone BMS apps (such as protection thresholds, hardware OVP/UVP, capacities, or passwords) are automatically saved to ESP32 NVS flash. Changes made in the WebUI can be saved anytime via **Save to NVS** (or restored per-BMS / across all 4 BMS via **Factory Reset**).
- **Timed Cell-Drift + Balancing Simulation:** Toggle **Cell Drift + Balancing** to watch rotating passive cell balancing across the pack in real time (complete with active `[B]` cell indicators in your BMS app), then automatically restore your previous cell voltages when finished.
- **Cycle & Shutdown Counter Editor:** Freely edit and persist charge cycle counts (`0–65535`) on all 4 BMS types, plus per-fault protection shutdown counters on JBD and ANT.
- **Integrated BLE MITM Proxy Sniffer:** Scan for a real physical JBD, ANT, JK, or Daly BMS nearby, clone its BLE advertisement, and inspect live bidirectional GATT packets between the smartphone app and the real BMS in the browser console.

---

## 💡 Supported Hardware & Onboard RGB LED Guide

<img align="right" src="docs/assets/esp32_c3_zero_hardware.jpg" alt="Waveshare ESP32-C3-Zero running SmartBMS Simulator" width="230">

This firmware is built exclusively for the **[Waveshare ESP32-C3-Zero](https://www.waveshare.com/wiki/ESP32-C3-Zero)** (`ESP32-C3FN4`, 160 MHz RISC-V, 4 MB Flash, native USB-C Serial/JTAG, onboard `WS2812` RGB LED on `GPIO 10`). No external components or soldering are required.

| Onboard LED Color | Status Meaning |
| :--- | :--- |
| **Blue (pulsing)** | Idle / BLE Advertising — ready for smartphone app or BLE client connection |
| **Green (pulsing)** | BLE Client / Smartphone App connected |
| **Yellow (short flash)** | Live BLE data packet received / transmitted |
| **Red (fast blink)** | Active BMS protection / alarm fault triggered |
| **Magenta (short flash)** | USB Serial CLI / WebUI command received |

<br clear="right"/>

---

## 🛠️ Manual Flashing & Building from Source

### Option A — Prebuilt Release ZIP (`esptool.py`)
Download `SmartBMS_Simulator_v1.0.0_ESP32-C3-Zero.zip` from **[GitHub Releases](https://github.com/s1m0n-x/SmartBMS_Simulator/releases)** and flash the merged `0x0` image in a single command:

```bash
esptool.py --chip esp32c3 --baud 921600 write_flash 0x0 SmartBMS_Simulator_v1.0.0_ESP32-C3-Zero_merged_0x0.bin
```

### Option B — VS Code + PlatformIO
1. Clone this repository and open it in **VS Code** with the **PlatformIO IDE** extension installed:
   ```bash
   git clone https://github.com/s1m0n-x/SmartBMS_Simulator.git
   cd SmartBMS_Simulator
   pio run -e c3_zero -t upload
   ```
2. Open the **[Live WebUI](https://s1m0n-x.github.io/SmartBMS_Simulator/)** in Chrome/Edge and click **Connect USB**, or open any Serial Terminal at **`115200` baud** and type `help` (full command list in the **[Serial CLI Reference Wiki](https://github.com/s1m0n-x/SmartBMS_Simulator/wiki/CLI-Reference)**).

---

## 🤖 AI / MCP Server (`mcp_smartbms/`)

Control all 4 BMS simulators, inject physical BMS probes (`mitm`), and capture/decode BLE packets directly from **Antigravity, Claude Code, Cursor, VS Code Copilot, Windsurf, or Cline** via standard `stdio` MCP:

- **1-Click WebUI Port Handover:** Click **AI / MCP** in the WebUI top-bar to release the USB-CDC port for your AI agent without rebooting, and click **Resume WebUI** when finished (or press the physical **BOOT / `GPIO 9`** button on the ESP32-C3-Zero to exit `api on` mode).
- **Zero-Config Discovery & Safety:** Auto-detects the ESP32-C3-Zero (`VID:PID 303A:1001`), embeds full protocol guides (`smartbms://guide/full`), and blocks non-read physical BMS writes by default unless explicitly enabled.
- **Setup & AI Instructions:** See [mcp_smartbms/README.md](mcp_smartbms/README.md) and [mcp_smartbms/AI_PROTOCOL_GUIDE.md](mcp_smartbms/AI_PROTOCOL_GUIDE.md) (`pip install -r mcp_smartbms/requirements.txt`).

---

## ⚠️ Safety & Disclaimer

This project is an **electronic protocol simulator and diagnostic tool** intended strictly for bench testing, UI/client development, and educational protocol research. It is **not** a battery protection device and must never be wired to live lithium cells or relied upon to protect real battery packs. All product and company names (JBD, Xiaoxiang, ANT, Daly, JK, VESC) are trademarks of their respective holders; this project is an independent open-source interoperability implementation and is not affiliated with or endorsed by those vendors.

---

## 📜 License & Acknowledgments

Copyright (C) 2026 **s1m0n-x**

This project is licensed under the **[GNU General Public License v3.0 (GPL-3.0-only)](LICENSE)** — anyone redistributing modified or commercialized versions of this firmware or WebUI must make the complete corresponding source code publicly available under the same GPL-3.0 license terms.

Built upon open-source components under their respective licenses:
- [Arduino-ESP32](https://github.com/espressif/arduino-esp32) (LGPL-2.1)
- [NimBLE-Arduino](https://github.com/h2zero/NimBLE-Arduino) (Apache-2.0)
- [Adafruit NeoPixel](https://github.com/adafruit/Adafruit_NeoPixel) (LGPL-3.0)
- [esptool-js](https://github.com/espressif/esptool-js) (Apache-2.0)

---

Made with ❤️, 🧠 & **AI**, by **[s1m0n](https://t.me/s1m0n_x)**
