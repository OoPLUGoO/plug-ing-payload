from __future__ import annotations

import asyncio
from contextlib import asynccontextmanager
import json
import os
import re
import socket
import time
from datetime import datetime
from pathlib import Path
from typing import Any, Dict, List, Optional

import requests
import uvicorn
from fastapi import FastAPI, HTTPException, Request
from fastapi.middleware.cors import CORSMiddleware
from fastapi.responses import FileResponse, StreamingResponse
from fastapi.staticfiles import StaticFiles
from pydantic import BaseModel, Field

BASE_DIR = Path(__file__).resolve().parent
PROFILES_PATH = BASE_DIR / "profiles.json"
PAYLOADS_DIR = BASE_DIR / "payloads"
OUTPUT_DIR = BASE_DIR / "output"
STATIC_DIR = BASE_DIR / "static"
ICONS_DIR = STATIC_DIR / "icons"
SESSION_LOG_PATH = OUTPUT_DIR / "session.log"

for _folder in (PAYLOADS_DIR, OUTPUT_DIR, STATIC_DIR, ICONS_DIR):
    _folder.mkdir(parents=True, exist_ok=True)


# ---------------------------------------------------------------------------
# Pydantic Models
# ---------------------------------------------------------------------------

class SettingsModel(BaseModel):
    ps5_ip: str = Field(default="192.168.1.167")
    ps5_port: int = Field(default=9021, ge=1, le=65535)
    tcp_timeout_sec: int = Field(default=8, ge=1, le=120)
    http_timeout_sec: int = Field(default=10, ge=1, le=60)


class PreLaunchPayloadItem(BaseModel):
    file: str
    delay_after_ms: int = Field(default=2000, ge=0, le=60000)


class GameProfileModel(BaseModel):
    id: Optional[str] = None
    name: str = Field(..., min_length=1, max_length=120)
    subtitle: str = Field(default="", max_length=160)
    badge: str = Field(default="PS5", max_length=8)
    accent: str = Field(default="#ff2a85", max_length=24)
    ps5_ip: str = Field(default="")
    ps5_port: int = Field(default=9021, ge=1, le=65535)
    title_id: str = Field(default="", max_length=32)
    launch_url: str = Field(default="", max_length=512)
    launch_method: str = Field(default="GET", max_length=10)
    launch_body: str = Field(default="", max_length=2000)
    launch_headers: Dict[str, str] = Field(default_factory=dict)
    pre_launch_payloads: List[PreLaunchPayloadItem] = Field(default_factory=list)
    post_launch_delay_sec: int = Field(default=45, ge=0, le=600)
    post_launch_payload: str = Field(default="")
    restart_warning: bool = Field(default=False)
    notes: str = Field(default="", max_length=500)


class SequenceStartRequest(BaseModel):
    profile_id: str


class RetryPostRequest(BaseModel):
    profile_id: Optional[str] = None


class AddTimeRequest(BaseModel):
    seconds: int = Field(default=10, ge=1, le=120)


class SinglePayloadSendRequest(BaseModel):
    file: str
    ps5_ip: Optional[str] = None
    ps5_port: Optional[int] = None


class Ps5TestRequest(BaseModel):
    ps5_ip: Optional[str] = None
    ps5_port: Optional[int] = None


# ---------------------------------------------------------------------------
# Storage & Helpers
# ---------------------------------------------------------------------------

DEFAULT_CONFIG: Dict[str, Any] = {
    "settings": {
        "ps5_ip": "192.168.1.167",
        "ps5_port": 9021,
        "tcp_timeout_sec": 8,
        "http_timeout_sec": 10,
    },
    "profiles": [
        {
            "id": "gta-vi-vicefx-thai",
            "name": "GTA VI (ViceFX + Thai Mod)",
            "subtitle": "ViceFX Frame Gen + Thai Localization",
            "badge": "VI",
            "accent": "#ff2a85",
            "ps5_ip": "",
            "ps5_port": 9021,
            "title_id": "PPSA38500",
            "launch_url": "http://127.0.0.1:19113/api/ps5/app/launch",
            "launch_method": "POST",
            "launch_body": "{\"addr\": \"{ps5_ip}\", \"title_id\": \"{title_id}\"}",
            "launch_headers": {},
            "pre_launch_payloads": [
                {"file": "kstuff.elf", "delay_after_ms": 2000},
                {"file": "ShadowMountPlus.elf", "delay_after_ms": 2000},
                {"file": "GTA6 [MOD THAI][PLUG].elf", "delay_after_ms": 2000},
            ],
            "post_launch_delay_sec": 45,
            "post_launch_payload": "ps5-vicefx.elf",
            "restart_warning": True,
            "notes": "Auto-launches PPSA38500 via local PS5Upload engine (127.0.0.1:19113). Reboot PS5 before switching between different frame-generation or FPS payloads.",
        }
    ],
}


def load_config() -> Dict[str, Any]:
    if not PROFILES_PATH.exists():
        save_config(DEFAULT_CONFIG)
        return json.loads(json.dumps(DEFAULT_CONFIG))
    try:
        with PROFILES_PATH.open("r", encoding="utf-8") as f:
            data = json.load(f)
        if "settings" not in data:
            data["settings"] = dict(DEFAULT_CONFIG["settings"])
        if "profiles" not in data or not isinstance(data["profiles"], list):
            data["profiles"] = []
        return data
    except Exception:
        return json.loads(json.dumps(DEFAULT_CONFIG))


def save_config(data: Dict[str, Any]) -> None:
    tmp_path = PROFILES_PATH.with_suffix(".json.tmp")
    with tmp_path.open("w", encoding="utf-8") as f:
        json.dump(data, f, indent=2, ensure_ascii=False)
    tmp_path.replace(PROFILES_PATH)


def slugify(name: str, existing_ids: set[str]) -> str:
    base = re.sub(r"[^a-z0-9]+", "-", name.lower()).strip("-") or "profile"
    candidate = base
    counter = 2
    while candidate in existing_ids:
        candidate = f"{base}-{counter}"
        counter += 1
    return candidate


