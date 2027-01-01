"""Protocol framing, checksums, decoders, JK 300B reassembly, and write-safety classifier
for JBD (Xiaoxiang), ANT (v1/v2), Daly (Modbus D2/P81 & Classic A5), and JK BMS.
"""
from __future__ import annotations

import struct
from typing import Any, Dict, List, Optional, Tuple


# ---------------------------------------------------------------------------
# Checksums & Hex Utilities
# ---------------------------------------------------------------------------

def clean_hex(hex_str: str) -> bytes:
    """Parse hex string accepting spaces, colons, dashes, commas, or 0x prefixes."""
    if not hex_str:
        return b""
    s = hex_str.strip()
    for token in ("0x", "0X", " ", ":", "-", ",", "\t", "\r", "\n"):
        s = s.replace(token, "")
    if len(s) % 2 != 0:
        raise ValueError(f"Odd-length hex string ({len(s)} nibbles): {hex_str!r}")
    return bytes.fromhex(s)


def to_hex(data: bytes, sep: str = "") -> str:
    if not sep:
        return data.hex().upper()
    return sep.join(f"{b:02X}" for b in data)


def sum8(data: bytes) -> int:
    return sum(data) & 0xFF


def jbd_checksum(body: bytes) -> int:
    """JBD 16-bit checksum over [reg, len, ...payload] (or [status, len, ...payload])."""
    return (0x10000 - (sum(body) & 0xFFFF)) & 0xFFFF


def crc16_modbus(data: bytes) -> int:
    """Standard Modbus CRC-16 (poly 0xA001, init 0xFFFF). Returned as uint16 integer."""
    crc = 0xFFFF
    for b in data:
        crc ^= b
        for _ in range(8):
            if crc & 1:
                crc = (crc >> 1) ^ 0xA001
            else:
                crc >>= 1
    return crc & 0xFFFF


# ---------------------------------------------------------------------------
# Register / Command Name Lookup Tables
# ---------------------------------------------------------------------------

JBD_REG_NAMES: Dict[int, str] = {
    0x00: "Enter Factory Mode",
    0x01: "Exit Factory / Save EEPROM",
    0x03: "Basic Info & Telemetry",
    0x04: "Cell Voltages",
    0x05: "Hardware Version",
    0x10: "Design Capacity",
    0x11: "Cycle Capacity",
    0x12: "Full Charge Volt (100%)",
    0x13: "End of Discharge Volt (0%)",
    0x14: "Discharging Rate",
    0x15: "Manufacture Date",
    0x16: "Serial Number",
    0x17: "Cycle Count",
    0x18: "Charge OTP Trigger",
    0x19: "Charge OTP Release",
    0x1A: "Charge UTP Trigger",
    0x1B: "Charge UTP Release",
    0x1C: "Discharge OTP Trigger",
    0x1D: "Discharge OTP Release",
    0x1E: "Discharge UTP Trigger",
    0x1F: "Discharge UTP Release",
    0x20: "Pack OVP Trigger",
    0x21: "Pack OVP Release",
    0x22: "Pack UVP Trigger",
    0x23: "Pack UVP Release",
    0x24: "Cell OVP Trigger",
    0x25: "Cell OVP Release",
    0x26: "Cell UVP Trigger",
    0x27: "Cell UVP Release",
    0x28: "Charge OCP",
    0x29: "Discharge OCP",
    0x2A: "Balance Start Voltage",
    0x2B: "Balance Precision Delta",
    0x2D: "Function Config Bits",
    0x2E: "NTC Sensor Enable Mask",
    0x2F: "Cell String Count",
    0x36: "Hardware Cell OVP",
    0x37: "Hardware Cell UVP",
    0xAA: "Shutdown / Error Counters",
    0xE1: "MOSFET Software Control",
}

