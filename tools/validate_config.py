#!/usr/bin/env python3
"""Validate profiles.json and check referenced .elf files inside payloads\\."""

from __future__ import annotations

import argparse
import ipaddress
import json
import sys
from datetime import datetime
from pathlib import Path

ROOT_DIR = Path(__file__).resolve().parent.parent
PROFILES_PATH = ROOT_DIR / "profiles.json"
PAYLOADS_DIR = ROOT_DIR / "payloads"
OUTPUT_DIR = ROOT_DIR / "output"


def is_valid_host(value: str) -> bool:
    if not value:
        return False
    try:
        ipaddress.ip_address(value)
        return True
    except ValueError:
        # Allow local hostnames like ps5.local
        return all(c.isalnum() or c in ".-_" for c in value)


def validate(config_path: Path) -> tuple[list[str], list[str], dict | None]:
    errors: list[str] = []
    warnings: list[str] = []

    if not config_path.exists():
        return [f"Config file not found: {config_path}"], warnings, None

    try:
        data = json.loads(config_path.read_text(encoding="utf-8"))
    except Exception as exc:
        return [f"Invalid JSON syntax: {exc}"], warnings, None

    if not isinstance(data, dict):
        return ["Root JSON value must be an object."], warnings, None

    settings = data.get("settings")
    if not isinstance(settings, dict):
        errors.append("Missing or invalid 'settings' object.")
    else:
        ip = str(settings.get("ps5_ip", "")).strip()
        if not is_valid_host(ip):
            errors.append(f"settings.ps5_ip is invalid: {ip!r}")
        port = settings.get("ps5_port")
        if not isinstance(port, int) or not (1 <= port <= 65535):
            errors.append(f"settings.ps5_port must be 1..65535, got {port!r}")
        timeout = settings.get("tcp_timeout_sec", 8)
        if not isinstance(timeout, int) or not (1 <= timeout <= 120):
            errors.append(f"settings.tcp_timeout_sec must be 1..120, got {timeout!r}")

    profiles = data.get("profiles")
    if not isinstance(profiles, list):
        errors.append("Missing or invalid 'profiles' array.")
        return errors, warnings, data

    seen_ids: set[str] = set()
    for idx, p in enumerate(profiles):
        label = f"profiles[{idx}]"
        if not isinstance(p, dict):
            errors.append(f"{label} must be an object.")
            continue

        pid = str(p.get("id", "")).strip()
        name = str(p.get("name", "")).strip()
        if not pid:
            errors.append(f"{label}.id is required.")
        elif pid in seen_ids:
            errors.append(f"Duplicate profile id: {pid!r}")
        seen_ids.add(pid)

        if not name:
            errors.append(f"{label}.name is required.")

        p_ip = str(p.get("ps5_ip", "")).strip()
        if p_ip and not is_valid_host(p_ip):
            errors.append(f"{label}.ps5_ip is invalid: {p_ip!r}")

        p_port = p.get("ps5_port", 9021)
        if not isinstance(p_port, int) or not (1 <= p_port <= 65535):
            errors.append(f"{label}.ps5_port must be 1..65535, got {p_port!r}")

        pre = p.get("pre_launch_payloads", [])
        if not isinstance(pre, list):
            errors.append(f"{label}.pre_launch_payloads must be a list.")
        else:
            for j, item in enumerate(pre):
                if not isinstance(item, dict) or not item.get("file"):
                    errors.append(f"{label}.pre_launch_payloads[{j}] missing 'file'.")
                    continue
                fname = str(item["file"])
                delay_ms = item.get("delay_after_ms", 2000)
                if not isinstance(delay_ms, int) or delay_ms < 0:
                    errors.append(f"{label}.pre_launch_payloads[{j}].delay_after_ms invalid: {delay_ms!r}")
                if not (PAYLOADS_DIR / fname).exists():
                    warnings.append(f"[{name or pid}] Missing in payloads\\: {fname}")

        delay_sec = p.get("post_launch_delay_sec", 45)
        if not isinstance(delay_sec, int) or not (0 <= delay_sec <= 600):
            errors.append(f"{label}.post_launch_delay_sec must be 0..600, got {delay_sec!r}")

        post_file = str(p.get("post_launch_payload", "")).strip()
        if post_file and not (PAYLOADS_DIR / post_file).exists():
            warnings.append(f"[{name or pid}] Missing post-launch file in payloads\\: {post_file}")

        launch_url = str(p.get("launch_url", "")).strip()
        launch_method = str(p.get("launch_method", "GET")).strip().upper()
        launch_body = str(p.get("launch_body", "")).strip()
        if launch_method not in ("GET", "POST", "PUT"):
            errors.append(f"{label}.launch_method must be GET, POST, or PUT, got {launch_method!r}")
        if (launch_url and "{title_id}" in launch_url or "{title_id}" in launch_body) and not str(p.get("title_id", "")).strip():
            warnings.append(f"[{name or pid}] launch template uses {{title_id}} but title_id is blank.")
        if launch_body:
            rendered = (
                launch_body.replace("{title_id}", str(p.get("title_id", "PPSA00000")))
                .replace("{ps5_ip}", p_ip or str(settings.get("ps5_ip", "192.168.1.167")))
                .replace("{ps5_port}", str(p_port))
            )
            try:
                json.loads(rendered)
            except json.JSONDecodeError as exc:
                errors.append(f"{label}.launch_body is not valid JSON after template rendering: {exc}")

    return errors, warnings, data


def main() -> int:
    parser = argparse.ArgumentParser(description="Validate [PLUG]-ing Payload profiles.json.")
    parser.add_argument("--config", default=str(PROFILES_PATH), help="Path to profiles.json")
    parser.add_argument("--export", action="store_true", help="Write validated copy into output\\")
    args = parser.parse_args()

    cfg_path = Path(args.config)
    errors, warnings, data = validate(cfg_path)

    print(f"Validating: {cfg_path}")
    print(f"Payloads  : {PAYLOADS_DIR}")
    print("-" * 55)

    if warnings:
        print(f"Warnings ({len(warnings)}):")
        for w in warnings:
            print(f"  [WARN] {w}")

    if errors:
        print(f"Errors ({len(errors)}):")
        for e in errors:
            print(f"  [ERR]  {e}")
        return 1

    print(f"[OK] Schema valid ({len(data.get('profiles', []))} profile(s)).")

    if args.export and data is not None:
        OUTPUT_DIR.mkdir(parents=True, exist_ok=True)
        stamp = datetime.now().strftime("%Y%m%d_%H%M%S")
        out_file = OUTPUT_DIR / f"validated_profiles_{stamp}.json"
        out_file.write_text(json.dumps(data, indent=2, ensure_ascii=False), encoding="utf-8")
        print(f"[OK] Exported validated snapshot -> {out_file}")

    return 0


if __name__ == "__main__":
    sys.exit(main())