def list_payload_files() -> List[Dict[str, Any]]:
    items: List[Dict[str, Any]] = []
    if not PAYLOADS_DIR.exists():
        return items
    for entry in sorted(PAYLOADS_DIR.iterdir(), key=lambda p: p.name.lower()):
        if entry.is_file() and entry.suffix.lower() == ".elf":
            stat = entry.stat()
            items.append(
                {
                    "name": entry.name,
                    "size_bytes": stat.st_size,
                    "modified": datetime.fromtimestamp(stat.st_mtime).strftime(
                        "%Y-%m-%d %H:%M:%S"
                    ),
                }
            )
    return items


def resolve_payload_path(filename: str) -> Path:
    if not filename or "/" in filename or "\\" in filename or ".." in filename:
        raise ValueError(f"Invalid payload filename: {filename!r}")
    target = (PAYLOADS_DIR / filename).resolve()
    if target.parent != PAYLOADS_DIR.resolve():
        raise ValueError(f"Payload path escapes payloads directory: {filename!r}")
    return target


def get_lan_ips() -> List[str]:
    ips: List[str] = []
    try:
        hostname = socket.gethostname()
        for info in socket.getaddrinfo(hostname, None, socket.AF_INET):
            ip = info[4][0]
            if not ip.startswith("127.") and ip not in ips:
                ips.append(ip)
    except Exception:
        pass
    try:
        s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        s.settimeout(0.5)
        s.connect(("8.8.8.8", 80))
        primary = s.getsockname()[0]
        s.close()
        if primary and not primary.startswith("127."):
            if primary in ips:
                ips.remove(primary)
            ips.insert(0, primary)
    except Exception:
        pass
    return ips or ["127.0.0.1"]


def send_elf_tcp_sync(
    filename: str,
    host: str,
    port: int,
    timeout_sec: int = 8,
) -> Dict[str, Any]:
    """Send a .elf file over raw TCP socket to PS5 ELF Loader."""
    start_t = time.perf_counter()
    try:
        file_path = resolve_payload_path(filename)
    except ValueError as exc:
        return {
            "ok": False,
            "file": filename,
            "host": host,
            "port": port,
            "bytes_sent": 0,
            "total_bytes": 0,
            "elapsed_ms": 0,
            "error_type": "invalid_filename",
            "error": str(exc),
        }

    if not file_path.exists() or not file_path.is_file():
        return {
            "ok": False,
            "file": filename,
            "host": host,
            "port": port,
            "bytes_sent": 0,
            "total_bytes": 0,
            "elapsed_ms": int((time.perf_counter() - start_t) * 1000),
            "error_type": "file_not_found",
            "error": f"File not found in payloads/: {filename}",
        }

    data = file_path.read_bytes()
    total_bytes = len(data)
    bytes_sent = 0

    try:
        with socket.create_connection((host, int(port)), timeout=timeout_sec) as sock:
            sock.settimeout(timeout_sec)
            chunk_size = 65536
            for offset in range(0, total_bytes, chunk_size):
                chunk = data[offset : offset + chunk_size]
                sock.sendall(chunk)
                bytes_sent += len(chunk)
        elapsed_ms = int((time.perf_counter() - start_t) * 1000)
        return {
            "ok": True,
            "file": filename,
            "host": host,
            "port": int(port),
            "bytes_sent": bytes_sent,
            "total_bytes": total_bytes,
            "elapsed_ms": elapsed_ms,
            "error_type": None,
            "error": None,
        }
    except ConnectionRefusedError:
        elapsed_ms = int((time.perf_counter() - start_t) * 1000)
        return {
            "ok": False,
            "file": filename,
            "host": host,
            "port": int(port),
            "bytes_sent": bytes_sent,
            "total_bytes": total_bytes,
            "elapsed_ms": elapsed_ms,
            "error_type": "connection_refused",
            "error": f"Connection refused by {host}:{port} (is PS5 ELF Loader running?)",
        }
    except (socket.timeout, TimeoutError):
        elapsed_ms = int((time.perf_counter() - start_t) * 1000)
        return {
            "ok": False,
            "file": filename,
            "host": host,
            "port": int(port),
            "bytes_sent": bytes_sent,
            "total_bytes": total_bytes,
            "elapsed_ms": elapsed_ms,
            "error_type": "timeout",
            "error": f"Connection timed out after {timeout_sec}s to {host}:{port}",
        }
    except OSError as exc:
        elapsed_ms = int((time.perf_counter() - start_t) * 1000)
        return {
            "ok": False,
            "file": filename,
            "host": host,
            "port": int(port),
            "bytes_sent": bytes_sent,
            "total_bytes": total_bytes,
            "elapsed_ms": elapsed_ms,
            "error_type": "socket_error",
            "error": f"Socket error sending to {host}:{port}: {exc}",
        }


def render_launch_template(
    template: str, title_id: str, ps5_ip: str, ps5_port: int
) -> str:
    return (
        template.replace("{title_id}", title_id)
        .replace("{ps5_ip}", ps5_ip)
        .replace("{ps5_port}", str(ps5_port))
    )