JK_REG_NAMES: Dict[int, str] = {
    0x01: "Smart Sleep Volt",
    0x02: "Cell UVP",
    0x03: "Cell UVPR",
    0x04: "Cell OVP",
    0x05: "Cell OVPR",
    0x06: "Balance Trigger Delta",
    0x07: "SOC 100% Volt",
    0x08: "SOC 0% Volt",
    0x09: "Cell RCV",
    0x0A: "Cell RFV",
    0x0B: "Power Off Volt",
    0x0C: "Continuous Charge Current",
    0x0F: "Continuous Discharge Current",
    0x13: "Max Balance Current",
    0x14: "Charge OTP",
    0x16: "Discharge OTP",
    0x18: "Charge UTP",
    0x1A: "MOS OTP",
    0x1C: "Cell String Count",
    0x1D: "Charge MOS Switch",
    0x1E: "Discharge MOS Switch",
    0x1F: "Balancer Switch",
    0x20: "Nominal Capacity",
    0x22: "Balance Start Volt",
    0x96: "Poll Cell Telemetry / Settings",
    0x97: "Activate / Device Info Handshake",
}


# ---------------------------------------------------------------------------
# Frame Builders
# ---------------------------------------------------------------------------

def build_frame(
    protocol: str,
    operation: str,
    register_or_cmd: int = 0,
    data_hex: str = "",
) -> Dict[str, Any]:
    """Construct a valid checksummed BMS protocol frame and return hex + metadata."""
    proto = protocol.strip().lower()
    op = operation.strip().lower()
    payload = clean_hex(data_hex) if data_hex else b""

    if proto == "jbd":
        if op in ("read", "r", "0xa5"):
            action = 0xA5
            payload = b""
        elif op in ("write", "w", "0x5a"):
            action = 0x5A
        elif op == "enter_factory":
            action, register_or_cmd, payload = 0x5A, 0x00, b"\x56\x78"
        elif op == "exit_factory_save":
            action, register_or_cmd, payload = 0x5A, 0x01, b"\x28\x28"
        elif op == "exit_factory_nosave":
            action, register_or_cmd, payload = 0x5A, 0x01, b"\x00\x00"
        else:
            raise ValueError("JBD operation must be 'read', 'write', 'enter_factory', 'exit_factory_save', or 'exit_factory_nosave'.")
        body = bytes([register_or_cmd & 0xFF, len(payload) & 0xFF]) + payload
        chk = jbd_checksum(body)
        frame = bytes([0xDD, action]) + body + struct.pack(">H", chk) + b"\x77"

    elif proto == "daly":
        if op in ("modbus_read", "read", "d2_read", "p81_read"):
            addr = 0x81 if op == "p81_read" else 0xD2
            count = struct.unpack(">H", payload[:2])[0] if len(payload) >= 2 else 1
            body = struct.pack(">BBHH", addr, 0x03, register_or_cmd & 0xFFFF, count & 0xFFFF)
            crc = crc16_modbus(body)
            frame = body + struct.pack("<H", crc)
        elif op in ("modbus_write", "write", "d2_write", "p81_write"):
            addr = 0x81 if op == "p81_write" else 0xD2
            if len(payload) != 2:
                raise ValueError("Daly single-register write requires 2-byte data_hex (e.g. '0E74').")
            val = struct.unpack(">H", payload)[0]
            body = struct.pack(">BBHH", addr, 0x06, register_or_cmd & 0xFFFF, val)
            crc = crc16_modbus(body)
            frame = body + struct.pack("<H", crc)
        elif op in ("a5_read", "classic_read"):
            cmd = (register_or_cmd & 0xFF) or 0x90
            body = bytes([0xA5, 0x40, cmd, 0x08]) + (payload.ljust(8, b"\x00")[:8])
            frame = body + bytes([sum8(body)])
        else:
            raise ValueError("Daly operation must be 'modbus_read', 'p81_read', 'modbus_write', 'p81_write', or 'a5_read'.")

    elif proto == "jk":
        if op in ("activate", "0x97"):
            cmd, length, data4 = 0x97, 0x00, b"\x00\x00\x00\x00"
        elif op in ("poll", "read", "0x96"):
            cmd, length, data4 = 0x96, 0x00, b"\x00\x00\x00\x00"
        elif op in ("write_u32", "write"):
            cmd = register_or_cmd & 0xFF
            length = 0x04
            if len(payload) == 4:
                data4 = payload
            else:
                raise ValueError("JK write_u32 requires 4-byte little-endian data_hex (e.g. 'B80B0000' for 3000).")
        else:
            raise ValueError("JK operation must be 'activate' (0x97), 'poll' (0x96), or 'write_u32'.")
        head = bytes([0xAA, 0x55, 0x90, 0xEB, cmd, length]) + data4 + (b"\x00" * 9)
        frame = head + bytes([sum8(head)])

    elif proto == "ant":
        if op in ("read_v1", "poll_v1", "read"):
            frame = bytes([0xDB, 0xDB, 0x00, 0x00, 0x00, 0x00])
        elif op in ("read_v2", "poll_v2"):
            # 7E A1 01 <offset_le> <len> CRC16_LE AA 55
            addr = register_or_cmd & 0xFFFF
            rlen = payload[0] if payload else 0x00
            core = struct.pack("<BBHB", 0x7E, 0xA1, addr, rlen)
            # Standard v2 request: 7E A1 <op=0x01> <addr_le:2> <cnt:1> <crc_le:2> AA 55
            core = bytes([0x7E, 0xA1, 0x01, addr & 0xFF, (addr >> 8) & 0xFF, rlen])
            crc = crc16_modbus(core[1:])
            frame = core + struct.pack("<H", crc) + b"\xAA\x55"
        elif op in ("cmd_v1", "write_v1"):
            if len(payload) != 2:
                raise ValueError("ANT v1 command requires 2-byte data_hex.")
            b3, b4 = payload[0], payload[1]
            cmd = register_or_cmd & 0xFF
            chk = (cmd + b3 + b4) & 0xFF
            frame = bytes([0x5A, 0x5A, cmd, b3, b4, chk])
        else:
            raise ValueError("ANT operation must be 'read_v1', 'read_v2', or 'cmd_v1'.")
    else:
        raise ValueError(f"Unsupported protocol {protocol!r}. Expected jbd, ant, daly, or jk.")

    risk, risk_reason = classify_bms_write_risk(proto, frame)
    return {
        "protocol": proto,
        "operation": op,
        "len": len(frame),
        "hex": to_hex(frame),
        "hex_spaced": to_hex(frame, " "),
        "risk": risk,
        "risk_reason": risk_reason,
    }


