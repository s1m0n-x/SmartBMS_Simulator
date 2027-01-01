"""Thread-safe USB-CDC Serial Bridge for SmartBMS_Simulator (ESP32-C3-Zero).

Features:
- Zero-config auto-discovery (VID:PID 303A:1001 + non-intrusive 'json' handshake, skipping c3-wifi stick).
- Hybrid COM-port lifecycle:
  * Simulator modes (jbd, ant, daly, jk): auto-releases COM port after 15s idle so Browser WebUI can resume.
  * MITM mode: keeps background reader active continuously capturing up to 10,000 BLE packets in RAM.
- Clean 'api off' teardown on release and Python exit.
"""
from __future__ import annotations

import atexit
import collections
import json
import os
import queue
import threading
import time
from typing import Any, Deque, Dict, List, Optional

import serial
import serial.tools.list_ports

ESP32_C3_VID = 0x303A
ESP32_C3_PID = 0x1001
BAUD_RATE = 115200


def _load_excluded_usb_serials() -> set[str]:
    """Optional user-configured USB serial exclusions via SMARTBMS_EXCLUDE_SERIAL."""
    excluded: set[str] = set()
    env_excl = os.environ.get("SMARTBMS_EXCLUDE_SERIAL", "").strip()
    if env_excl:
        for item in env_excl.split(","):
            if item.strip():
                excluded.add(item.strip().upper())
    return excluded


class PortLockedOrNotFoundError(RuntimeError):
    """Raised when no SmartBMS ESP32-C3-Zero port can be opened."""