def call_launch_url_sync(
    url: str,
    timeout_sec: int = 10,
    method: str = "GET",
    body_str: str = "",
    headers: Optional[Dict[str, str]] = None,
) -> Dict[str, Any]:
    start_t = time.perf_counter()
    req_method = (method or "GET").strip().upper()
    if req_method not in ("GET", "POST", "PUT"):
        req_method = "POST" if body_str.strip() else "GET"

    req_headers: Dict[str, str] = {}
    if isinstance(headers, dict):
        for k, v in headers.items():
            if k and v is not None:
                req_headers[str(k)] = str(v)

    kwargs: Dict[str, Any] = {"timeout": timeout_sec, "headers": req_headers}
    body_clean = (body_str or "").strip()
    if body_clean and req_method in ("POST", "PUT"):
        try:
            kwargs["json"] = json.loads(body_clean)
        except json.JSONDecodeError:
            kwargs["data"] = body_clean.encode("utf-8")

    try:
        resp = requests.request(req_method, url, **kwargs)
        elapsed_ms = int((time.perf_counter() - start_t) * 1000)

        resp_json: Optional[Dict[str, Any]] = None
        try:
            parsed = resp.json()
            if isinstance(parsed, dict):
                resp_json = parsed
        except Exception:
            pass

        if 200 <= resp.status_code < 300:
            if resp_json is not None and resp_json.get("ok") is False:
                err_detail = resp_json.get("error") or resp_json.get("message") or "Launch endpoint returned ok=false"
                return {
                    "ok": False,
                    "method": req_method,
                    "status_code": resp.status_code,
                    "elapsed_ms": elapsed_ms,
                    "error": str(err_detail),
                }
            return {
                "ok": True,
                "method": req_method,
                "status_code": resp.status_code,
                "elapsed_ms": elapsed_ms,
                "error": None,
            }

        detail = ""
        if resp_json:
            detail = str(resp_json.get("error") or resp_json.get("reason") or resp_json.get("message") or "")
        if not detail and resp.text:
            detail = resp.text.strip()[:160]

        if resp.status_code == 409 and "friends_playing" in (detail or resp.text):
            err_msg = "HTTP 409: Friends are playing via Play Together (pass confirm_friends=true or launch manually)"
        else:
            err_msg = f"HTTP {resp.status_code} from launch URL" + (f": {detail}" if detail else "")

        return {
            "ok": False,
            "method": req_method,
            "status_code": resp.status_code,
            "elapsed_ms": elapsed_ms,
            "error": err_msg,
        }
    except requests.Timeout:
        return {
            "ok": False,
            "method": req_method,
            "status_code": None,
            "elapsed_ms": int((time.perf_counter() - start_t) * 1000),
            "error": f"Launch URL timed out after {timeout_sec}s",
        }
    except requests.ConnectionError as exc:
        hint = " (is PS5Upload desktop app running?)" if "19113" in url else ""
        return {
            "ok": False,
            "method": req_method,
            "status_code": None,
            "elapsed_ms": int((time.perf_counter() - start_t) * 1000),
            "error": f"Launch URL unreachable{hint}: {exc}",
        }
    except requests.RequestException as exc:
        return {
            "ok": False,
            "method": req_method,
            "status_code": None,
            "elapsed_ms": int((time.perf_counter() - start_t) * 1000),
            "error": f"Launch URL error: {exc}",
        }


def check_ps5upload_engine_sync(ps5_ip: str, timeout_sec: int = 3) -> Dict[str, Any]:
    """Check if local PS5Upload desktop engine (127.0.0.1:19113) is reachable and connected to PS5."""
    try:
        r = requests.get(
            "http://127.0.0.1:19113/api/ps5/status",
            params={"addr": ps5_ip},
            timeout=timeout_sec,
        )
        if r.status_code == 200:
            data = r.json()
            ver = data.get("version", "unknown")
            return {
                "ok": True,
                "version": ver,
                "message": f"PS5Upload engine ready (v{ver}, helper connected to {ps5_ip})",
            }
        return {
            "ok": False,
            "version": None,
            "message": f"PS5Upload engine returned HTTP {r.status_code} for {ps5_ip}",
        }
    except Exception:
        return {
            "ok": False,
            "version": None,
            "message": "PS5Upload engine offline on 127.0.0.1:19113 (open PS5Upload desktop for auto-launch)",
        }


def test_ps5_tcp_sync(host: str, port: int, timeout_sec: int = 3) -> Dict[str, Any]:
    start_t = time.perf_counter()
    try:
        with socket.create_connection((host, int(port)), timeout=timeout_sec):
            pass
        elapsed_ms = int((time.perf_counter() - start_t) * 1000)
        return {
            "ok": True,
            "host": host,
            "port": int(port),
            "elapsed_ms": elapsed_ms,
            "message": f"PS5 port {host}:{port} reachable ({elapsed_ms} ms)",
        }
    except ConnectionRefusedError:
        return {
            "ok": False,
            "host": host,
            "port": int(port),
            "elapsed_ms": int((time.perf_counter() - start_t) * 1000),
            "message": f"Connection refused on {host}:{port} (ELF Loader not listening)",
        }
    except (socket.timeout, TimeoutError):
        return {
            "ok": False,
            "host": host,
            "port": int(port),
            "elapsed_ms": int((time.perf_counter() - start_t) * 1000),
            "message": f"Timed out connecting to {host}:{port}",
        }
    except OSError as exc:
        return {
            "ok": False,
            "host": host,
            "port": int(port),
            "elapsed_ms": int((time.perf_counter() - start_t) * 1000),
            "message": f"Network error for {host}:{port}: {exc}",
        }


# ---------------------------------------------------------------------------
# Live Event Hub & Logger
# ---------------------------------------------------------------------------

class EventHub:
    def __init__(self, max_logs: int = 300) -> None:
        self.max_logs = max_logs
        self._log_seq = 0
        self.logs: List[Dict[str, Any]] = []
        self._subscribers: set[asyncio.Queue] = set()
        self._load_recent_session_log()

    def _load_recent_session_log(self) -> None:
        if not SESSION_LOG_PATH.exists():
            return
        try:
            lines = SESSION_LOG_PATH.read_text(encoding="utf-8", errors="replace").splitlines()
            for line in lines[-80:]:
                if not line.strip():
                    continue
                self._log_seq += 1
                level = "info"
                if "[ERROR]" in line:
                    level = "error"
                elif "[WARN]" in line:
                    level = "warn"
                elif "[OK]" in line or "[SUCCESS]" in line:
                    level = "success"
                self.logs.append(
                    {
                        "id": self._log_seq,
                        "ts": "",
                        "level": level,
                        "source": "history",
                        "message": line,
                    }
                )
        except Exception:
            pass

    def subscribe(self) -> asyncio.Queue:
        q: asyncio.Queue = asyncio.Queue(maxsize=200)
        self._subscribers.add(q)
        return q

    def unsubscribe(self, q: asyncio.Queue) -> None:
        self._subscribers.discard(q)

    def broadcast(self, event_type: str, payload: Any) -> None:
        dead = []
        for q in list(self._subscribers):
            try:
                q.put_nowait({"event": event_type, "data": payload})
            except asyncio.QueueFull:
                dead.append(q)
        for q in dead:
            self._subscribers.discard(q)

    def log(self, level: str, message: str, source: str = "system") -> Dict[str, Any]:
        self._log_seq += 1
        now_str = datetime.now().strftime("%Y-%m-%d %H:%M:%S")
        tag = level.upper()
        entry = {
            "id": self._log_seq,
            "ts": now_str,
            "level": level.lower(),
            "source": source,
            "message": message,
        }
        self.logs.append(entry)
        if len(self.logs) > self.max_logs:
            self.logs = self.logs[-self.max_logs :]

        line = f"[{now_str}] [{tag}] [{source}] {message}\n"
        try:
            with SESSION_LOG_PATH.open("a", encoding="utf-8") as f:
                f.write(line)
        except Exception:
            pass

        self.broadcast("log", entry)
        return entry

    def clear_logs(self) -> None:
        self.logs.clear()
        self.log("info", "Log view cleared by user.", source="system")


