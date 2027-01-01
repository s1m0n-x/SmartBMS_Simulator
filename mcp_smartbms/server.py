"""Universal Stdio MCP Server for SmartBMS_Simulator (5-in-1 ESP32-C3-Zero).

Compatible out-of-the-box with Antigravity, Claude Code / Claude Desktop, Cursor,
VS Code (GitHub Copilot), Windsurf, Cline, and any standard stdio MCP client.
"""
from __future__ import annotations

import json
import os
import sys
import time
from typing import Any, Dict, List, Optional

# Ensure sibling imports work regardless of CWD
HERE = os.path.dirname(os.path.abspath(__file__))
PROJECT_ROOT = os.path.dirname(os.path.dirname(HERE))
if HERE not in sys.path:
    sys.path.insert(0, HERE)

from mcp.server import MCPServer
from protocols import (
    build_frame,
    classify_bms_write_risk,
    clean_hex,
    decode_packet,
    reassemble_jk_packets,
    to_hex,
)
from serial_bridge import PortLockedOrNotFoundError, SmartBmsSerialBridge

GUIDE_PATH = os.path.join(HERE, "AI_PROTOCOL_GUIDE.md")

SERVER_INSTRUCTIONS = (
    "SmartBMS 5-in-1 Hardware & Protocol MCP Server (Waveshare ESP32-C3-Zero, USB-CDC 115200).\n"
    "You control a real ESP32-C3-Zero running either one of 4 BLE BMS Simulators ('jbd', 'ant', 'daly', 'jk') "
    "or a live BLE Man-in-the-Middle Proxy/Probe Sniffer ('mitm').\n\n"
    "## 1. Connection & Port Handover\n"
    "- Zero-config USB auto-discovery (VID:PID 303A:1001 + JSON handshake). Always start with `bms_status()`.\n"
    "- If `COM` port is locked by the Browser WebUI, ask the user to click the `AI / MCP` button in the WebUI Top-Bar.\n"
    "- Always call `bms_release_port()` when you finish your session so the user can resume the WebUI with 1 click.\n\n"
    "## 2. Core Workflows\n"
    "- **Simulator Testing (`jbd`, `ant`, `daly`, `jk`):** Call `bms_switch_mode(mode=...)`, then `bms_sim_set(...)` "
    "(voltage, current, soc, cell_diff_mv, chg_mos, dsg_mos, bal_mos, temps, cycles) or `bms_sim_fault(...)` to test BMS apps/clients.\n"
    "- **Smartphone-to-BMS MITM Sniffing (`mitm`):**\n"
    "  1. `bms_switch_mode('mitm')` -> `bms_mitm_scan(target_type='jbd'|'ant'|'jk'|'daly')`.\n"
    "  2. `bms_mitm_connect(device_index_or_mac=...)` (starts proxy BLE hotspot: `JBD-c3`, `ant-c3`, `jK-c3`, `DL-c3`).\n"
    "  3. Ask user to connect their BMS app to the proxy hotspot, then inspect decoded traffic with `bms_mitm_get_packets(...)`.\n"
    "- **Standalone Direct-BMS Probing (No Phone Needed):**\n"
    "  1. Connect directly with `bms_mitm_scan(...)` -> `bms_mitm_connect(...)`.\n"
    "  2. Use `bms_protocol_helper(...)` to build valid CRC-checked frames, send them via `bms_mitm_inject(target='bms', ...)`, "
    "and read immediate decoded replies (`captured_events`).\n"
    "  3. Save captures on request via `bms_mitm_save_capture(...)`.\n\n"
    "## 3. Safety & Protocol Rules\n"
    "- Physical BMS Write-Safety: `bms_mitm_inject(target='bms')` blocks non-read frames by default unless `allow_writes=True` "
    "or `bms_set_write_policy(unrestricted=True)` was explicitly approved by the user.\n"
    "- JK BMS Handshake: Send `0x97` (`AA5590EB97000000000000000000000000000011`) first to wake `0x03` Device Info, then `0x96` for `0x01`/`0x02`.\n"
    "- Read the MCP resource `smartbms://guide/full` (or `jbd`/`ant`/`daly`/`jk`/`mitm`) before crafting custom raw frames."
)

