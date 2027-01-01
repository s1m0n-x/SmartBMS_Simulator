# SmartBMS 5-in-1 AI Protocol & Testing Guide (LLM Fast-Onboarding Reference)

This document is designed for **AI coding & reverse-engineering agents** driving a **Waveshare ESP32-C3-Zero** running **SmartBMS_Simulator** via the `smartbms` MCP server (or USB-CDC `115200` baud NDJSON API).

---

## 1. System Architecture & 5-in-1 Modes

A single **ESP32-C3-Zero** (`USB VID:PID = 303A:1001`) hosts **5 mutually-exclusive modes** with lazy-RAM instantiation and independent derived Bluetooth MAC offsets (`base_mac[5] + mode_idx`) so Android/iOS GATT caches never collide:

| Mode Slug | BLE Name | MAC Offset | GATT Service UUID | Notify UUID (BMS→App) | Write UUID (App→BMS) | Maturity |
| :--- | :--- | :---: | :--- | :--- | :--- | :--- |
| `jbd` | `JBD-vBMS` | `+0` | `0xFF00` | `0xFF01` | `0xFF02` | **Stable** |
| `ant` | `ANT-vBMS` | `+1` | `0xFFE0` | `0xFFE1` | `0xFFE1` | **Stable** (App v1 & v2) |
| `jk` | `jK-vBMS` | `+2` | `0xFFE0` | `0xFFE1` | `0xFFE1` | **Alpha** (App v5; v6 RE ongoing) |
| `daly` | `DL-vBMS` | `+3` | `0xFFF0` | `0xFFF1` | `0xFFF2` | **Beta** (`D2`, `P81`, `A5`) |
| `mitm` | Cloned / `DL-<MAC>` | `+4` | Matches target | Matches target | Matches target | **Beta** (Proxy + Direct Probe) |

### USB-CDC Cooperative Port Sharing (Windows Exclusive COM Lock)
- Windows allows only **one** process to open `COMx` at a time.
- If the user has the **Browser WebUI** open, ask them to click the **`AI / MCP`** toggle in the WebUI Top-Bar (which pauses WebSerial without closing their dashboard).
- When finished with a session, call **`bms_release_port()`** so the user can click **`Resume WebUI`** in 1 click without rebooting the ESP32-C3.
- In **Simulator modes (`jbd`, `ant`, `daly`, `jk`)**, the MCP server also auto-releases the COM port after `15 s` of idle time. In **MITM mode**, the MCP server keeps the COM port open continuously to buffer asynchronous BLE traffic in its 10,000-packet RAM ringbuffer until `bms_mitm_disconnect(release_usb_port=True)` or `bms_release_port()` is called.

---

## 2. Binary Protocol Cheat-Sheets (Exact Framing & Checksums)

### 2.1 JBD / Xiaoxiang (`0xFF00`, Big-Endian)
- **Read Request (App → BMS):** `DD A5 <REG> 00 <CHK_HI> <CHK_LO> 77`
- **Write Request (App → BMS):** `DD 5A <REG> <LEN> <DATA...> <CHK_HI> <CHK_LO> 77`
- **Response (BMS → App):** `DD <REG> <STATUS:00=OK,80=ERR> <LEN> <DATA...> <CHK_HI> <CHK_LO> 77`
- **Checksum (`uint16` BE):** `(0x10000 - sum(bytes_from_REG_or_STATUS_through_DATA)) & 0xFFFF`.
  - Quick verified frames:
    - Read `0x03` (Basic Info): `DD A5 03 00 FF FD 77`
    - Read `0x04` (Cell Voltages): `DD A5 04 00 FF FC 77`
    - Read `0x05` (HW Version): `DD A5 05 00 FF FB 77`
    - Enter Factory Mode (`0x00`): `DD 5A 00 02 56 78 FF 30 77`
    - Exit & Commit EEPROM (`0x01`): `DD 5A 01 02 28 28 FF AD 77`
    - Exit Without Saving (`0x01`): `DD 5A 01 02 00 00 FF FD 77`