# ---------------------------------------------------------------------------
# Sequence Runner Engine
# ---------------------------------------------------------------------------

class SequenceManager:
    def __init__(self, hub: EventHub) -> None:
        self.hub = hub
        self._task: Optional[asyncio.Task] = None
        self._cancel_requested = False
        self._send_post_now_requested = False
        self._paused = False
        self.state: Dict[str, Any] = self._blank_state()

    def _blank_state(self) -> Dict[str, Any]:
        return {
            "active": False,
            "status": "idle",
            "profile_id": None,
            "profile_name": "",
            "target_ip": "",
            "target_port": 9021,
            "restart_warning": False,
            "current_step_label": "Ready",
            "pre_steps": [],
            "launch_step": {
                "url": "",
                "status": "pending",
                "message": "",
            },
            "manual_launch_prompt": False,
            "countdown_total_sec": 0,
            "countdown_remaining_sec": 0.0,
            "paused": False,
            "post_step": {
                "file": "",
                "status": "pending",
                "bytes_sent": 0,
                "total_bytes": 0,
                "elapsed_ms": 0,
                "error": None,
            },
            "can_retry_post": False,
            "error": None,
            "started_at": None,
            "finished_at": None,
        }

    def _emit_state(self) -> None:
        self.hub.broadcast("state", self.state)

    def _resolve_target(self, profile: Dict[str, Any], settings: Dict[str, Any]) -> tuple[str, int, int, int]:
        ip = (profile.get("ps5_ip") or "").strip() or (settings.get("ps5_ip") or "192.168.1.167").strip()
        port = int(profile.get("ps5_port") or settings.get("ps5_port") or 9021)
        tcp_timeout = int(settings.get("tcp_timeout_sec") or 8)
        http_timeout = int(settings.get("http_timeout_sec") or 10)
        return ip, port, tcp_timeout, http_timeout

    async def start(self, profile_id: str) -> Dict[str, Any]:
        if self._task and not self._task.done():
            raise HTTPException(
                status_code=409,
                detail="A payload sequence is already running. Cancel it first.",
            )

        cfg = load_config()
        profile = next((p for p in cfg["profiles"] if p["id"] == profile_id), None)
        if not profile:
            raise HTTPException(status_code=404, detail=f"Profile '{profile_id}' not found.")

        settings = cfg.get("settings", {})
        target_ip, target_port, tcp_timeout, http_timeout = self._resolve_target(profile, settings)

        self._cancel_requested = False
        self._send_post_now_requested = False
        self._paused = False

        pre_payloads = profile.get("pre_launch_payloads", [])
        post_payload = (profile.get("post_launch_payload") or "").strip()
        post_delay = int(profile.get("post_launch_delay_sec") or 0)

        self.state = {
            "active": True,
            "status": "running_pre",
            "profile_id": profile["id"],
            "profile_name": profile["name"],
            "target_ip": target_ip,
            "target_port": target_port,
            "restart_warning": bool(profile.get("restart_warning", False)),
            "current_step_label": "Starting payload sequence...",
            "pre_steps": [
                {
                    "index": idx + 1,
                    "file": item["file"],
                    "delay_after_ms": int(item.get("delay_after_ms", 2000)),
                    "status": "pending",
                    "bytes_sent": 0,
                    "total_bytes": 0,
                    "elapsed_ms": 0,
                    "error": None,
                }
                for idx, item in enumerate(pre_payloads)
            ],
            "launch_step": {
                "url": (profile.get("launch_url") or "").strip(),
                "status": "pending",
                "message": "",
            },
            "manual_launch_prompt": False,
            "countdown_total_sec": post_delay,
            "countdown_remaining_sec": float(post_delay),
            "paused": False,
            "post_step": {
                "file": post_payload,
                "status": "pending" if post_payload else "skipped",
                "bytes_sent": 0,
                "total_bytes": 0,
                "elapsed_ms": 0,
                "error": None,
            },
            "can_retry_post": False,
            "error": None,
            "started_at": datetime.now().strftime("%H:%M:%S"),
            "finished_at": None,
        }
        self._emit_state()

        self._task = asyncio.create_task(
            self._run_sequence(profile, target_ip, target_port, tcp_timeout, http_timeout)
        )
        return self.state

    async def _sleep_controllable(self, duration_sec: float) -> bool:
        """Sleep while honoring cancel/pause. Returns False if cancelled."""
        remaining = max(0.0, duration_sec)
        last = time.monotonic()
        while remaining > 0:
            if self._cancel_requested:
                return False
            await asyncio.sleep(0.1)
            now = time.monotonic()
            if not self._paused:
                remaining -= now - last
            last = now
        return not self._cancel_requested

    async def _run_sequence(
        self,
        profile: Dict[str, Any],
        target_ip: str,
        target_port: int,
        tcp_timeout: int,
        http_timeout: int,
    ) -> None:
        self.hub.log(
            "info",
            f"=== Sequence started: {profile['name']} -> {target_ip}:{target_port} ===",
            source="sequence",
        )
        if profile.get("restart_warning"):
            self.hub.log(
                "warn",
                "Reminder: Reboot PS5 before switching between different frame-gen payloads.",
                source="sequence",
            )

        try:
            # ---------------------------------------------------------------
            # STEP 1: Pre-launch payloads
            # ---------------------------------------------------------------
            total_pre = len(self.state["pre_steps"])
            for i, step in enumerate(self.state["pre_steps"]):
                if self._cancel_requested:
                    self._finish_cancelled()
                    return

                step["status"] = "sending"
                self.state["status"] = "running_pre"
                self.state["current_step_label"] = (
                    f"Step 1: Sending payload {i + 1}/{total_pre} ({step['file']})"
                )
                self._emit_state()

                self.hub.log(
                    "info",
                    f"[{i + 1}/{total_pre}] Sending {step['file']} -> {target_ip}:{target_port}...",
                    source="tcp",
                )

                res = await asyncio.to_thread(
                    send_elf_tcp_sync, step["file"], target_ip, target_port, tcp_timeout
                )
                step["bytes_sent"] = res["bytes_sent"]
                step["total_bytes"] = res["total_bytes"]
                step["elapsed_ms"] = res["elapsed_ms"]

                if not res["ok"]:
                    step["status"] = "failed"
                    step["error"] = res["error"]
                    self.state["status"] = "failed"
                    self.state["active"] = False
                    self.state["error"] = res["error"]
                    self.state["current_step_label"] = f"Failed on {step['file']}"
                    self.state["finished_at"] = datetime.now().strftime("%H:%M:%S")
                    self.hub.log("error", f"[{i + 1}/{total_pre}] {res['error']}", source="tcp")
                    self._emit_state()
                    return

                step["status"] = "done"
                self.hub.log(
                    "success",
                    f"[{i + 1}/{total_pre}] Sent {step['file']} ({res['bytes_sent']:,} bytes in {res['elapsed_ms']} ms)",
                    source="tcp",
                )
                self._emit_state()

                delay_ms = int(step.get("delay_after_ms", 2000))
                if delay_ms > 0:
                    step["status"] = "waiting"
                    self.state["current_step_label"] = (
                        f"Waiting {delay_ms} ms after {step['file']}..."
                    )
                    self._emit_state()
                    ok = await self._sleep_controllable(delay_ms / 1000.0)
                    step["status"] = "done"
                    if not ok:
                        self._finish_cancelled()
                        return

            # ---------------------------------------------------------------
            # STEP 2: Launch Game (HTTP URL or Manual Prompt)
            # ---------------------------------------------------------------
            if self._cancel_requested:
                self._finish_cancelled()
                return

            self.state["status"] = "launching"
            raw_launch_url = (profile.get("launch_url") or "").strip()
            title_id = (profile.get("title_id") or "").strip()

            if raw_launch_url:
                resolved_url = render_launch_template(
                    raw_launch_url, title_id, target_ip, target_port
                )
                raw_body = (profile.get("launch_body") or "").strip()
                resolved_body = (
                    render_launch_template(raw_body, title_id, target_ip, target_port)
                    if raw_body
                    else ""
                )
                launch_method = (
                    (profile.get("launch_method") or ("POST" if resolved_body else "GET"))
                    .strip()
                    .upper()
                )
                raw_headers = profile.get("launch_headers") or {}
                resolved_headers = {
                    str(k): render_launch_template(str(v), title_id, target_ip, target_port)
                    for k, v in raw_headers.items()
                    if isinstance(raw_headers, dict)
                }

                self.state["launch_step"]["url"] = resolved_url
                self.state["launch_step"]["status"] = "calling"
                self.state["current_step_label"] = (
                    f"Step 2: Auto-launching {title_id or 'game'} ({launch_method})..."
                )
                self._emit_state()

                body_preview = f" body={resolved_body}" if resolved_body else ""
                self.hub.log(
                    "info",
                    f"Step 2: {launch_method} {resolved_url}{body_preview}",
                    source="launch",
                )
                lres = await asyncio.to_thread(
                    call_launch_url_sync,
                    resolved_url,
                    http_timeout,
                    launch_method,
                    resolved_body,
                    resolved_headers,
                )
                if lres["ok"]:
                    self.state["launch_step"]["status"] = "auto_launched"
                    self.state["launch_step"]["message"] = (
                        f"Auto-launched {title_id or 'game'} on {target_ip} "
                        f"({lres['method']} HTTP {lres['status_code']}, {lres['elapsed_ms']} ms)"
                    )
                    self.state["manual_launch_prompt"] = False
                    self.hub.log("success", self.state["launch_step"]["message"], source="launch")
                else:
                    self.state["launch_step"]["status"] = "manual_prompt"
                    self.state["launch_step"]["message"] = (
                        f"Auto-launch failed ({lres['error']}). Open the game on PS5 now!"
                    )
                    self.state["manual_launch_prompt"] = True
                    self.hub.log("warn", self.state["launch_step"]["message"], source="launch")
            else:
                self.state["launch_step"]["status"] = "manual_prompt"
                self.state["launch_step"]["message"] = "Open the game on PS5 now"
                self.state["manual_launch_prompt"] = True
                self.hub.log(
                    "warn",
                    "Step 2: No launch_url configured -> Open the game on PS5 now!",
                    source="launch",
                )

            self._emit_state()

            # ---------------------------------------------------------------
            # STEP 3: Post-launch Countdown Timer
            # ---------------------------------------------------------------
            post_file = (profile.get("post_launch_payload") or "").strip()
            if not post_file:
                self.state["status"] = "completed"
                self.state["active"] = False
                self.state["current_step_label"] = "Sequence complete (no post-launch payload)."
                self.state["finished_at"] = datetime.now().strftime("%H:%M:%S")
                self.hub.log("success", "Sequence complete (no post-launch payload).", source="sequence")
                self._emit_state()
                return

            delay_sec = float(profile.get("post_launch_delay_sec") or 0)
            self.state["countdown_total_sec"] = int(delay_sec)
            self.state["countdown_remaining_sec"] = delay_sec
            self.state["status"] = "countdown"
            self.state["current_step_label"] = (
                f"Step 3: Waiting {int(delay_sec)}s before sending {post_file}"
            )
            self._emit_state()

            self.hub.log(
                "info",
                f"Step 3: Countdown started ({int(delay_sec)}s) before sending #{len(self.state['pre_steps']) + 1} ({post_file})",
                source="timer",
            )

            last_tick = time.monotonic()
            last_emit_whole = int(delay_sec)
            while self.state["countdown_remaining_sec"] > 0:
                if self._cancel_requested:
                    self._finish_cancelled()
                    return
                if self._send_post_now_requested:
                    self.hub.log(
                        "info",
                        "User triggered 'Send #4 Now' — skipping remaining countdown.",
                        source="timer",
                    )
                    self.state["countdown_remaining_sec"] = 0.0
                    self._emit_state()
                    break

                await asyncio.sleep(0.2)
                now = time.monotonic()
                if not self._paused:
                    delta = now - last_tick
                    self.state["countdown_remaining_sec"] = max(
                        0.0, self.state["countdown_remaining_sec"] - delta
                    )
                    self.state["status"] = "countdown"
                    self.state["paused"] = False
                else:
                    self.state["status"] = "paused"
                    self.state["paused"] = True
                last_tick = now

                whole = int(self.state["countdown_remaining_sec"] + 0.999)
                if whole != last_emit_whole or self._paused:
                    last_emit_whole = whole
                    self.state["current_step_label"] = (
                        f"Paused at {whole}s — {post_file}"
                        if self._paused
                        else f"Step 3: Sending {post_file} in {whole}s..."
                    )
                    self._emit_state()

            # ---------------------------------------------------------------
            # STEP 4: Send Post-Launch Payload (#4)
            # ---------------------------------------------------------------
            if self._cancel_requested:
                self._finish_cancelled()
                return

            await self._execute_post_payload(post_file, target_ip, target_port, tcp_timeout)

        except asyncio.CancelledError:
            self._finish_cancelled()
        except Exception as exc:
            self.state["status"] = "failed"
            self.state["active"] = False
            self.state["error"] = str(exc)
            self.state["finished_at"] = datetime.now().strftime("%H:%M:%S")
            self.hub.log("error", f"Unexpected sequence error: {exc}", source="sequence")
            self._emit_state()

    async def _execute_post_payload(
        self, post_file: str, target_ip: str, target_port: int, tcp_timeout: int
    ) -> Dict[str, Any]:
        self.state["status"] = "running_post"
        self.state["paused"] = False
        self.state["post_step"]["file"] = post_file
        self.state["post_step"]["status"] = "sending"
        self.state["post_step"]["error"] = None
        self.state["current_step_label"] = f"Step 4: Sending {post_file} -> {target_ip}:{target_port}"
        self._emit_state()

        self.hub.log(
            "info",
            f"Step 4: Sending post-launch payload {post_file} -> {target_ip}:{target_port}...",
            source="tcp",
        )

        res = await asyncio.to_thread(
            send_elf_tcp_sync, post_file, target_ip, target_port, tcp_timeout
        )
        self.state["post_step"]["bytes_sent"] = res["bytes_sent"]
        self.state["post_step"]["total_bytes"] = res["total_bytes"]
        self.state["post_step"]["elapsed_ms"] = res["elapsed_ms"]
        self.state["can_retry_post"] = True
        self.state["active"] = False
        self.state["finished_at"] = datetime.now().strftime("%H:%M:%S")

        if res["ok"]:
            self.state["post_step"]["status"] = "done"
            self.state["status"] = "completed"
            self.state["error"] = None
            self.state["current_step_label"] = f"All payloads sent! ({post_file} OK)"
            self.hub.log(
                "success",
                f"Step 4 OK: Sent {post_file} ({res['bytes_sent']:,} bytes in {res['elapsed_ms']} ms)",
                source="tcp",
            )
        else:
            self.state["post_step"]["status"] = "failed"
            self.state["post_step"]["error"] = res["error"]
            self.state["status"] = "failed"
            self.state["error"] = res["error"]
            self.state["current_step_label"] = f"Step 4 failed ({post_file}) — Tap Retry #4"
            self.hub.log("error", f"Step 4 FAILED: {res['error']}", source="tcp")

        self._emit_state()
        return res

    def _finish_cancelled(self) -> None:
        self.state["active"] = False
        self.state["paused"] = False
        self.state["status"] = "cancelled"
        self.state["current_step_label"] = "Sequence cancelled."
        self.state["finished_at"] = datetime.now().strftime("%H:%M:%S")
        if self.state["post_step"].get("file"):
            self.state["can_retry_post"] = True
        self.hub.log("warn", "Sequence cancelled by user.", source="sequence")
        self._emit_state()

    def pause(self) -> Dict[str, Any]:
        if not self.state["active"]:
            return self.state
        self._paused = True
        self.state["paused"] = True
        if self.state["status"] == "countdown":
            self.state["status"] = "paused"
        self.hub.log("info", "Countdown paused.", source="timer")
        self._emit_state()
        return self.state

    def resume(self) -> Dict[str, Any]:
        if not self.state["active"]:
            return self.state
        self._paused = False
        self.state["paused"] = False
        if self.state["status"] == "paused":
            self.state["status"] = "countdown"
        self.hub.log("info", "Countdown resumed.", source="timer")
        self._emit_state()
        return self.state

    def add_time(self, seconds: int) -> Dict[str, Any]:
        if not self.state["active"]:
            return self.state
        self.state["countdown_remaining_sec"] += float(seconds)
        self.state["countdown_total_sec"] = max(
            int(self.state["countdown_total_sec"]),
            int(self.state["countdown_remaining_sec"] + 0.999),
        )
        self.hub.log("info", f"Added +{seconds}s to countdown.", source="timer")
        self._emit_state()
        return self.state

    def send_post_now(self) -> Dict[str, Any]:
        if not self.state["active"]:
            raise HTTPException(status_code=400, detail="No active sequence to accelerate.")
        self._paused = False
        self.state["paused"] = False
        self._send_post_now_requested = True
        return self.state

    def cancel(self) -> Dict[str, Any]:
        if not self.state["active"]:
            return self.state
        self._cancel_requested = True
        self._paused = False
        return self.state

    async def retry_post(self, profile_id: Optional[str] = None) -> Dict[str, Any]:
        if self._task and not self._task.done():
            raise HTTPException(
                status_code=409,
                detail="Wait for or cancel the active sequence before retrying #4.",
            )

        cfg = load_config()
        pid = profile_id or self.state.get("profile_id")
        if not pid:
            raise HTTPException(status_code=400, detail="No profile specified for Retry #4.")

        profile = next((p for p in cfg["profiles"] if p["id"] == pid), None)
        if not profile:
            raise HTTPException(status_code=404, detail=f"Profile '{pid}' not found.")

        post_file = (profile.get("post_launch_payload") or "").strip()
        if not post_file:
            raise HTTPException(
                status_code=400, detail="Selected profile has no post_launch_payload configured."
            )

        settings = cfg.get("settings", {})
        target_ip, target_port, tcp_timeout, _ = self._resolve_target(profile, settings)

        self.state["profile_id"] = profile["id"]
        self.state["profile_name"] = profile["name"]
        self.state["target_ip"] = target_ip
        self.state["target_port"] = target_port
        self.state["active"] = True

        self.hub.log(
            "info",
            f"Retrying post-launch payload #4 ({post_file}) -> {target_ip}:{target_port}",
            source="sequence",
        )
        res = await self._execute_post_payload(post_file, target_ip, target_port, tcp_timeout)
        return {"result": res, "state": self.state}