# ---------------------------------------------------------------------------
# Write-Safety Classifier (Guards Active Injections to Physical BMS)
# ---------------------------------------------------------------------------

def classify_bms_write_risk(protocol: str, frame: bytes) -> Tuple[str, str]:
    """Return ('read', reason) ONLY for verified read-only polling frames; else ('write', reason)."""
    if not frame:
        return ("write", "Empty payload")

    p = (protocol or "auto").lower()

    # JBD: DD A5 <reg> 00 <chk_hi> <chk_lo> 77 is strictly a read request
    if p in ("jbd", "auto") and len(frame) >= 7 and frame[0] == 0xDD and frame[-1] == 0x77:
        if frame[1] == 0xA5 and frame[3] == 0x00:
            return ("read", f"JBD read register 0x{frame[2]:02X} ({JBD_REG_NAMES.get(frame[2], 'Register')})")
        if frame[1] == 0x5A:
            return ("write", f"JBD write register 0x{frame[2]:02X} ({JBD_REG_NAMES.get(frame[2], 'Register')})")

    # Daly Modbus (D2 / 81) or Classic (A5)
    if p in ("daly", "auto"):
        if len(frame) == 8 and frame[0] in (0xD2, 0x81) and frame[1] == 0x03:
            reg, cnt = struct.unpack(">HH", frame[2:6])
            return ("read", f"Daly Modbus 0x03 read {cnt} regs from 0x{reg:04X}")
        if len(frame) >= 8 and frame[0] in (0xD2, 0x81) and frame[1] in (0x06, 0x10):
            reg = struct.unpack(">H", frame[2:4])[0]
            return ("write", f"Daly Modbus 0x{frame[1]:02X} write at register 0x{reg:04X}")
        if len(frame) == 13 and frame[0] == 0xA5 and frame[1] in (0x40, 0x80) and 0x90 <= frame[2] <= 0x98:
            return ("read", f"Daly Classic 0xA5 telemetry poll 0x{frame[2]:02X}")

    # JK 20-byte command
    if p in ("jk", "auto") and len(frame) == 20 and frame[:4] == b"\xAA\x55\x90\xEB":
        cmd = frame[4]
        if cmd in (0x96, 0x97):
            return ("read", f"JK read/poll command 0x{cmd:02X}")
        return ("write", f"JK setting/control write 0x{cmd:02X} ({JK_REG_NAMES.get(cmd, 'Unknown')})")

    # ANT v1 / v2
    if p in ("ant", "auto"):
        if frame == b"\xDB\xDB\x00\x00\x00\x00":
            return ("read", "ANT v1 live telemetry poll (0xDB)")
        if len(frame) >= 10 and frame[:2] == b"\x7E\xA1" and frame[-2:] == b"\xAA\x55":
            op = frame[2]
            if op in (0x01, 0x02, 0x11):
                return ("read", f"ANT v2 read op 0x{op:02X}")
            return ("write", f"ANT v2 write/control op 0x{op:02X}")
        if len(frame) >= 4 and frame[:2] == b"\x5A\x5A":
            return ("write", f"ANT v1 control/write command 0x{frame[2]:02X}")

    return ("write", "Unrecognized or custom raw frame (treated as write for physical BMS safety)")


