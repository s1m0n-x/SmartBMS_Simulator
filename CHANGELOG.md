# Changelog

All notable changes to **SmartBMS_Simulator** are documented in this file.

## [v1.1.0] - 2027-01-01

### Added
- **MCP Server & NDJSON API (`mcp_smartbms/`):**
  - Added Python MCP server (`mcp_smartbms/server.py`) with auto-discovery for ESP32-C3-Zero (`VID:PID 303A:1001`), embedded protocol resources (`smartbms://guide/full`), and default-safe physical write blocking (`bms_set_write_policy`).
  - Added stateless firmware NDJSON API (`api on|off`, `MITM_ACK:...` / `MITM_EVT:...`) and MITM CLI commands (`mitm scan`, `mitm connect`, `mitm disconnect`, `mitm inject`, `mitm jkhack`, `mitm status`).
  - Added **AI / MCP** port-release toggle in the WebUI (`docs/index.html`) with automatic `navigator.serial.getPorts()` reconnect.
- **Documentation & Showcase:**
  - Added 5-in-1 WebUI & official BMS apps animated showcase (`docs/assets/smartbms_5in1_modes.gif`) and ESP32-C3-Zero hardware photo (`docs/assets/esp32_c3_zero_hardware.jpg`) to `README.md`.
  - Standardized mode ordering across WebUI, `README.md`, and GitHub Wiki to **JBD → ANT → JK → Daly (Beta) → MITM**.

### Changed & Fixed
- **JK Smart BMS Promoted to Stable (`jK-vBMS`):**
  - Verified compatibility with both **JK BMS App v5 & v6 (tested v6.4.10)** as well as legacy (`JK02_24S`) and modern (`JK02_32S`) BLE protocol variants.
- **JK, JBD, ANT & Daly BLE MITM Fixes (`src/mitm_sniffer.cpp`):**
  - Negotiate `NimBLEDevice::setMTU(517)` for JK and `255` for JBD/ANT/Daly (prevents disconnect on Daly BLE modules).
  - Explicitly write `{0x01, 0x00}` to the uncached `0x2902` CCCD descriptor after `subscribe()` (fixes silent notifications on JK BMS).
  - Subscribe only to `0xFFE1` on JK BMS while mapping `0xFFE1–0xFFE3` for newer 3-characteristic JK BMS hardware.
  - Use 16-bit `0xFF00` Service UUID for `JBD-c3` proxy advertising without extra manufacturer/service data so 31-byte ADV frames never overflow.
  - Added 4-attempt GATT service/characteristic discovery retry with empty-map guard (`getCharacteristics(true)`).
  - Fixed MITM proxy advertising & disconnect lifecycle: proxy advertising now starts only after physical BMS connection, stops on BMS disconnect, and disconnects any active app client.
  - Updated MITM proxy BLE names to `JBD-c3`, `ant-c3`, `jK-c3`, and `DL-c3`, and highlighted the active selected BMS in the WebUI scan list.

---

## [v1.0.0] - 2026-12-30

### Added
- Initial **5-in-1 All-in-One** release for **Waveshare ESP32-C3-Zero** (`JBD-vBMS`, `ANT-vBMS`, `jK-vBMS`, `DL-vBMS`, and `MITM` Proxy Sniffer).
- 1-click `esptool-js` WebSerial Flasher & Live WebUI (`docs/`), NVS persistence, real-time threshold protection (`autoprot`), cell-drift balancing simulation (`balsim`), and GitHub Wiki protocol documentation.