mcp = MCPServer("SmartBMS-MCP", instructions=SERVER_INSTRUCTIONS)
bridge = SmartBmsSerialBridge(max_packets=10000, sim_idle_release_sec=15.0)


def _json_out(payload: Dict[str, Any]) -> str:
    return json.dumps(payload, indent=2, ensure_ascii=False)


def _load_guide_section(marker: str = "") -> str:
    if not os.path.isfile(GUIDE_PATH):
        return "AI_PROTOCOL_GUIDE.md not found."
    with open(GUIDE_PATH, "r", encoding="utf-8") as f:
        text = f.read()
    if not marker:
        return text
    idx = text.find(marker)
    if idx < 0:
        return text
    next_sec = text.find("\n---\n", idx + len(marker))
    return text[idx:next_sec].strip() if next_sec > 0 else text[idx:].strip()


# ---------------------------------------------------------------------------
# MCP Resources (Fast AI Learning & Protocol Cheat-Sheets)
# ---------------------------------------------------------------------------

@mcp.resource("smartbms://guide/full")
def resource_full_guide() -> str:
    """Complete SmartBMS 5-in-1 architecture, protocol specifications (JBD/ANT/Daly/JK), and AI testing playbooks."""
    return _load_guide_section("")


@mcp.resource("smartbms://protocol/jbd")
def resource_jbd_spec() -> str:
    """JBD / Xiaoxiang BLE protocol framing, checksum formula, factory mode sequence, and 0x03/0x04 byte offsets."""
    return _load_guide_section("### 2.1 JBD")


@mcp.resource("smartbms://protocol/ant")
def resource_ant_spec() -> str:
    """ANT Smart BMS BLE v1 (140-byte 0xDB) and v2 (0x7E 0xA1 CRC16-Modbus) protocol cheat-sheet."""
    return _load_guide_section("### 2.2 ANT")


@mcp.resource("smartbms://protocol/daly")
def resource_daly_spec() -> str:
    """Daly Smart BMS BLE Modbus D2, Engineering P81 (0x81/0x51), Classic A5 framing, and Red App advertising rule."""
    return _load_guide_section("### 2.3 Daly")


@mcp.resource("smartbms://protocol/jk")
def resource_jk_spec() -> str:
    """JK Smart BMS 20-byte command format, 0x97 MAC auth hack, and 300-byte Record 0x01/0x02/0x03 layout."""
    return _load_guide_section("### 2.4 JK")


@mcp.resource("smartbms://guide/playbooks")
def resource_playbooks() -> str:
    """Step-by-step AI playbooks for MITM app sniffing, standalone BMS probing, and 4-BMS simulator regression tests."""
    return _load_guide_section("## 3. Recommended AI Workflows")


# ---------------------------------------------------------------------------
# Connection, Status & Mode Management Tools
# ---------------------------------------------------------------------------

@mcp.tool()
def bms_status(port: str = "") -> str:
    """Auto-discover the ESP32-C3-Zero SmartBMS board (or use 'port' e.g. 'COM8') and return active mode, live JSON telemetry/MITM state, buffer count, and write-safety policy."""
    try:
        snap = bridge.query_json(preferred_port=port)
        return _json_out({
            "ok": True,
            "port": bridge.port_name,
            "port_open": bridge.is_open(),
            "active_mode": bridge.active_mode,
            "write_policy": "unrestricted" if bridge.unrestricted_writes else "confirm_writes_required",
            "buffered_mitm_packets": len(bridge.packets),
            "state": snap,
        })
    except PortLockedOrNotFoundError as exc:
        return _json_out({"ok": False, "error": str(exc)})


@mcp.tool()
def bms_release_port() -> str:
    """Send 'api off' and immediately close the USB COM port so the Browser WebUI (or external Serial Monitor) can reconnect without rebooting."""
    res = bridge.release_port()
    return _json_out({"ok": True, **res})


@mcp.tool()
def bms_switch_mode(mode: str, port: str = "") -> str:
    """Switch the 5-in-1 firmware live between 'jbd', 'ant', 'daly', 'jk', or 'mitm' (handles USB-CDC reboot and auto-reconnects)."""
    try:
        res = bridge.switch_mode(mode, preferred_port=port)
        return _json_out({"ok": True, **res})
    except (ValueError, PortLockedOrNotFoundError) as exc:
        return _json_out({"ok": False, "error": str(exc)})


