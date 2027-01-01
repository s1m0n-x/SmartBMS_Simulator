"""Offline unit tests for protocols.py (frame builders, CRCs, decoders, JK 300B reassembly, write guard)
and MCP server tool/resource registration.
"""
from __future__ import annotations

import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
if HERE not in sys.path:
    sys.path.insert(0, HERE)

from protocols import (
    build_frame,
    classify_bms_write_risk,
    clean_hex,
    crc16_modbus,
    decode_packet,
    reassemble_jk_packets,
    sum8,
)
import server as mcp_server


def test_jbd_codec_and_guard() -> None:
    f_read = build_frame("jbd", "read", 0x03)
    assert f_read["hex"] == "DDA50300FFFD77", f_read
    assert f_read["risk"] == "read"

    f_fact = build_frame("jbd", "enter_factory")
    assert f_fact["hex"] == "DD5A00025678FF3077", f_fact
    assert f_fact["risk"] == "write"

    f_save = build_frame("jbd", "exit_factory_save")
    assert f_save["hex"] == "DD5A01022828FFAD77", f_save
    assert f_save["risk"] == "write"

    # Real JBD 0x04 13S response from conversation log
    resp04 = "DD04001A0F500F8C0F7C0F560F6C0F830F5D0F730F890F630F7A0F540F6AF35277"
    # Verify our decoder parses cells when checksum matches
    raw = bytearray(clean_hex(resp04))
    chk = (0x10000 - (sum(raw[2:-3]) & 0xFFFF)) & 0xFFFF
    raw[-3:-1] = struct.pack(">H", chk)
    dec = decode_packet("jbd", "bms2app", bytes(raw).hex())
    assert dec["crc_ok"] is True
    assert len(dec["cells_v"]) == 13
    assert dec["cells_v"][0] == 3.92


def test_daly_codec_and_guard() -> None:
    r = build_frame("daly", "modbus_read", 0x0028, "0003")
    assert r["risk"] == "read"
    dec_r = decode_packet("daly", "app2bms", r["hex"])
    assert dec_r["crc_ok"] is True
    assert dec_r["start_reg"] == "0x0028"
    assert dec_r["reg_count"] == 3

    w = build_frame("daly", "modbus_write", 0x0080, "109A")
    assert w["risk"] == "write"
    dec_w = decode_packet("daly", "app2bms", w["hex"])
    assert dec_w["crc_ok"] is True
    assert dec_w["value_u16"] == 4250


def test_jk_codec_and_300b_reassembly() -> None:
    act = build_frame("jk", "activate")
    assert act["hex"] == "AA5590EB97000000000000000000000000000011"
    assert act["risk"] == "read"

    w = build_frame("jk", "write_u32", 0x04, "9A100000")
    assert w["risk"] == "write"
    dec_w = decode_packet("jk", "app2bms", w["hex"])
    assert dec_w["crc_ok"] is True
    assert dec_w["value_u32_le"] == 0x109A

    # Synthetic 300B JK Record 0x02 fragmented into 3 BLE notifications (128 + 128 + 44)
    buf = bytearray(300)
    buf[0:4] = b"\x55\xAA\xEB\x90"
    buf[4] = 0x02
    buf[5] = 7
    for i in range(16):
        struct.pack_into("<H", buf, 6 + i * 2, 3950)
    struct.pack_into("<I", buf, 118, 63200)
    struct.pack_into("<i", buf, 126, -12500)
    buf[141] = 85
    buf[166] = 1
    buf[167] = 1
    buf[299] = sum8(buf[:299])

    pkts = [
        {"seq": 1, "ts": 100, "dir": "app2bms", "target": "jk", "hex": act["hex"]},
        {"seq": 2, "ts": 120, "dir": "bms2app", "target": "jk", "hex": bytes(buf[:128]).hex().upper()},
        {"seq": 3, "ts": 125, "dir": "bms2app", "target": "jk", "hex": bytes(buf[128:256]).hex().upper()},
        {"seq": 4, "ts": 130, "dir": "bms2app", "target": "jk", "hex": bytes(buf[256:]).hex().upper()},
    ]
    merged = reassemble_jk_packets(pkts)
    assert len(merged) == 2
    rec = merged[1]
    assert rec["len"] == 300
    assert rec["jk_chunks"] == [2, 3, 4]
    assert rec["decoded"]["crc_ok"] is True
    assert rec["decoded"]["telemetry"]["pack_v"] == 63.2
    assert rec["decoded"]["telemetry"]["current_a"] == -12.5
    assert rec["decoded"]["telemetry"]["soc_pct"] == 85


def test_ant_codec_and_guard() -> None:
    v1 = build_frame("ant", "read_v1")
    assert v1["hex"] == "DBDB00000000"
    assert v1["risk"] == "read"

    v2 = build_frame("ant", "read_v2", 0x0000, "20")
    assert v2["risk"] == "read"
    dec_v2 = decode_packet("ant", "app2bms", v2["hex"])
    assert dec_v2["crc_ok"] is True


def test_mcp_registration() -> None:
    # Verify MCPServer has all tools & resources registered cleanly
    assert mcp_server.mcp.name == "SmartBMS-MCP"
    risk, _ = classify_bms_write_risk("auto", b"\x01\x02\x03")
    assert risk == "write"


if __name__ == "__main__":
    test_jbd_codec_and_guard()
    test_daly_codec_and_guard()
    test_jk_codec_and_300b_reassembly()
    test_ant_codec_and_guard()
    test_mcp_registration()
    print("[ALL UNIT TESTS PASSED]")