# ---------------------------------------------------------------------------
# Packet Decoder & JK 300-Byte Reassembler
# ---------------------------------------------------------------------------

def decode_jk_300b_record(buf: bytes) -> Dict[str, Any]:
    """Decode a full 300-byte JK BMS notification frame (55 AA EB 90 <rec_type> <counter> ...)."""
    rec_type = buf[4]
    counter = buf[5]
    calc_sum = sum8(buf[:299])
    crc_ok = calc_sum == buf[299]
    out: Dict[str, Any] = {
        "protocol": "jk",
        "frame_type": f"record_0x{rec_type:02X}",
        "record_type": rec_type,
        "frame_counter": counter,
        "crc_ok": crc_ok,
    }
    if rec_type == 0x02 and len(buf) >= 170:
        cells = []
        for i in range(24):
            mv = struct.unpack_from("<H", buf, 6 + i * 2)[0]
            if mv > 0:
                cells.append(round(mv / 1000.0, 3))
        pack_mv = struct.unpack_from("<I", buf, 118)[0]
        pack_ma = struct.unpack_from("<i", buf, 126)[0]
        t1 = struct.unpack_from("<h", buf, 130)[0] / 10.0
        t2 = struct.unpack_from("<h", buf, 132)[0] / 10.0
        tmos = struct.unpack_from("<h", buf, 134)[0] / 10.0
        alarms = struct.unpack_from("<H", buf, 136)[0]
        out["telemetry"] = {
            "pack_v": round(pack_mv / 1000.0, 3),
            "current_a": round(pack_ma / 1000.0, 3),
            "soc_pct": buf[141],
            "cell_count_active": len(cells),
            "cells_v": cells,
            "temps_c": {"mos": tmos, "t1": t1, "t2": t2},
            "chg_mos": bool(buf[166]),
            "dsg_mos": bool(buf[167]),
            "bal_state": buf[140],
            "alarms_hex": f"0x{alarms:04X}",
        }
    elif rec_type == 0x03:
        vendor_raw = buf[6:22].split(b"\x00", 1)[0].decode("ascii", errors="replace")
        hw_ver = buf[22:30].split(b"\x00", 1)[0].decode("ascii", errors="replace")
        sw_ver = buf[30:38].split(b"\x00", 1)[0].decode("ascii", errors="replace")
        out["device_info"] = {"model": vendor_raw, "hw_ver": hw_ver, "sw_ver": sw_ver}
    return out


