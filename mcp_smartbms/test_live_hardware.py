"""End-to-end live hardware self-test for SmartBMS_Simulator + universal stdio MCP server."""
from __future__ import annotations

import asyncio
import json
import os
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
if HERE not in sys.path:
    sys.path.insert(0, HERE)

import server as srv


def main() -> None:
    print("--- 1. MCP Tool & Resource Schema Check ---")
    tools = asyncio.run(srv.mcp.list_tools())
    resources = asyncio.run(srv.mcp.list_resources())
    print(f"Registered MCP tools ({len(tools)}):", [t.name for t in tools])
    print(f"Registered MCP resources ({len(resources)}):", [str(r.uri) for r in resources])
    assert len(tools) >= 13 and len(resources) == 6

    print("\n--- 2. Zero-Config Auto-Discovery (skips non-SmartBMS ports automatically) ---")
    st = json.loads(srv.bms_status())
    assert st["ok"] is True, st
    print(
        f"Auto-discovered port={st['port']}, mode={st['active_mode']}, "
        f"v={st['state'].get('v')}, soc={st['state'].get('soc')}, cycles={st['state'].get('cycles')}"
    )
    if st["active_mode"] != "jbd":
        sw0 = json.loads(srv.bms_switch_mode("jbd"))
        assert sw0["ok"] is True, sw0
        st = json.loads(srv.bms_status())

    print("\n--- 3. Live OVP Threshold Trigger & Hysteresis Recovery (JBD) ---")
    json.loads(srv.bms_sim_set(vcell=4.30))
    time.sleep(0.18)
    st_ovp = json.loads(srv.bms_status())["state"]
    print("At 4.30V/cell -> chg:", st_ovp["chg"], "alarm:", st_ovp["alarm"], "errcnt[3]:", st_ovp["errcnt"][3])
    assert st_ovp["chg"] == 0 and int(st_ovp["alarm"], 16) != 0

    json.loads(srv.bms_sim_set(vcell=3.95))
    time.sleep(0.18)
    reset_res = json.loads(srv.bms_sim_cli("sim reset"))["state"]
    print("After recovery + sim reset -> chg:", reset_res["chg"], "alarm:", reset_res["alarm"], "v:", reset_res["v"])
    assert reset_res["chg"] == 1 and int(reset_res["alarm"], 16) == 0

    print("\n--- 4. Live Mode Switch to MITM + Real 2s BLE Scan + Write-Guard Check ---")
    sw_mitm = json.loads(srv.bms_switch_mode("mitm"))
    assert sw_mitm["ok"] is True and sw_mitm["mode"] == "mitm", sw_mitm
    print("Switched to MITM -> state:", sw_mitm["state"])

    scan = json.loads(srv.bms_mitm_scan("jk", duration_sec=2, jk_auth_hack=True))
    assert scan["ok"] is True, scan
    print(f"Live BLE Scan OK -> target={scan['target']}, nearby BLE devices found={scan['count']}")

    guard = json.loads(srv.bms_mitm_inject("bms", "DD 5A 00 02 56 78 FF 30 77", allow_writes=False))
    print("Write-guard block check:", guard["blocked_by_write_guard"], "|", guard["reason"])
    assert guard["ok"] is False and guard["blocked_by_write_guard"] is True

    print("\n--- 5. Switch Back to Default JBD & Release COM Port (api off) ---")
    sw_jbd = json.loads(srv.bms_switch_mode("jbd"))
    assert sw_jbd["ok"] is True and sw_jbd["mode"] == "jbd", sw_jbd
    rel = json.loads(srv.bms_release_port())
    print("Released USB port:", rel)
    assert rel["ok"] is True and rel["released"] is True
    print("\n=== ALL LIVE HARDWARE & MCP TESTS PASSED ===")


if __name__ == "__main__":
    main()
