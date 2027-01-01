# Changelog

All notable changes to **SmartBMS_Simulator** are documented in this file.

## [v1.1.0] - 2027-01-01

### Added
- **AI & MCP Integration:** Added a Python MCP server (`mcp_smartbms/`) for automated BMS testing and live BLE analysis, plus a 1-click **AI / MCP** button in the WebUI to cleanly release and reconnect the USB port.
- **JK & Daly Protocol Switches:** Added protocol selectors in the WebUI & CLI for **JK** (**Modern (v5 / v6)** by default vs. **Legacy**) and **Daly** (**Auto (Dual)** by default, **Modbus V2**, **Classic V1**).

### Improved & Fixed
- **JK Smart BMS Promoted to Stable (`jK-vBMS`):** Verified with official JK BMS apps (v5 & v6) as well as both older (`JK02_24S`) and newer (`JK02_32S`) JK BLE BMS generations.
- **MITM Proxy Reliability:** Improved BLE connection stability, notification handling, and proxy advertising across JK, JBD, ANT, and Daly BMS hardware, updated proxy names to `JBD-c3`, `ant-c3`, `jK-c3`, and `DL-c3`, and highlighted the active BMS in the WebUI scan list.

### Removed
- **BLE Bypass Exploit:** Removed the obsolete BLE bypass exploit, as native JK BMS connections now work reliably without it.

---

## [v1.0.0] - 2026-12-30

### Added
- Initial **5-in-1 All-in-One** release for **Waveshare ESP32-C3-Zero** (`JBD-vBMS`, `ANT-vBMS`, `jK-vBMS`, `DL-vBMS`, and `MITM` Proxy Sniffer).
- 1-click WebSerial Flasher & Live WebUI, persistent settings, real-time threshold protection, cell-drift balancing simulation, and GitHub Wiki documentation.