- **Key `0x03` Response Offsets (after 4-byte `DD 03 00 <LEN>` header):**
  - `[0..1]` Pack Voltage (`10 mV`, BE `uint16`)
  - `[2..3]` Pack Current (`10 mA`, BE `int16`, `+` charge / `-` discharge)
  - `[4..5]` Remaining Capacity (`10 mAh`, BE `uint16`)
  - `[6..7]` Nominal Capacity (`10 mAh`, BE `uint16`)
  - `[8..9]` Cycle Count (BE `uint16`)
  - `[12..15]` Balance Bitmask (`uint16` low `1..16`, `uint16` high `17..32`)
  - `[16..17]` Protection Alarm Bitmask (`uint16` BE: bit0 Cell OVP, bit1 Cell UVP, bit2 Pack OVP, bit3 Pack UVP, bit4 Chg OTP, bit5 Chg UTP, bit6 Dsg OTP, bit7 Dsg UTP, bit8 Chg OCP, bit9 Dsg OCP, bit10 Short, bit11 AFE, bit12 SoftLock)
  - `[19]` SoC (`0..100 %`), `[20]` FET Status (`bit0=CHG`, `bit1=DSG`), `[21]` Cell Count, `[22]` NTC Count, `[23..]` NTC Temps (`0.1 K`, `temp_C = (raw - 2731) / 10.0`).

---

### 2.2 ANT Smart BMS (`0xFFE0` / `0xFFE1`, Dual Protocol v1 & v2)
- **ANT v1 (140-Byte Live Frame, Big-Endian):**
  - Poll Request: `DB DB 00 00 00 00` (or `5A 5A 00 00 01 01`)
  - Response (`140 B`): `AA 55 AA FF` + `[4..5]` Pack V (`0.1 V` BE) + `[6..69]` 32x Cell V (`1 mV` BE `uint16`) + `[70..73]` Current (`0.1 A` BE `int32`) + `[74]` SoC `%` + `[91..102]` Temps (`int16` BE °C: MOS, Bal, T1..T4) + `[103]` Chg MOS State + `[104]` Dsg MOS State + `[105]` Bal State + `[138..139]` `sum16_be(bytes[4..137])`.
  - v1 Control Write (`6 B`): `5A 5A <CMD> <B3> <B4> <(CMD+B3+B4)&0xFF>`.
- **ANT v2 (`7E A1 ... CRC16-Modbus-LE AA 55`, Little-Endian):**
  - Frame Layout: `7E A1 <OP> <ADDR_LE:2> <LEN:1> [PAYLOAD...] <CRC16_LE:2> AA 55`
  - `CRC16-Modbus` is calculated over all bytes starting at `A1` up to the byte before `<CRC16_LE>` (excluding `7E` and trailing `AA 55`).
  - Common `OP` codes: `0x01` Read Status/Telemetry, `0x02` Read Settings/Device Info, `0x11` Read Sub-blocks, `0x21`/`0x2C`/`0x51` Write Parameter / Control Command.

---

### 2.3 Daly Smart BMS (`0xFFF0`, `0xFFF1` Notify, `0xFFF2` Write)
Daly apps speak **three** variants over the same GATT characteristics:
1. **Modbus V2 Public (`0xD2`, Big-Endian registers, Little-Endian `CRC16-Modbus`):**
   - Read Holding Registers (`0x03`): `D2 03 <START_REG_BE:2> <COUNT_BE:2> <CRC16_LE:2>`
     - `0x0000..0x001F`: Cell Voltages `1..32` (`1 mV` BE `uint16`)
     - `0x0020..0x0027`: Temperatures (`raw - 40 = °C`)
     - `0x0028`: Pack Voltage (`0.1 V`), `0x0029`: Current (`(raw - 30000) * 0.1 A`), `0x002A`: SoC (`0.1 %`)
     - `0x0030..0x0038`: Cell Count, NTC Count, Cycles, Chg/Dsg/Bal MOS flags, 64-bit Alarm registers
     - `0x0080..0x00FF`: Protection thresholds & BMS configuration
   - Write Single Register (`0x06`): `D2 06 <REG_BE:2> <VAL_BE:2> <CRC16_LE:2>`
   - Write Multiple Registers (`0x10`): `D2 10 <START_REG_BE:2> <COUNT_BE:2> <BYTE_CNT:1> <DATA...> <CRC16_LE:2>`
2. **Engineering / Green App (`P81` — Request Addr `0x81`, Response Addr `0x51`):**
   - Same Modbus-RTU `0x03 / 0x06 / 0x10` framing & `CRC16-Modbus`, but BMS replies with slave byte `0x51` instead of `0x81`, and protection blocks use the `0x0100..0x01DF` layout (4-register stride per protection: Warn, Protect, Recover, Delay).
   - **Daly Red App BLE AdvertisingQuirk:** Red App validates that the `DL-<12HEX>` BLE device name and Manufacturer Data (`06 01 00 <6B MAC> 44 4C`) match the peripheral's **actual Bluetooth MAC** — `MitmSniffer` handles this automatically when `targetType == DALY`.
3. **Classic UART-over-BLE (`0xA5`, 13 Bytes, `sum8`):**
   - Request: `A5 40 <CMD:90..98> 08 00 00 00 00 00 00 00 00 <SUM8>`
   - Response: `A5 01 <CMD> 08 <8B_DATA> <SUM8>`.