@mcp.tool()
def bms_set_write_policy(unrestricted: bool) -> str:
    """Configure physical-BMS active injection safety policy for this session.
    - unrestricted=False (default): Read-only polls execute immediately; write/factory/custom frames to target='bms' require allow_writes=True per call.
    - unrestricted=True: All hex injections to target='bms' execute without requiring allow_writes=True.
    """
    bridge.unrestricted_writes = bool(unrestricted)
    return _json_out({
        "ok": True,
        "unrestricted_writes": bridge.unrestricted_writes,
        "policy": "unrestricted" if bridge.unrestricted_writes else "confirm_writes_required",
    })


# ---------------------------------------------------------------------------
# 4-BMS Simulator Control & Automated Testing Tools (JBD, ANT, Daly, JK)
# ---------------------------------------------------------------------------

@mcp.tool()
def bms_sim_set(
    vcell: Optional[float] = None,
    celldiff_mv: Optional[int] = None,
    current_a: Optional[float] = None,
    soc: Optional[int] = None,
    cell_count: Optional[int] = None,
    capacity_ah: Optional[float] = None,
    mos_temp_c: Optional[float] = None,
    ntc1_temp_c: Optional[float] = None,
    ntc2_temp_c: Optional[float] = None,
    chg_mos: Optional[bool] = None,
    dsg_mos: Optional[bool] = None,
    bal_mos: Optional[bool] = None,
    autoprot: Optional[bool] = None,
    cycles: Optional[int] = None,
    chemistry: Optional[str] = None,
    save_nvs: bool = False,
) -> str:
    """Batch-update one or more live parameters on the active BMS Simulator (JBD, ANT, Daly, or JK) and return the updated JSON snapshot.
    - chemistry: optional 'lion' (NMC), 'lfp' (LiFePO4), or 'lto'.
    - save_nvs: if True, persists changes permanently via 'sim save'.
    """
    try:
        bridge.ensure_connected()
        if bridge.active_mode == "mitm":
            return _json_out({"ok": False, "error": "Board is currently in 'mitm' mode. Call bms_switch_mode('jbd'|'ant'|'daly'|'jk') first."})

        cmds: List[str] = []
        if chemistry:
            c = chemistry.strip().lower()
            if c not in ("lion", "lfp", "lto"):
                return _json_out({"ok": False, "error": "chemistry must be 'lion', 'lfp', or 'lto'."})
            cmds.append(f"sim preset {c}")
        if cell_count is not None:
            cmds.append(f"set cellstring {int(cell_count)}")
        if capacity_ah is not None:
            cmds.append(f"set capacity {capacity_ah:.1f}")
        if autoprot is not None:
            cmds.append(f"autoprot {'on' if autoprot else 'off'}")
        if celldiff_mv is not None:
            cmds.append(f"set celldiff {int(celldiff_mv)}")
        if vcell is not None:
            cmds.append(f"set vcell {vcell:.3f}")
        if current_a is not None:
            cmds.append(f"set current {current_a:.2f}")
        if soc is not None:
            cmds.append(f"set soc {int(soc)}")
        if mos_temp_c is not None:
            cmds.append(f"set temp mos {mos_temp_c:.1f}")
        if ntc1_temp_c is not None:
            cmds.append(f"set temp t1 {ntc1_temp_c:.1f}")
        if ntc2_temp_c is not None:
            cmds.append(f"set temp t2 {ntc2_temp_c:.1f}")
        if chg_mos is not None:
            cmds.append(f"chgmos {'on' if chg_mos else 'off'}")
        if dsg_mos is not None:
            cmds.append(f"dsgmos {'on' if dsg_mos else 'off'}")
        if bal_mos is not None:
            cmds.append(f"balmos {'on' if bal_mos else 'off'}")
        if cycles is not None:
            cmds.append(f"set cycles {int(cycles)}")
        if save_nvs:
            cmds.append("sim save")

        for cmd in cmds:
            bridge.send_cli(cmd, settle_sec=0.04, fetch_json=False)
        snap = bridge.query_json()
        return _json_out({"ok": True, "applied_commands": cmds, "state": snap})
    except PortLockedOrNotFoundError as exc:
        return _json_out({"ok": False, "error": str(exc)})