def decode_packet(protocol: str, direction: str, raw_hex: str) -> Dict[str, Any]:
    """Best-effort protocol decoder for JBD, ANT, Daly, and JK frames."""
    try:
        data = clean_hex(raw_hex)
    except ValueError as exc:
        return {"decode_error": str(exc)}
    if not data:
        return {"frame_type": "empty"}

    p = (protocol or "auto").lower()
    is_tx = direction in ("app2bms", "inj2bms", "tx")

    # 1. JBD (0xDD ... 0x77)
    if p in ("jbd", "auto") and len(data) >= 7 and data[0] == 0xDD and data[-1] == 0x77:
        if is_tx and data[1] in (0xA5, 0x5A):
            reg = data[2]
            plen = data[3]
            rx_chk = struct.unpack(">H", data[-3:-1])[0]
            calc_chk = jbd_checksum(data[2:-3])
            res: Dict[str, Any] = {
                "protocol": "jbd",
                "frame_type": "read_req" if data[1] == 0xA5 else "write_req",
                "register": f"0x{reg:02X}",
                "register_name": JBD_REG_NAMES.get(reg, "Unknown"),
                "payload_len": plen,
                "crc_ok": rx_chk == calc_chk,
            }
            if data[1] == 0x5A and plen == 2 and len(data) >= 9:
                res["value_u16_be"] = struct.unpack(">H", data[4:6])[0]
            return res
        else:
            reg = data[1]
            status = data[2]
            plen = data[3]
            rx_chk = struct.unpack(">H", data[-3:-1])[0]
            calc_chk = jbd_checksum(data[2:-3])
            res = {
                "protocol": "jbd",
                "frame_type": "response",
                "register": f"0x{reg:02X}",
                "register_name": JBD_REG_NAMES.get(reg, "Unknown"),
                "status": f"0x{status:02X}",
                "payload_len": plen,
                "crc_ok": rx_chk == calc_chk,
            }
            body = data[4:-3]
            if reg == 0x03 and status == 0x00 and len(body) >= 23:
                v10mv, i10ma, rem10mah, nom10mah, cycles = struct.unpack_from(">HhHHH", body, 0)
                prot = struct.unpack_from(">H", body, 16)[0]
                soc = body[19]
                fet = body[20]
                cells_n = body[21]
                res["basic_info"] = {
                    "pack_v": round(v10mv / 100.0, 2),
                    "current_a": round(i10ma / 100.0, 2),
                    "rem_ah": round(rem10mah / 100.0, 2),
                    "nom_ah": round(nom10mah / 100.0, 2),
                    "cycles": cycles,
                    "soc_pct": soc,
                    "chg_mos": bool(fet & 1),
                    "dsg_mos": bool(fet & 2),
                    "cell_count": cells_n,
                    "prot_hex": f"0x{prot:04X}",
                }
            elif reg == 0x04 and status == 0x00 and len(body) >= 2 and len(body) % 2 == 0:
                res["cells_v"] = [round(struct.unpack_from(">H", body, i)[0] / 1000.0, 3) for i in range(0, len(body), 2)]
            return res

    # 2. JK 20B Command or 300B Notification
    if p in ("jk", "auto"):
        if len(data) == 20 and data[:4] == b"\xAA\x55\x90\xEB":
            cmd = data[4]
            plen = data[5]
            val_u32 = struct.unpack_from("<I", data, 6)[0]
            return {
                "protocol": "jk",
                "frame_type": "command_20b",
                "cmd": f"0x{cmd:02X}",
                "cmd_name": JK_REG_NAMES.get(cmd, "Unknown"),
                "field_len": plen,
                "value_u32_le": val_u32,
                "crc_ok": sum8(data[:19]) == data[19],
            }
        if len(data) == 300 and data[:4] == b"\x55\xAA\xEB\x90":
            return decode_jk_300b_record(data)
        if len(data) >= 6 and data[:4] == b"\x55\xAA\xEB\x90":
            return {
                "protocol": "jk",
                "frame_type": "record_chunk_start",
                "record_type": f"0x{data[4]:02X}",
                "frame_counter": data[5],
                "chunk_len": len(data),
            }

    # 3. Daly Modbus (D2 / 81 / 51) & Classic A5
    if p in ("daly", "auto"):
        if len(data) >= 5 and data[0] in (0xD2, 0x81, 0x51) and data[1] in (0x03, 0x06, 0x10):
            rx_crc = struct.unpack("<H", data[-2:])[0]
            calc_crc = crc16_modbus(data[:-2])
            addr, func = data[0], data[1]
            if is_tx and func == 0x03 and len(data) == 8:
                reg, cnt = struct.unpack(">HH", data[2:6])
                return {
                    "protocol": "daly",
                    "variant": "P81" if addr == 0x81 else "D2",
                    "frame_type": "modbus_read_req",
                    "start_reg": f"0x{reg:04X}",
                    "reg_count": cnt,
                    "crc_ok": rx_crc == calc_crc,
                }
            if func == 0x06 and len(data) == 8:
                reg, val = struct.unpack(">HH", data[2:6])
                return {
                    "protocol": "daly",
                    "variant": "P81" if addr in (0x81, 0x51) else "D2",
                    "frame_type": "modbus_write_single" if is_tx else "modbus_write_ack",
                    "reg": f"0x{reg:04X}",
                    "value_u16": val,
                    "value_hex": f"0x{val:04X}",
                    "crc_ok": rx_crc == calc_crc,
                }
            if is_tx and func == 0x10 and len(data) >= 9:
                reg, cnt, bcnt = struct.unpack(">HHB", data[2:7])
                return {
                    "protocol": "daly",
                    "variant": "P81" if addr == 0x81 else "D2",
                    "frame_type": "modbus_write_multi",
                    "start_reg": f"0x{reg:04X}",
                    "reg_count": cnt,
                    "byte_count": bcnt,
                    "crc_ok": rx_crc == calc_crc,
                }
            if not is_tx and func == 0x03:
                bcnt = data[2]
                regs = [struct.unpack_from(">H", data, 3 + i)[0] for i in range(0, min(bcnt, len(data) - 5), 2)]
                return {
                    "protocol": "daly",
                    "variant": "P81" if addr == 0x51 else "D2",
                    "frame_type": "modbus_read_resp",
                    "byte_count": bcnt,
                    "registers_u16": regs,
                    "crc_ok": rx_crc == calc_crc,
                }
        if len(data) == 13 and data[0] == 0xA5:
            return {
                "protocol": "daly",
                "variant": "A5_classic",
                "host_addr": f"0x{data[1]:02X}",
                "cmd": f"0x{data[2]:02X}",
                "crc_ok": sum8(data[:12]) == data[12],
            }

    # 4. ANT v1 / v2
    if p in ("ant", "auto"):
        if data == b"\xDB\xDB\x00\x00\x00\x00":
            return {"protocol": "ant", "variant": "v1", "frame_type": "poll_telemetry_0xDB", "crc_ok": True}
        if len(data) == 140 and data[:4] == b"\xAA\x55\xAA\xFF":
            v_pack = struct.unpack_from(">H", data, 4)[0] * 0.1
            curr = struct.unpack_from(">i", data, 70)[0] * 0.1
            soc = data[74]
            return {
                "protocol": "ant",
                "variant": "v1",
                "frame_type": "telemetry_140b",
                "pack_v": round(v_pack, 1),
                "current_a": round(curr, 1),
                "soc_pct": soc,
                "crc_ok": (sum(data[4:138]) & 0xFFFF) == struct.unpack_from(">H", data, 138)[0],
            }
        if len(data) >= 10 and data[:2] == b"\x7E\xA1" and data[-2:] == b"\xAA\x55":
            rx_crc = struct.unpack("<H", data[-4:-2])[0]
            calc_crc = crc16_modbus(data[1:-4])
            return {
                "protocol": "ant",
                "variant": "v2",
                "frame_type": f"op_0x{data[2]:02X}",
                "len": len(data),
                "crc_ok": rx_crc == calc_crc,
            }

    return {"protocol": p, "frame_type": "raw_chunk", "len": len(data)}