---

### 2.4 JK Smart BMS (`0xFFE0` / `0xFFE1`, Little-Endian)
- **Commands (App → BMS, fixed 20 Bytes):**
  - `AA 55 90 EB <CMD> <LEN> <VAL_LE:4> 00 00 00 00 00 00 00 00 00 <SUM8>` (`SUM8 = sum(bytes[0..18]) & 0xFF`).
  - `0x97` Activate / Request Device Info (`Record 0x03`): `AA 55 90 EB 97 00 00 00 00 00 00 00 00 00 00 00 00 00 00 11`
  - `0x96` Poll Settings & Live Telemetry (`Record 0x01` + `0x02`): `AA 55 90 EB 96 00 00 00 00 00 00 00 00 00 00 00 00 00 00 10`
  - **MAC-Encrypted `0x97` Quirk:** Official JK Apps encrypt the `0x97` payload using the BLE MAC address they connected to. During MITM proxying, our ESP32's MAC differs from the physical JK BMS's MAC, so enabling **`jk_auth_hack=True`** (`mitm jkhack on`) automatically rewrites encrypted `0x97` frames to plaintext `AA 55 90 EB 97 ... 11` so the physical JK BMS accepts the session!
- **Notifications (BMS → App, 300-Byte Records fragmented across 2–3 BLE chunks):**
  - Header: `55 AA EB 90 <REC_TYPE> <COUNTER> ... <BYTE_299=SUM8(0..298)>`
  - `REC_TYPE = 0x03`: Device Info (ASCII Model at `[6..21]`, HW Ver `[22..29]`, SW Ver `[30..37]`)
  - `REC_TYPE = 0x01`: Settings / Protection Thresholds
  - `REC_TYPE = 0x02`: Live Telemetry (`[6..53]` 24x `uint16_le` Cell mV, `[58..59]` Avg Cell mV, `[60..61]` Delta mV, `[118..121]` Pack `uint32_le` mV, `[126..129]` Pack `int32_le` mA, `[130..135]` T1/T2/MOS `int16_le` `0.1 °C`, `[136..137]` Alarms `uint16_le`, `[140]` Bal State, `[141]` SoC `%`, `[166]` Chg MOS, `[167]` Dsg MOS).
  - Note: `bms_mitm_get_packets(reassemble_jk=True)` automatically reassembles fragmented chunks into 300-byte records and decodes them!

---

## 3. Recommended AI Workflows (Playbooks)

### Playbook A — Live Smartphone App MITM Reverse Engineering (e.g. JK App v6 / Daly)
1. Ensure WebUI released the port (`AI / MCP` Top-Bar button active) and call `bms_mitm_scan(target_type="jk", jk_auth_hack=True)`.
2. Call `bms_mitm_connect(device_index_or_mac=0)`.
3. Ask the user to connect their smartphone BMS App to the proxy and perform one specific UI action (e.g. *"Connect JK App v6"* or *"Change Cell OVP to 4.22 V"*).
4. Call `bms_mitm_get_packets(since_seq=last_seq, decode=True, reassemble_jk=True)` to inspect the exact bidirectional sequence, timestamps, and decoded payloads.
5. Call `bms_mitm_save_capture(filename="jk_v6_handshake")` only if you want to persist the capture to disk.

### Playbook B — Standalone Direct-BMS Probing (No Smartphone Needed)
1. Call `bms_mitm_scan(target_type="jbd")` → `bms_mitm_connect(0)`.
2. Use `bms_protocol_build_frame(protocol="jbd", operation="read", register_or_cmd=0x03)` to get a guaranteed-valid checksummed hex frame.
3. Call `bms_mitm_inject(target="bms", hex_payload=frame["hex"], wait_response_ms=400)` — `captured_events` immediately contains the real BMS's notification!
4. Keep `allow_writes=False` (default) during read discovery so no accidental EEPROM write reaches physical battery hardware.

### Playbook C — Automated 4-BMS Simulator Regression Testing
1. Call `bms_switch_mode("jbd")` (or `"ant"`, `"daly"`, `"jk"`).
2. Configure baseline via `bms_sim_set(vcell=3.95, celldiff_mv=60, current_a=0, autoprot=True)`.
3. Drive `vcell=4.30` via `bms_sim_set(vcell=4.30)` and verify in the returned JSON state that `chg == 0` (Charge MOSFET cut off), `alarm != "0x0"`, and `errcnt` incremented.
4. Recover `vcell=4.05` and verify hysteresis recovery (`chg == 1`, `alarm == "0x0"`).
5. Call `bms_release_port()` when done so the Browser WebUI can reconnect.