@mcp.tool()
def bms_sim_fault(action: str = "set", bit: int = 0, kind: str = "alarm", value: int = 1) -> str:
    """Inject or clear protection alarm / warning bits on the active BMS Simulator.
    - action: 'set' (sets bit to value 0/1) or 'clear_all' (clears all alarm & warning bits).
    - kind: 'alarm' (all 4 BMS) or 'warn' (ANT warnings).
    Note: When 'autoprot' (Live Protection) is ON, live threshold evaluation may override manual bits; turn autoprot=False in bms_sim_set for pure manual bit injection.
    """
    try:
        act = action.strip().lower()
        if act in ("clear", "clear_all"):
            res = bridge.send_cli("bit clear", settle_sec=0.06, fetch_json=True)
        else:
            k = "warn" if kind.strip().lower().startswith("warn") else "alarm"
            res = bridge.send_cli(f"bit {k} {int(bit)} {1 if value else 0}", settle_sec=0.06, fetch_json=True)
        return _json_out({"ok": True, **res})
    except PortLockedOrNotFoundError as exc:
        return _json_out({"ok": False, "error": str(exc)})


@mcp.tool()
def bms_sim_cli(command: str) -> str:
    """Execute any raw SmartBMS Simulator CLI command (e.g. 'set cell 2 4.180', 'balsim start', 'set errcnt 3 5', 'sim reset', 'heap') and return console output + updated JSON state."""
    try:
        res = bridge.send_cli(command, settle_sec=0.1, fetch_json=True)
        return _json_out({"ok": True, **res})
    except PortLockedOrNotFoundError as exc:
        return _json_out({"ok": False, "error": str(exc)})


# ---------------------------------------------------------------------------
# BLE MITM Proxy Sniffer & Direct Physical-BMS Probe Tools
# ---------------------------------------------------------------------------

@mcp.tool()
def bms_mitm_scan(target_type: str, duration_sec: int = 5, jk_auth_hack: Optional[bool] = None) -> str:
    """Scan nearby physical BLE BMS devices for 'jbd', 'ant', 'daly', or 'jk' (automatically switches board to 'mitm' mode if needed)."""
    try:
        t = target_type.strip().lower()
        if t not in ("jbd", "ant", "daly", "jk"):
            return _json_out({"ok": False, "error": "target_type must be 'jbd', 'ant', 'daly', or 'jk'."})
        res = bridge.mitm_scan(t, duration_sec=duration_sec, jk_auth_hack=jk_auth_hack)
        return _json_out(res)
    except PortLockedOrNotFoundError as exc:
        return _json_out({"ok": False, "error": str(exc)})


@mcp.tool()
def bms_mitm_connect(device_index_or_mac: str, target_type: str = "", jk_auth_hack: Optional[bool] = None) -> str:
    """Connect the ESP32-C3 MITM client to a scanned physical BMS (by index '0' or MAC 'AA:BB:CC:DD:EE:FF') and start proxy advertising + continuous RAM packet capture.
    Works both for Smartphone-to-BMS MITM sniffing AND standalone AI-to-BMS direct probing without a smartphone.
    """
    try:
        res = bridge.mitm_connect(device_index_or_mac, target_type=target_type, jk_auth_hack=jk_auth_hack)
        return _json_out(res)
    except PortLockedOrNotFoundError as exc:
        return _json_out({"ok": False, "error": str(exc)})


@mcp.tool()
def bms_mitm_disconnect(release_usb_port: bool = False) -> str:
    """Disconnect from the physical BMS and stop proxy advertising without rebooting. Set release_usb_port=True to also free the COM port for the Browser WebUI."""
    try:
        res = bridge.mitm_disconnect(release_usb_port=release_usb_port)
        return _json_out(res)
    except PortLockedOrNotFoundError as exc:
        return _json_out({"ok": False, "error": str(exc)})