# ---------------------------------------------------------------------------
# FastAPI Application
# ---------------------------------------------------------------------------

hub = EventHub()
seq = SequenceManager(hub)


@asynccontextmanager
async def lifespan(_app: FastAPI):
    load_config()
    hub.log(
        "info",
        f"[PLUG]-ing - Payload server started. LAN IPs: {', '.join(get_lan_ips())} (port 8080)",
        source="server",
    )
    yield


app = FastAPI(title="[PLUG]-ing - Payload", version="1.0.0", lifespan=lifespan)
app.add_middleware(
    CORSMiddleware,
    allow_origins=["*"],
    allow_methods=["*"],
    allow_headers=["*"],
)

app.mount("/static", StaticFiles(directory=str(STATIC_DIR)), name="static")


# PWA Root Endpoints
@app.get("/")
async def index() -> FileResponse:
    return FileResponse(STATIC_DIR / "index.html", media_type="text/html; charset=utf-8")


@app.get("/manifest.json")
async def manifest() -> FileResponse:
    return FileResponse(
        STATIC_DIR / "manifest.json",
        media_type="application/manifest+json; charset=utf-8",
        headers={"Cache-Control": "no-cache"},
    )


@app.get("/sw.js")
async def service_worker() -> FileResponse:
    return FileResponse(
        STATIC_DIR / "sw.js",
        media_type="application/javascript; charset=utf-8",
        headers={
            "Cache-Control": "no-cache, no-store, must-revalidate",
            "Service-Worker-Allowed": "/",
        },
    )


