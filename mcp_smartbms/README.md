# SmartBMS 5-in-1 Universal MCP Server (`stdio`)

IDE- and model-agnostic **Model Context Protocol (MCP)** server for the **Waveshare ESP32-C3-Zero** running **SmartBMS_Simulator** (`115200` baud native USB-CDC).

- **Zero UI Panel / Universal `stdio`:** Works identically in **Antigravity**, **Claude Code / Claude Desktop**, **Cursor**, **VS Code (GitHub Copilot)**, **Windsurf**, and **Cline**.
- **Zero-Config Hardware Auto-Discovery:** Automatically detects any ESP32-C3-Zero (`VID:PID = 303A:1001`) running SmartBMS firmware via a non-intrusive `json` handshake (no hardcoded COM ports or USB serial numbers required, while automatically skipping sibling `c3-wifi` hardware if present).
- **Cooperative WebUI Sharing:** Pairs with the **`AI / MCP`** toggle in the WebUI Top-Bar (`docs/`). Automatically releases the COM port after `15 s` idle in Simulator modes (or immediately via `bms_release_port()`) and keeps continuous background capture active in MITM mode.
- **Fast AI Onboarding:** Ships with 6 built-in MCP `resources` (`smartbms://guide/full`, `smartbms://protocol/jbd`, `smartbms://protocol/ant`, `smartbms://protocol/daly`, `smartbms://protocol/jk`, `smartbms://guide/playbooks`) plus [AI_PROTOCOL_GUIDE.md](AI_PROTOCOL_GUIDE.md).

---

## Requirements

Python `3.10+` with `pyserial` and `mcp`:

```bash
pip install pyserial mcp
```

---

## IDE Configuration Examples

Replace `<PATH_TO_REPO>` with your local checkout path (e.g. `C:/Projects/SmartBMS_Simulator`).

### 1. Antigravity (`~/.gemini/config/mcp_config.json`) / Windsurf / Cline
```json
{
  "mcpServers": {
    "smartbms": {
      "command": "python",
      "args": [
        "<PATH_TO_REPO>/mcp_smartbms/server.py"
      ]
    }
  }
}
```

### 2. Cursor (`.cursor/mcp.json`) & Claude Code (`.mcp.json` / `claude_desktop_config.json`)
```json
{
  "mcpServers": {
    "smartbms": {
      "command": "python",
      "args": [
        "<PATH_TO_REPO>/mcp_smartbms/server.py"
      ],
      "env": {
        "SMARTBMS_ALLOW_WRITES": "0"
      }
    }
  }
}
```

### 3. VS Code / GitHub Copilot (`.vscode/mcp.json`)
```json
{
  "servers": {
    "smartbms": {
      "type": "stdio",
      "command": "python",
      "args": [
        "<PATH_TO_REPO>/mcp_smartbms/server.py"
      ]
    }
  }
}
```

### Optional Environment Variables
| Variable | Default | Description |
| :--- | :---: | :--- |
| `SMARTBMS_PORT` | *(auto)* | Pin a specific serial port (e.g. `COM8` or `/dev/ttyACM0`) when multiple SmartBMS boards are attached. |
| `SMARTBMS_ALLOW_WRITES` | `0` | Set to `1` to start sessions with physical-BMS active write protection unlocked by default. |
| `SMARTBMS_EXCLUDE_SERIAL` | *(auto)* | Comma-separated USB serial numbers to skip during auto-discovery. |

---

## Available MCP Tools (14)

| Tool | Purpose |
| :--- | :--- |
| `bms_status` | Auto-discover board, read active mode (`jbd`, `ant`, `daly`, `jk`, `mitm`), live `JSON` state, and write policy. |
| `bms_release_port` | Send `api off` and free the USB `COM` port immediately so the Browser WebUI can resume. |
| `bms_switch_mode` | Switch firmware live between `jbd`, `ant`, `daly`, `jk`, and `mitm` (auto-waits for USB-CDC reboot). |
| `bms_set_write_policy` | Toggle physical-BMS write guard between `confirm_writes_required` (default) and `unrestricted`. |
| `bms_sim_set` | Batch-update cell voltage, spread (`mV`), current, SoC, strings, temps, MOSFETs, `autoprot`, cycles, or chemistry. |
| `bms_sim_fault` | Set, toggle, or clear protection alarm / warning bits on the active BMS simulator. |
| `bms_sim_cli` | Run any raw simulator CLI command (`set cell 3 4.150`, `balsim start`, `set errcnt 0 3`, `sim reset`). |
| `bms_mitm_scan` | Scan nearby physical BLE BMS devices (`jbd`, `ant`, `daly`, `jk`) and return structured RSSI/MAC list. |
| `bms_mitm_connect` | Connect to a physical BMS (proxy for smartphone app **or** standalone AI-to-BMS direct probe). |
| `bms_mitm_disconnect` | Disconnect from physical BMS without rebooting (optionally releasing USB COM port). |
| `bms_mitm_get_packets` | Read incremental packets (`since_seq`) from the 10k RAM ringbuffer with auto-decoding & JK 300B reassembly. |
| `bms_mitm_clear_packets` | Clear the in-memory packet ringbuffer. |
| `bms_mitm_inject` | Inject hex GATT frame to physical `'bms'` (write-guarded) or connected `'app'` and return response packets. |
| `bms_protocol_helper` | Offline frame builder, CRC calculator, and hex decoder for JBD, ANT, Daly, and JK. |
| `bms_mitm_save_capture` | Explicitly export the RAM packet buffer to `.jsonl` and/or `.log` on disk. |

---

## Recovery / Exiting Machine API Mode (`api on`)
`api on` is **RAM-only** (never written to ESP32 NVS flash). You can return to human console mode at any time without losing your NVS settings:
1. Click **`Resume WebUI`** (or **`Connect USB`**) in the Browser WebUI — automatically sends `api off`.
2. Call `bms_release_port()` from the AI chat — automatically sends `api off` before closing the port.
3. Press the onboard **`BOOT` button (`GPIO 9`)** on the ESP32-C3-Zero — hardware interrupt exits `api on` immediately.
4. Type `api off` or `help` in any Serial Terminal (`115200` baud), or press `RESET`.