@mcp.tool()
def bms_mitm_get_packets(
    since_seq: int = 0,
    limit: int = 100,
    direction: str = "all",
    decode: bool = True,
    reassemble_jk: bool = True,
) -> str:
    """Read captured BLE MITM packets from the 10,000-packet RAM ringbuffer.
    - since_seq: return only packets with seq > since_seq (pass last_seq from previous call for live incremental analysis).
    - direction: 'all', 'app2bms' (includes inj2bms), or 'bms2app' (includes inj2app & reads).
    - decode: attach automatic JBD/ANT/Daly/JK frame & CRC decoding.
    - reassemble_jk: combine fragmented JK notifications into complete 300-byte Record 0x01/0x02/0x03 frames.
    """
    raw_list = [dict(p) for p in list(bridge.packets) if p.get("seq", 0) > since_seq]

    dir_f = direction.strip().lower()
    if dir_f in ("app2bms", "tx"):
        raw_list = [p for p in raw_list if p.get("dir") in ("app2bms", "inj2bms")]
    elif dir_f in ("bms2app", "rx"):
        raw_list = [p for p in raw_list if p.get("dir") in ("bms2app", "bms2app_read", "inj2app")]

    if reassemble_jk:
        raw_list = reassemble_jk_packets(raw_list)

    total_matching = len(raw_list)
    lim = max(1, min(500, int(limit)))
    sliced = raw_list[:lim]

    prev_ts: Optional[int] = None
    for pkt in sliced:
        ts = pkt.get("ts")
        if isinstance(ts, int):
            pkt["delta_ms"] = (ts - prev_ts) if prev_ts is not None else 0
            prev_ts = ts
        if decode and "decoded" not in pkt:
            pkt["decoded"] = decode_packet(pkt.get("target", "auto"), pkt.get("dir", ""), pkt.get("hex", ""))

    last_seq = bridge.packets[-1]["seq"] if bridge.packets else since_seq
    return _json_out({
        "ok": True,
        "returned_count": len(sliced),
        "total_matching": total_matching,
        "buffer_total": len(bridge.packets),
        "latest_seq": last_seq,
        "packets": sliced,
    })


@mcp.tool()
def bms_mitm_clear_packets() -> str:
    """Clear all captured packets from the MCP RAM ringbuffer."""
    count = len(bridge.packets)
    bridge.packets.clear()
    return _json_out({"ok": True, "cleared_packets": count})


@mcp.tool()
def bms_mitm_inject(
    target: str,
    hex_payload: str,
    wait_response_ms: int = 350,
    allow_writes: bool = False,
    decode_responses: bool = True,
) -> str:
    """Actively inject a hex BLE GATT packet to either the physical BMS ('bms') or connected Smartphone App ('app') and capture any immediate reply packets.
    - Safety Guard: Injecting to target='bms' checks whether the frame is a known read-only poll. Write/factory/custom frames are blocked unless allow_writes=True OR bms_set_write_policy(unrestricted=True) is active.
    """
    tgt = target.strip().lower()
    if tgt not in ("bms", "app"):
        return _json_out({"ok": False, "error": "target must be 'bms' (physical BMS) or 'app' (smartphone app)."})

    try:
        raw_bytes = clean_hex(hex_payload)
    except ValueError as exc:
        return _json_out({"ok": False, "error": str(exc)})
    if not raw_bytes:
        return _json_out({"ok": False, "error": "Empty hex_payload."})

    proto_hint = str(bridge.last_json.get("target") or bridge.last_mitm_state.get("target") or "auto")
    risk, risk_reason = classify_bms_write_risk(proto_hint, raw_bytes)

    if tgt == "bms" and risk != "read" and not allow_writes and not bridge.unrestricted_writes:
        return _json_out({
            "ok": False,
            "blocked_by_write_guard": True,
            "classification": risk,
            "reason": risk_reason,
            "hint": "Pass allow_writes=True on this call if you intentionally want to write to the physical BMS, or call bms_set_write_policy(unrestricted=True) to unlock the session.",
        })

    try:
        res = bridge.mitm_inject(tgt, to_hex(raw_bytes), wait_response_ms=wait_response_ms)
        events = res.get("captured_events", [])
        if reassemble_jk := (proto_hint == "jk"):
            events = reassemble_jk_packets(events)
        if decode_responses:
            for ev in events:
                if "decoded" not in ev:
                    ev["decoded"] = decode_packet(ev.get("target", proto_hint), ev.get("dir", ""), ev.get("hex", ""))
        res["captured_events"] = events
        res["classification"] = {"risk": risk, "reason": risk_reason}
        return _json_out(res)
    except PortLockedOrNotFoundError as exc:
        return _json_out({"ok": False, "error": str(exc)})