# Config & Profiles REST API
@app.get("/api/health")
async def api_health() -> Dict[str, Any]:
    return {
        "ok": True,
        "app": "[PLUG]-ing - Payload",
        "lan_ips": get_lan_ips(),
        "port": 8080,
    }


@app.get("/api/config")
async def api_get_config() -> Dict[str, Any]:
    cfg = load_config()
    return {
        "settings": cfg["settings"],
        "profiles": cfg["profiles"],
        "payloads": list_payload_files(),
        "lan_ips": get_lan_ips(),
        "sequence": seq.state,
    }


@app.put("/api/settings")
async def api_update_settings(body: SettingsModel) -> Dict[str, Any]:
    cfg = load_config()
    cfg["settings"] = body.model_dump()
    save_config(cfg)
    hub.log(
        "info",
        f"Saved PS5 settings: {body.ps5_ip}:{body.ps5_port} (TCP timeout {body.tcp_timeout_sec}s)",
        source="settings",
    )
    return {"ok": True, "settings": cfg["settings"]}


@app.get("/api/payloads")
async def api_list_payloads() -> Dict[str, Any]:
    return {"payloads": list_payload_files(), "folder": str(PAYLOADS_DIR)}


@app.get("/api/profiles")
async def api_get_profiles() -> Dict[str, Any]:
    cfg = load_config()
    return {"profiles": cfg["profiles"]}


