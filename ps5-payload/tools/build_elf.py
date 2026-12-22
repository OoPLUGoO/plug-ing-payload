#!/usr/bin/env python3
"""Cross-compile [PLUG]-ing - Payload.elf on Windows using LLVM Clang + ps5-payload-dev/sdk."""

from __future__ import annotations

import shutil
import subprocess
import sys
from pathlib import Path

PS5_DIR = Path(__file__).resolve().parent.parent
APP_ROOT = PS5_DIR.parent
SRC_DIR = PS5_DIR / "src"
BUILD_DIR = PS5_DIR / "build"
SDK_DIR = PS5_DIR / ".sdk" / "ps5-payload-sdk"
OUT_ELF = PS5_DIR / "[PLUG]-ing - Payload.elf"
DIST_ELF = APP_ROOT / "output" / "[PLUG]-ing - Payload.elf"

SOURCES = [
    "main.c",
    "json_util.c",
    "logger.c",
    "config.c",
    "presets.c",
    "scanner.c",
    "elf_sender.c",
    "app_launcher.c",
    "media_shortcut.c",
    "proc_manager.c",
    "autoload.c",
    "sequence.c",
    "http_server.c",
]


def find_llvm_tool(name: str) -> Path:
    candidates = [
        Path(r"C:\Program Files\LLVM\bin") / f"{name}.exe",
        Path(r"C:\Program Files (x86)\LLVM\bin") / f"{name}.exe",
    ]
    found = shutil.which(name)
    if found:
        return Path(found)
    for c in candidates:
        if c.exists():
            return c
    raise FileNotFoundError(f"LLVM tool '{name}' not found. Install LLVM or add it to PATH.")


def main() -> int:
    if not SDK_DIR.exists():
        print(f"[ERROR] PS5 Payload SDK not found at {SDK_DIR}")
        return 1

    # 1. Pack embedded PWA web assets
    print("[1/3] Packing embedded PWA assets into src/web_assets.h...")
    r_pack = subprocess.run([sys.executable, str(PS5_DIR / "tools" / "pack_assets.py")])
    if r_pack.returncode != 0:
        return r_pack.returncode

    clang = find_llvm_tool("clang")
    lld = find_llvm_tool("ld.lld")
    BUILD_DIR.mkdir(parents=True, exist_ok=True)

    # 2. Compile each translation unit
    print(f"[2/3] Compiling {len(SOURCES)} C modules for x86_64-sie-ps5...")
    objs: list[str] = []
    for src_name in SOURCES:
        src_path = SRC_DIR / src_name
        obj_path = BUILD_DIR / (src_name[:-2] + ".o")
        cmd = [
            str(clang),
            "-target", "x86_64-sie-ps5",
            "-fvisibility-nodllstorageclass=default",
            "-isysroot", str(SDK_DIR),
            "-isystem", str(SDK_DIR / "target" / "include"),
            "-fno-stack-protector",
            "-fno-plt",
            "-femulated-tls",
            "-fPIC",
            "-std=c11",
            "-Os",
            "-ffunction-sections",
            "-fdata-sections",
            "-Wall",
            "-Wextra",
            "-Wno-unused-parameter",
            "-c", str(src_path),
            "-o", str(obj_path),
        ]
        res = subprocess.run(cmd, capture_output=True, text=True)
        if res.stderr:
            print(res.stderr, end="")
        if res.returncode != 0:
            print(f"[ERROR] Failed compiling {src_name}")
            return res.returncode
        objs.append(str(obj_path))

    # Assemble binary media assets (icon0.png + pic0.png) via .incbin
    asm_obj = BUILD_DIR / "media_assets.o"
    asm_cmd = [
        str(clang),
        "-target", "x86_64-sie-ps5",
        "-fPIC",
        "-c", "src/media_assets.S",
        "-o", str(asm_obj),
    ]
    res_asm = subprocess.run(asm_cmd, cwd=str(PS5_DIR), capture_output=True, text=True)
    if res_asm.stderr:
        print(res_asm.stderr, end="")
    if res_asm.returncode != 0:
        print("[ERROR] Failed assembling src/media_assets.S")
        return res_asm.returncode
    objs.append(str(asm_obj))

    # 3. Link PIE ELF with PS5 Payload SDK CRT + system libraries
    print("[3/3] Linking [PLUG]-ing - Payload.elf with ld.lld...")
    lib_dir = SDK_DIR / "target" / "lib"
    ld_cmd = [
        str(lld),
        "-m", "elf_x86_64",
        "-pie",
        "-T", str(SDK_DIR / "ldscripts" / "elf_x86_64.x"),
        "--eh-frame-hdr",
        "--gc-sections",
        "--strip-debug",
        "-z", "max-page-size=0x4000",
        "-mllvm", "-emulated-tls",
        "-L", str(lib_dir),
        str(lib_dir / "crt1.o"),
        str(lib_dir / "crti.o"),
        str(lib_dir / "crtbeginS.o"),
        *objs,
        "--no-as-needed",
        "-lSceIpmi",
        "-lSceAppInstUtil",
        "-lSceSystemService",
        "-lSceUserService",
        "-lkernel_web",
        "-lSceLibcInternal",
        "-lSceNet",
        "-lc",
        "-lpthread",
        str(lib_dir / "crtendS.o"),
        str(lib_dir / "crtn.o"),
        "--hash-style=gnu",
        "-o", str(OUT_ELF),
    ]
    res = subprocess.run(ld_cmd, capture_output=True, text=True)
    if res.stderr:
        print(res.stderr, end="")
    if res.returncode != 0:
        print("[ERROR] Linking failed!")
        return res.returncode

    DIST_ELF.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(OUT_ELF, DIST_ELF)

    data = OUT_ELF.read_bytes()
    magic = data[:4]
    e_type = int.from_bytes(data[16:18], "little")
    e_machine = int.from_bytes(data[18:20], "little")
    print("=" * 60)
    print(f"[OK] Built [PLUG]-ing - Payload.elf ({len(data):,} bytes)")
    print(f"     ELF header: magic={magic!r}, e_type={e_type} (ET_DYN), e_machine={e_machine} (x86_64)")
    print(f"     Output    : {OUT_ELF}")
    print(f"     Dist copy : {DIST_ELF}")
    print("=" * 60)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