def reassemble_jk_packets(packets: List[Dict[str, Any]]) -> List[Dict[str, Any]]:
    """Collapse fragmented bms2app BLE notifications of JK 300-byte frames into reassembled records
    while keeping non-JK or non-fragment packets intact in chronological order.
    """
    out: List[Dict[str, Any]] = []
    acc_buf = bytearray()
    acc_start_pkt: Optional[Dict[str, Any]] = None
    acc_seqs: List[int] = []

    def flush_incomplete() -> None:
        nonlocal acc_buf, acc_start_pkt, acc_seqs
        if acc_start_pkt is not None and acc_buf:
            item = dict(acc_start_pkt)
            item["hex"] = bytes(acc_buf).hex().upper()
            item["len"] = len(acc_buf)
            item["jk_chunks"] = list(acc_seqs)
            item["jk_incomplete"] = True
            out.append(item)
        acc_buf.clear()
        acc_start_pkt = None
        acc_seqs.clear()

    for pkt in packets:
        direction = pkt.get("dir", "")
        target = (pkt.get("target") or "").lower()
        if target != "jk" or direction != "bms2app":
            flush_incomplete()
            out.append(pkt)
            continue

        raw = clean_hex(pkt.get("hex", ""))
        if len(raw) >= 4 and raw[:4] == b"\x55\xAA\xEB\x90":
            flush_incomplete()
            acc_start_pkt = pkt
            acc_buf.extend(raw)
            acc_seqs.append(pkt.get("seq", 0))
            if len(acc_buf) >= 300:
                frame300 = bytes(acc_buf[:300])
                merged = dict(acc_start_pkt)
                merged["len"] = 300
                merged["hex"] = frame300.hex().upper()
                merged["jk_chunks"] = list(acc_seqs)
                merged["decoded"] = decode_jk_300b_record(frame300)
                out.append(merged)
                acc_buf.clear()
                acc_start_pkt = None
                acc_seqs.clear()
        elif acc_start_pkt is not None:
            # Skip stray 20B command echoes if interleaved
            if len(raw) == 20 and raw[:4] == b"\xAA\x55\x90\xEB":
                out.append(pkt)
                continue
            acc_buf.extend(raw)
            acc_seqs.append(pkt.get("seq", 0))
            if len(acc_buf) == 300:
                frame300 = bytes(acc_buf)
                merged = dict(acc_start_pkt)
                merged["len"] = 300
                merged["hex"] = frame300.hex().upper()
                merged["jk_chunks"] = list(acc_seqs)
                merged["decoded"] = decode_jk_300b_record(frame300)
                out.append(merged)
                acc_buf.clear()
                acc_start_pkt = None
                acc_seqs.clear()
            elif len(acc_buf) > 300:
                flush_incomplete()
        else:
            out.append(pkt)

    flush_incomplete()
    return out