@app.post("/api/profiles")
async def api_create_profile(body: GameProfileModel) -> Dict[str, Any]:
    cfg = load_config()
    existing_ids = {p["id"] for p in cfg["profiles"]}
    data = body.model_dump()
    if not data.get("id") or data["id"] in existing_ids:
        data["id"] = slugify(data["name"], existing_ids)
    cfg["profiles"].append(data)
    save_config(cfg)
    hub.log("info", f"Created profile: {data['name']} ({data['id']})", source="profiles")
    return {"ok": True, "profile": data}


@app.put("/api/profiles/{profile_id}")
async def api_update_profile(profile_id: str, body: GameProfileModel) -> Dict[str, Any]:
    cfg = load_config()
    for idx, p in enumerate(cfg["profiles"]):
        if p["id"] == profile_id:
            updated = body.model_dump()
            updated["id"] = profile_id
            cfg["profiles"][idx] = updated
            save_config(cfg)
            hub.log("info", f"Updated profile: {updated['name']}", source="profiles")
            return {"ok": True, "profile": updated}
    raise HTTPException(status_code=404, detail=f"Profile '{profile_id}' not found.")


@app.delete("/api/profiles/{profile_id}")
async def api_delete_profile(profile_id: str) -> Dict[str, Any]:
    cfg = load_config()
    before = len(cfg["profiles"])
    deleted_name = ""
    kept = []
    for p in cfg["profiles"]:
        if p["id"] == profile_id:
            deleted_name = p.get("name", profile_id)
        else:
            kept.append(p)
    if len(kept) == before:
        raise HTTPException(status_code=404, detail=f"Profile '{profile_id}' not found.")
    cfg["profiles"] = kept
    save_config(cfg)
    hub.log("warn", f"Deleted profile: {deleted_name}", source="profiles")
    return {"ok": True, "deleted_id": profile_id}


@app.post("/api/profiles/export")
async def api_export_profiles() -> Dict[str, Any]:
    cfg = load_config()
    stamp = datetime.now().strftime("%Y%m%d_%H%M%S")
    export_name = f"profiles_export_{stamp}.json"
    export_path = OUTPUT_DIR / export_name
    with export_path.open("w", encoding="utf-8") as f:
        json.dump(cfg, f, indent=2, ensure_ascii=False)
    hub.log("success", f"Exported profiles to output/{export_name}", source="export")
    return {"ok": True, "filename": export_name, "path": str(export_path), "data": cfg}


# PS5 Direct Test & Single Payload Send
@app.post("/api/ps5/test")
async def api_test_ps5(body: Ps5TestRequest) -> Dict[str, Any]:
    cfg = load_config()
    settings = cfg["settings"]
    host = (body.ps5_ip or "").strip() or settings["ps5_ip"]
    port = int(body.ps5_port or settings["ps5_port"])
    res, ps5upload = await asyncio.gather(
        asyncio.to_thread(test_ps5_tcp_sync, host, port, 3),
        asyncio.to_thread(check_ps5upload_engine_sync, host, 3),
    )
    res["ps5upload"] = ps5upload
    hub.log("success" if res["ok"] else "warn", res["message"], source="ping")
    hub.log("success" if ps5upload["ok"] else "info", ps5upload["message"], source="ps5upload")
    return res