@mcp.tool()
def bms_protocol_helper(
    action: str,
    protocol: str = "auto",
    operation: str = "read",
    register_or_cmd: int = 0,
    hex_data: str = "",
    direction: str = "app2bms",
) -> str:
    """Offline protocol frame builder, checksum calculator, and packet decoder (no USB connection required).
    - action='build': builds a valid checksummed frame for protocol='jbd'|'ant'|'daly'|'jk' (e.g. operation='read', register_or_cmd=3).
    - action='decode': decodes hex_data and verifies its CRC/checksum.
    """
    try:
        act = action.strip().lower()
        if act == "build":
            return _json_out({"ok": True, **build_frame(protocol, operation, register_or_cmd, hex_data)})
        if act == "decode":
            raw = clean_hex(hex_data)
            risk, reason = classify_bms_write_risk(protocol, raw)
            return _json_out({
                "ok": True,
                "decoded": decode_packet(protocol, direction, hex_data),
                "write_classification": {"risk": risk, "reason": reason},
            })
        return _json_out({"ok": False, "error": "action must be 'build' or 'decode'."})
    except Exception as exc:
        return _json_out({"ok": False, "error": str(exc)})


@mcp.tool()
def bms_mitm_save_capture(filename: str, output_dir: str = "", fmt: str = "both") -> str:
    """Explicitly save the current RAM packet ringbuffer to disk (nothing is written to disk unless this tool is called).
    - filename: base filename without extension (e.g. 'jk_v6_settings_sniff').
    - output_dir: optional target folder; defaults to 'docs/dev/re_archive/captures' inside the project.
    - fmt: 'jsonl' (structured + decoded), 'log' (human-readable MITM transcript), or 'both'.
    """
    pkts = [dict(p) for p in list(bridge.packets)]
    if not pkts:
        return _json_out({"ok": False, "error": "Packet buffer is empty — nothing to save."})

    safe_base = "".join(c for c in os.path.basename(filename) if c.isalnum() or c in ("_", "-", ".")).strip(".")
    if not safe_base:
        safe_base = f"mitm_capture_{int(time.time())}"

    target_dir = output_dir.strip() or os.path.join(PROJECT_ROOT, "docs", "dev", "re_archive", "captures")
    os.makedirs(target_dir, exist_ok=True)

    written_files: List[str] = []
    mode_fmt = fmt.strip().lower()

    if mode_fmt in ("jsonl", "both"):
        jsonl_path = os.path.join(target_dir, f"{safe_base}.jsonl")
        with open(jsonl_path, "w", encoding="utf-8") as f:
            for p in pkts:
                row = dict(p)
                row["decoded"] = decode_packet(row.get("target", "auto"), row.get("dir", ""), row.get("hex", ""))
                f.write(json.dumps(row, ensure_ascii=False) + "\n")
        written_files.append(jsonl_path)

    if mode_fmt in ("log", "both"):
        log_path = os.path.join(target_dir, f"{safe_base}.log")
        with open(log_path, "w", encoding="utf-8") as f:
            f.write(f"# SmartBMS MITM Capture ({len(pkts)} packets)\n")
            for p in pkts:
                d_lbl = {
                    "app2bms": "APP -> BMS",
                    "bms2app": "BMS -> APP",
                    "bms2app_read": "APP <- BMS (Read)",
                    "inj2bms": "INJ -> BMS",
                    "inj2app": "INJ -> APP",
                }.get(p.get("dir", ""), p.get("dir", "PKT"))
                raw_b = clean_hex(p.get("hex", ""))
                spaced = to_hex(raw_b, " ")
                dec = decode_packet(p.get("target", "auto"), p.get("dir", ""), p.get("hex", ""))
                f.write(f"[{p.get('ts', 0):8d} ms | #{p.get('seq', 0):04d}] {d_lbl} [{len(raw_b)}]: {spaced}\n")
                if dec.get("frame_type") != "raw_chunk":
                    f.write(f"      DECODED: {json.dumps(dec, ensure_ascii=False)}\n")
        written_files.append(log_path)

    return _json_out({"ok": True, "packet_count": len(pkts), "files": written_files})


if __name__ == "__main__":
    mcp.run()