class SmartBmsSerialBridge:
    def __init__(self, max_packets: int = 10000, sim_idle_release_sec: float = 15.0) -> None:
        self.max_packets = max_packets
        self.sim_idle_release_sec = sim_idle_release_sec

        self._lock = threading.RLock()
        self._ser: Optional[serial.Serial] = None
        self._port_name: str = ""
        self._reader_thread: Optional[threading.Thread] = None
        self._stop_reader = threading.Event()

        self.active_mode: str = "unknown"
        self.last_json: Dict[str, Any] = {}
        self.last_mitm_state: Dict[str, Any] = {}
        self.last_scan: Dict[str, Any] = {}
        self.packets: Deque[Dict[str, Any]] = collections.deque(maxlen=max_packets)
        self.console_lines: Deque[str] = collections.deque(maxlen=500)

        self._json_q: "queue.Queue[Dict[str, Any]]" = queue.Queue()
        self._api_q: "queue.Queue[Dict[str, Any]]" = queue.Queue()
        self._mitm_ack_q: "queue.Queue[Dict[str, Any]]" = queue.Queue()
        self._mitm_scan_q: "queue.Queue[Dict[str, Any]]" = queue.Queue()
        self._mitm_state_q: "queue.Queue[Dict[str, Any]]" = queue.Queue()

        self._last_activity_ts: float = 0.0
        self._switching_mode: bool = False

        # Write-protection policy for active physical BMS injections:
        # False = require allow_writes=True for non-read frames; True = unrestricted session
        self.unrestricted_writes: bool = os.environ.get("SMARTBMS_ALLOW_WRITES", "0").strip() in ("1", "true", "TRUE")

        self._watchdog = threading.Thread(target=self._idle_watchdog_loop, daemon=True)
        self._watchdog.start()
        atexit.register(self.release_port)

    # ------------------------------------------------------------------
    # Discovery & Connection Lifecycle
    # ------------------------------------------------------------------

    @staticmethod
    def _open_no_reset(port: str, timeout: float = 0.15) -> serial.Serial:
        s = serial.Serial()
        s.port = port
        s.baudrate = BAUD_RATE
        s.timeout = timeout
        s.write_timeout = 1.0
        # Assert DTR=True, RTS=False so Windows USB-CDC (ESP32-C3 HWCDC) accepts writes without resetting
        s.dtr = True
        s.rts = False
        s.open()
        return s

    def discover_port(self, preferred_port: str = "") -> str:
        explicit = (preferred_port or os.environ.get("SMARTBMS_PORT", "")).strip()
        excluded_serials = _load_excluded_usb_serials()
        all_ports = list(serial.tools.list_ports.comports())

        candidates: List[Any] = []
        if explicit:
            for p in all_ports:
                if p.device.upper() == explicit.upper():
                    candidates.append(p)
                    break
            if not candidates:
                raise PortLockedOrNotFoundError(f"Requested serial port {explicit!r} does not exist.")
        else:
            for p in all_ports:
                ser_num = (p.serial_number or "").strip().upper()
                if ser_num and ser_num in excluded_serials:
                    continue
                if p.vid == ESP32_C3_VID and p.pid == ESP32_C3_PID:
                    candidates.append(p)

        if not candidates:
            raise PortLockedOrNotFoundError(
                "No Waveshare ESP32-C3-Zero (VID:PID 303A:1001) found on USB. "
                "Plug in the board via USB-C or pass port='COMx' explicitly."
            )

        locked_ports: List[str] = []
        unrecognized_ports: List[str] = []

        for p in candidates:
            try:
                test_ser = self._open_no_reset(p.device, timeout=0.12)
            except (serial.SerialException, OSError):
                locked_ports.append(p.device)
                continue

            try:
                test_ser.reset_input_buffer()
                test_ser.write(b"\njson\n")
                test_ser.flush()
                deadline = time.monotonic() + 0.55
                buf = b""
                matched = False
                while time.monotonic() < deadline:
                    chunk = test_ser.read(512)
                    if chunk:
                        buf += chunk
                        if b'JSON:{"bms":' in buf:
                            matched = True
                            break
                if matched:
                    return p.device
                unrecognized_ports.append(p.device)
            except (serial.SerialException, OSError):
                unrecognized_ports.append(p.device)
            finally:
                try:
                    test_ser.close()
                except Exception:
                    pass

        if locked_ports:
            raise PortLockedOrNotFoundError(
                f"ESP32-C3 USB port ({', '.join(locked_ports)}) is currently locked by another application "
                "(Browser WebUI or Serial Monitor). Click the 'AI / MCP' toggle in the SmartBMS WebUI Top-Bar "
                "to pause WebSerial and release the port."
            )
        raise PortLockedOrNotFoundError(
            f"Found ESP32-C3 port(s) {', '.join(unrecognized_ports)}, but none responded with SmartBMS JSON telemetry. "
            "Ensure SmartBMS_Simulator firmware is flashed."
        )

    def ensure_connected(self, preferred_port: str = "") -> str:
        with self._lock:
            self._last_activity_ts = time.monotonic()
            if self._ser is not None and self._ser.is_open:
                if not preferred_port or preferred_port.upper() == self._port_name.upper():
                    return self._port_name
                self.release_port()

            target_port = self._port_name
            if preferred_port:
                target_port = self.discover_port(preferred_port)
            elif target_port:
                try:
                    # Fast re-open of last verified port
                    ser = self._open_no_reset(target_port, timeout=0.08)
                    self._attach_serial(target_port, ser)
                    return self._port_name
                except Exception:
                    target_port = ""

            if not target_port:
                target_port = self.discover_port("")

            try:
                ser = self._open_no_reset(target_port, timeout=0.08)
            except (serial.SerialException, OSError) as exc:
                raise PortLockedOrNotFoundError(
                    f"Cannot open {target_port}: {exc}. Click 'AI / MCP' in the SmartBMS WebUI Top-Bar to free the port."
                ) from exc

            self._attach_serial(target_port, ser)
            return self._port_name

    def _attach_serial(self, port_name: str, ser: serial.Serial) -> None:
        self._ser = ser
        self._port_name = port_name
        self._stop_reader.clear()
        self._drain_queues()
        self._reader_thread = threading.Thread(target=self._reader_loop, name="SmartBMS-Reader", daemon=True)
        self._reader_thread.start()
        # Activate NDJSON machine mode & fetch initial snapshot
        self._write_line_raw("api on")
        self._wait_queue(self._api_q, timeout=0.45)
        snap = self.query_json(timeout=0.7)
        if snap and "bms" in snap:
            self.active_mode = str(snap["bms"]).lower()

    def release_port(self) -> Dict[str, Any]:
        with self._lock:
            was_open = self._ser is not None and self._ser.is_open
            port = self._port_name
            if was_open and self._ser is not None:
                try:
                    self._ser.write(b"api off\n")
                    self._ser.flush()
                    time.sleep(0.04)
                except Exception:
                    pass
            self._stop_reader.set()
            if self._ser is not None:
                try:
                    self._ser.close()
                except Exception:
                    pass
            self._ser = None
            return {"released": was_open, "port": port}

    def is_open(self) -> bool:
        return self._ser is not None and self._ser.is_open

    @property
    def port_name(self) -> str:
        return self._port_name

    # ------------------------------------------------------------------
    # Reader Loop & Watchdog
    # ------------------------------------------------------------------

    def _drain_queues(self) -> None:
        for q in (self._json_q, self._api_q, self._mitm_ack_q, self._mitm_scan_q, self._mitm_state_q):
            while not q.empty():
                try:
                    q.get_nowait()
                except queue.Empty:
                    break

    @staticmethod
    def _wait_queue(q: "queue.Queue[Dict[str, Any]]", timeout: float) -> Optional[Dict[str, Any]]:
        try:
            return q.get(timeout=timeout)
        except queue.Empty:
            return None

    def _reader_loop(self) -> None:
        buf = b""
        ser = self._ser
        while not self._stop_reader.is_set() and ser is not None and ser.is_open:
            try:
                chunk = ser.read(1024)
            except Exception:
                break
            if not chunk:
                continue
            buf += chunk
            while b"\n" in buf:
                raw_line, buf = buf.split(b"\n", 1)
                line = raw_line.decode("utf-8", errors="replace").strip("\r ")
                if not line:
                    continue
                self._dispatch_line(line)

    def _dispatch_line(self, line: str) -> None:
        if "JSON:{" in line:
            idx = line.index("JSON:{") + 5
            try:
                obj = json.loads(line[idx:])
                self.last_json = obj
                if "bms" in obj:
                    self.active_mode = str(obj["bms"]).lower()
                self._json_q.put_nowait(obj)
                return
            except Exception:
                pass

        if line.startswith("MITM_EVT:{"):
            try:
                evt = json.loads(line[9:])
                evt["host_ts"] = round(time.time(), 4)
                self.packets.append(evt)
                return
            except Exception:
                pass

        if line.startswith("MITM_SCAN:{"):
            try:
                sc = json.loads(line[10:])
                self.last_scan = sc
                self._mitm_scan_q.put_nowait(sc)
                return
            except Exception:
                pass

        if line.startswith("MITM_STATE:{"):
            try:
                st = json.loads(line[11:])
                self.last_mitm_state = st
                self._mitm_state_q.put_nowait(st)
                return
            except Exception:
                pass

        if line.startswith("MITM_ACK:{"):
            try:
                ack = json.loads(line[9:])
                self._mitm_ack_q.put_nowait(ack)
                return
            except Exception:
                pass

        if line.startswith("API:{"):
            try:
                api_obj = json.loads(line[4:])
                if "mode" in api_obj:
                    self.active_mode = str(api_obj["mode"]).lower()
                self._api_q.put_nowait(api_obj)
                return
            except Exception:
                pass

        self.console_lines.append(line)

    def _idle_watchdog_loop(self) -> None:
        while True:
            time.sleep(2.5)
            with self._lock:
                if self._ser is None or not self._ser.is_open or self._switching_mode:
                    continue
                # Never auto-close during MITM mode so background BLE sniffing stays continuous!
                if self.active_mode == "mitm":
                    continue
                if self.sim_idle_release_sec > 0 and (time.monotonic() - self._last_activity_ts) >= self.sim_idle_release_sec:
                    self.release_port()

    # ------------------------------------------------------------------
    # Command & Query Primitives
    # ------------------------------------------------------------------

    def _write_line_raw(self, cmd: str) -> None:
        if self._ser is None or not self._ser.is_open:
            raise PortLockedOrNotFoundError("Serial port is not open.")
        self._last_activity_ts = time.monotonic()
        self._ser.write((cmd.strip() + "\n").encode("utf-8"))
        self._ser.flush()

    def query_json(self, timeout: float = 0.8, preferred_port: str = "") -> Dict[str, Any]:
        self.ensure_connected(preferred_port)
        while not self._json_q.empty():
            try:
                self._json_q.get_nowait()
            except queue.Empty:
                break
        self._write_line_raw("json")
        res = self._wait_queue(self._json_q, timeout=timeout)
        return res if res is not None else dict(self.last_json)

    def send_cli(self, cmd: str, settle_sec: float = 0.08, fetch_json: bool = True) -> Dict[str, Any]:
        self.ensure_connected()
        before_len = len(self.console_lines)
        self._write_line_raw(cmd)
        if settle_sec > 0:
            time.sleep(settle_sec)
        new_lines = list(self.console_lines)[before_len:]
        snap = self.query_json() if fetch_json else dict(self.last_json)
        return {"command": cmd, "console_output": new_lines, "state": snap}

    def switch_mode(self, target_mode: str, preferred_port: str = "") -> Dict[str, Any]:
        target = target_mode.strip().lower()
        if target not in ("jbd", "ant", "daly", "jk", "mitm"):
            raise ValueError(f"Invalid mode {target_mode!r}. Expected jbd, ant, daly, jk, or mitm.")

        self.ensure_connected(preferred_port)
        cur = self.query_json()
        if str(cur.get("bms", "")).lower() == target:
            return {"switched": False, "mode": target, "port": self._port_name, "state": cur}

        port = self._port_name
        self._switching_mode = True
        try:
            self._write_line_raw(f"mode {target}")
            time.sleep(0.12)
            # Close without sending 'api off' while board is rebooting
            self._stop_reader.set()
            if self._ser is not None:
                try:
                    self._ser.close()
                except Exception:
                    pass
            self._ser = None

            # Wait for ESP32-C3 native USB-CDC re-enumeration (~1.1s)
            last_err: Optional[Exception] = None
            for attempt in range(14):
                time.sleep(1.05 if attempt == 0 else 0.35)
                try:
                    self.ensure_connected(port)
                    snap = self.query_json(timeout=0.8)
                    if snap and str(snap.get("bms", "")).lower() == target:
                        return {"switched": True, "mode": target, "port": self._port_name, "state": snap}
                except Exception as exc:
                    last_err = exc
            raise PortLockedOrNotFoundError(f"Timeout reconnecting after mode switch to {target}: {last_err}")
        finally:
            self._switching_mode = False

    # ------------------------------------------------------------------
    # MITM Primitives
    # ------------------------------------------------------------------

    def mitm_scan(self, target_type: str, duration_sec: int = 5, jk_auth_hack: Optional[bool] = None) -> Dict[str, Any]:
        dur = max(1, min(15, int(duration_sec)))
        self.ensure_connected()
        if self.active_mode != "mitm":
            self.switch_mode("mitm")
        if jk_auth_hack is not None:
            self.mitm_set_jkhack(jk_auth_hack)

        while not self._mitm_scan_q.empty():
            try:
                self._mitm_scan_q.get_nowait()
            except queue.Empty:
                break

        self._write_line_raw(f"mitm scan {target_type.strip().lower()} {dur}")
        scan_res = self._wait_queue(self._mitm_scan_q, timeout=dur + 3.5)
        if scan_res is None:
            return {"ok": False, "error": "scan_timeout", "state": self.query_json()}
        return {"ok": True, "port": self._port_name, **scan_res}

    def mitm_connect(self, index_or_mac: str, target_type: str = "", jk_auth_hack: Optional[bool] = None) -> Dict[str, Any]:
        self.ensure_connected()
        if self.active_mode != "mitm":
            self.switch_mode("mitm")
        if jk_auth_hack is not None:
            self.mitm_set_jkhack(jk_auth_hack)
        if target_type and str(self.last_json.get("target", "none")).lower() != target_type.strip().lower():
            # Perform quick 3s scan first so NimBLE caches peer address type (PUBLIC vs RANDOM)
            self.mitm_scan(target_type.strip().lower(), duration_sec=3)

        while not self._mitm_state_q.empty():
            try:
                self._mitm_state_q.get_nowait()
            except queue.Empty:
                break
        while not self._mitm_ack_q.empty():
            try:
                self._mitm_ack_q.get_nowait()
            except queue.Empty:
                break

        self._write_line_raw(f"mitm connect {str(index_or_mac).strip()}")
        deadline = time.monotonic() + 7.0
        while time.monotonic() < deadline:
            st = self._wait_queue(self._mitm_state_q, timeout=0.25)
            if st and st.get("event") in ("connected", "connect_failed"):
                return {"ok": st.get("event") == "connected", "port": self._port_name, "mitm_state": st}
            if not self._mitm_ack_q.empty():
                ack = self._mitm_ack_q.get_nowait()
                return {"ok": bool(ack.get("ok")), "ack": ack, "state": self.query_json()}
        return {"ok": False, "error": "connect_timeout", "state": self.query_json()}

    def mitm_disconnect(self, release_usb_port: bool = False) -> Dict[str, Any]:
        self.ensure_connected()
        while not self._mitm_state_q.empty():
            try:
                self._mitm_state_q.get_nowait()
            except queue.Empty:
                break
        self._write_line_raw("mitm disconnect")
        st = self._wait_queue(self._mitm_state_q, timeout=1.5)
        rel = self.release_port() if release_usb_port else {"released": False, "port": self._port_name}
        return {"ok": True, "mitm_state": st or self.last_mitm_state, "usb_port": rel}

    def mitm_set_jkhack(self, enabled: bool) -> Dict[str, Any]:
        self.ensure_connected()
        while not self._mitm_ack_q.empty():
            try:
                self._mitm_ack_q.get_nowait()
            except queue.Empty:
                break
        self._write_line_raw(f"mitm jkhack {'on' if enabled else 'off'}")
        ack = self._wait_queue(self._mitm_ack_q, timeout=0.8)
        return ack or {"ok": True, "jk_hack": 1 if enabled else 0}

    def mitm_inject(self, target: str, hex_compact: str, wait_response_ms: int = 350) -> Dict[str, Any]:
        self.ensure_connected()
        while not self._mitm_ack_q.empty():
            try:
                self._mitm_ack_q.get_nowait()
            except queue.Empty:
                break

        max_seq_before = self.packets[-1]["seq"] if self.packets else 0
        self._write_line_raw(f"mitm inject {target} {hex_compact}")
        ack = self._wait_queue(self._mitm_ack_q, timeout=1.5)
        if not ack or not ack.get("ok"):
            return {"ok": False, "ack": ack or {"err": "inject_timeout"}}

        if wait_response_ms > 0:
            time.sleep(min(5.0, wait_response_ms / 1000.0))

        new_pkts = [p for p in list(self.packets) if p.get("seq", 0) > max_seq_before]
        return {"ok": True, "ack": ack, "captured_events": new_pkts}
