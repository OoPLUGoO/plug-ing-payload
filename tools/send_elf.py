#!/usr/bin/env python3
"""CLI helper to test sending a PS5 .elf payload over raw TCP socket."""

from __future__ import annotations

import argparse
import json
import socket
import sys
import time
from pathlib import Path

ROOT_DIR = Path(__file__).resolve().parent.parent
PROFILES_PATH = ROOT_DIR / "profiles.json"
PAYLOADS_DIR = ROOT_DIR / "payloads"


def load_defaults() -> tuple[str, int, int]:
    ip, port, timeout = "192.168.1.50", 9021, 8
    if PROFILES_PATH.exists():
        try:
            data = json.loads(PROFILES_PATH.read_text(encoding="utf-8"))
            s = data.get("settings", {})
            ip = s.get("ps5_ip", ip)
            port = int(s.get("ps5_port", port))
            timeout = int(s.get("tcp_timeout_sec", timeout))
        except Exception:
            pass
    return ip, port, timeout


def resolve_elf(file_arg: str) -> Path:
    p = Path(file_arg)
    if p.exists() and p.is_file():
        return p.resolve()
    candidate = PAYLOADS_DIR / file_arg
    if candidate.exists() and candidate.is_file():
        return candidate.resolve()
    raise FileNotFoundError(f"ELF file not found: '{file_arg}' (also checked {PAYLOADS_DIR})")


def main() -> int:
    def_ip, def_port, def_timeout = load_defaults()
    parser = argparse.ArgumentParser(
        description="Send a PS5 .elf payload over raw TCP socket (default port 9021)."
    )
    parser.add_argument(
        "file",
        nargs="?",
        help="Path to .elf file or filename inside payloads\\ folder.",
    )
    parser.add_argument("--host", default=def_ip, help=f"PS5 IP address (default: {def_ip})")
    parser.add_argument("--port", type=int, default=def_port, help=f"PS5 TCP port (default: {def_port})")
    parser.add_argument("--timeout", type=int, default=def_timeout, help=f"TCP timeout seconds (default: {def_timeout})")
    parser.add_argument("--ping", action="store_true", help="Only test TCP connectivity to host:port")
    parser.add_argument("--dry-run", action="store_true", help="Verify file without opening TCP socket")
    args = parser.parse_args()

    if args.ping:
        start = time.perf_counter()
        try:
            with socket.create_connection((args.host, args.port), timeout=args.timeout):
                ms = int((time.perf_counter() - start) * 1000)
                print(f"[OK] Connected to {args.host}:{args.port} in {ms} ms")
                return 0
        except Exception as exc:
            print(f"[FAIL] Could not reach {args.host}:{args.port}: {exc}")
            return 1

    if not args.file:
        parser.error("Provide an .elf file path/name or use --ping.")

    try:
        elf_path = resolve_elf(args.file)
    except FileNotFoundError as exc:
        print(f"[ERROR] {exc}")
        return 1

    payload = elf_path.read_bytes()
    size = len(payload)
    print(f"[INFO] Payload : {elf_path.name} ({size:,} bytes)")
    print(f"[INFO] Target  : {args.host}:{args.port} (timeout {args.timeout}s)")

    if args.dry_run:
        magic = payload[:4]
        is_elf = magic == b"\x7fELF"
        print(f"[DRY-RUN] ELF header valid: {is_elf} (magic={magic!r})")
        return 0

    start = time.perf_counter()
    sent = 0
    try:
        with socket.create_connection((args.host, args.port), timeout=args.timeout) as sock:
            sock.settimeout(args.timeout)
            chunk_size = 65536
            for offset in range(0, size, chunk_size):
                chunk = payload[offset : offset + chunk_size]
                sock.sendall(chunk)
                sent += len(chunk)
        ms = int((time.perf_counter() - start) * 1000)
        print(f"[OK] Sent {sent:,}/{size:,} bytes in {ms} ms")
        return 0
    except ConnectionRefusedError:
        print(f"[ERROR] Connection refused by {args.host}:{args.port} (is ELF Loader running?)")
        return 2
    except (socket.timeout, TimeoutError):
        print(f"[ERROR] Connection timed out after {args.timeout}s (sent {sent:,}/{size:,} bytes)")
        return 3
    except OSError as exc:
        print(f"[ERROR] Socket error after {sent:,}/{size:,} bytes: {exc}")
        return 4


if __name__ == "__main__":
    sys.exit(main())