@app.post("/api/ps5/launch-profile")
async def api_launch_profile_only(body: SequenceStartRequest) -> Dict[str, Any]:
    """Trigger only Step 2 (game launch URL) for a profile without running payloads."""
    cfg = load_config()
    profile = next((p for p in cfg["profiles"] if p["id"] == body.profile_id), None)
    if not profile:
        raise HTTPException(status_code=404, detail=f"Profile '{body.profile_id}' not found.")
    raw_url = (profile.get("launch_url") or "").strip()
    if not raw_url:
        raise HTTPException(status_code=400, detail="Profile has no launch_url configured.")

    settings = cfg["settings"]
    target_ip = (profile.get("ps5_ip") or "").strip() or settings["ps5_ip"]
    target_port = int(profile.get("ps5_port") or settings["ps5_port"] or 9021)
    http_timeout = int(settings.get("http_timeout_sec") or 10)
    title_id = (profile.get("title_id") or "").strip()

    resolved_url = render_launch_template(raw_url, title_id, target_ip, target_port)
    raw_body = (profile.get("launch_body") or "").strip()
    resolved_body = (
        render_launch_template(raw_body, title_id, target_ip, target_port)
        if raw_body
        else ""
    )
    method = (profile.get("launch_method") or ("POST" if resolved_body else "GET")).strip().upper()
    raw_headers = profile.get("launch_headers") or {}
    resolved_headers = {
        str(k): render_launch_template(str(v), title_id, target_ip, target_port)
        for k, v in raw_headers.items()
        if isinstance(raw_headers, dict)
    }

    hub.log("info", f"Direct launch: {method} {resolved_url} ({title_id})", source="launch")
    lres = await asyncio.to_thread(
        call_launch_url_sync, resolved_url, http_timeout, method, resolved_body, resolved_headers
    )
    if lres["ok"]:
        hub.log(
            "success",
            f"Launched {title_id or profile['name']} on {target_ip} ({lres['elapsed_ms']} ms)",
            source="launch",
        )
    else:
        hub.log("error", f"Direct launch failed: {lres['error']}", source="launch")
    return lres


@app.post("/api/payload/send")
async def api_send_single_payload(body: SinglePayloadSendRequest) -> Dict[str, Any]:
    cfg = load_config()
    settings = cfg["settings"]
    host = (body.ps5_ip or "").strip() or settings["ps5_ip"]
    port = int(body.ps5_port or settings["ps5_port"])
    timeout_sec = int(settings.get("tcp_timeout_sec", 8))

    hub.log("info", f"Manual send: {body.file} -> {host}:{port}", source="tcp")
    res = await asyncio.to_thread(send_elf_tcp_sync, body.file, host, port, timeout_sec)
    if res["ok"]:
        hub.log(
            "success",
            f"Manual send OK: {body.file} ({res['bytes_sent']:,} bytes in {res['elapsed_ms']} ms)",
            source="tcp",
        )
    else:
        hub.log("error", f"Manual send FAILED: {res['error']}", source="tcp")
    return res


# Sequence Controller API
@app.get("/api/sequence/status")
async def api_sequence_status() -> Dict[str, Any]:
    return seq.state


@app.post("/api/sequence/start")
async def api_sequence_start(body: SequenceStartRequest) -> Dict[str, Any]:
    return await seq.start(body.profile_id)


@app.post("/api/sequence/pause")
async def api_sequence_pause() -> Dict[str, Any]:
    return seq.pause()


@app.post("/api/sequence/resume")
async def api_sequence_resume() -> Dict[str, Any]:
    return seq.resume()


@app.post("/api/sequence/add-time")
async def api_sequence_add_time(body: AddTimeRequest) -> Dict[str, Any]:
    return seq.add_time(body.seconds)


@app.post("/api/sequence/send-post-now")
async def api_sequence_send_post_now() -> Dict[str, Any]:
    return seq.send_post_now()


@app.post("/api/sequence/cancel")
async def api_sequence_cancel() -> Dict[str, Any]:
    return seq.cancel()


@app.post("/api/sequence/retry-post")
async def api_sequence_retry_post(body: RetryPostRequest) -> Dict[str, Any]:
    return await seq.retry_post(body.profile_id)


# Live Logs & SSE Stream
@app.get("/api/logs")
async def api_get_logs() -> Dict[str, Any]:
    return {"logs": hub.logs, "log_file": str(SESSION_LOG_PATH)}


@app.delete("/api/logs")
async def api_clear_logs() -> Dict[str, Any]:
    hub.clear_logs()
    return {"ok": True}


@app.get("/api/events")
async def api_events(request: Request) -> StreamingResponse:
    queue = hub.subscribe()

    async def event_generator():
        try:
            init_payload = json.dumps(seq.state, ensure_ascii=False)
            yield f"event: state\ndata: {init_payload}\n\n"
            while True:
                if await request.is_disconnected():
                    break
                try:
                    msg = await asyncio.wait_for(queue.get(), timeout=15.0)
                    payload = json.dumps(msg["data"], ensure_ascii=False)
                    yield f"event: {msg['event']}\ndata: {payload}\n\n"
                except asyncio.TimeoutError:
                    yield ": keepalive\n\n"
        finally:
            hub.unsubscribe(queue)

    return StreamingResponse(
        event_generator(),
        media_type="text/event-stream",
        headers={
            "Cache-Control": "no-cache",
            "Connection": "keep-alive",
            "X-Accel-Buffering": "no",
        },
    )


if __name__ == "__main__":
    host = os.environ.get("PLUG_HOST", "0.0.0.0")
    port = int(os.environ.get("PLUG_PORT", "8080"))
    print("=" * 60)
    print("  [PLUG]-ing - Payload  |  PS5 Mobile-First PWA Server")
    print("=" * 60)
    print(f"  Local URL : http://127.0.0.1:{port}")
    for ip in get_lan_ips():
        print(f"  Phone URL : http://{ip}:{port}")
    print(f"  Payloads  : {PAYLOADS_DIR}")
    print(f"  Logs      : {SESSION_LOG_PATH}")
    print("=" * 60)
    uvicorn.run(app, host=host, port=port, log_level="info")
