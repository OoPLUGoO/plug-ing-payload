# `[PLUG]-ing - Payload.elf` — Standalone On-PS5 `[PLUG]-ing - Payload`

Runs **100% directly on your PS5** (no PC or PS5Upload Desktop required!).

## Features
- **Embedded HTTP Server (`0.0.0.0:1717`)**: Serves the dark neon Vice City PWA straight from the PS5 — open `http://<PS5_IP>:1717` on your iPhone/Android and Add to Home Screen.
- **Direct On-PS5 Auto-Launch (FW 13.60)**:
  - Optional **ShadowMountPlus** pre-mount via `POST http://127.0.0.1:10101/api/v1/games/mount`
  - Native PS5 launch via `sceLncUtilLaunchApp` -> `sceSystemServiceLaunchApp` (dynamic linking via `ps5-payload-dev/sdk`, with automatic fallback to the manual launch prompt if an error occurs).
- **Loopback ELF Sender (`127.0.0.1:9021`)**: Streams pre-launch payloads `1 -> 2 -> 3` and post-launch `#4` directly from `/data/...` to PS5 `elfldr` in 64 KB chunks.
- **`/data` Folder Scanner**: Browse `/data/plug_payloads/` or any folder under `/data/` (plus recursive Deep Scan) right from your phone.
- **Shareable JSON Presets**: Stored per-game under `/data/plug_payloads/presets/*.json` with one-tap Export/Import.

## Deploying to Your PS5 (`192.168.1.167`)
1. Copy your `.elf` files to `/data/plug_payloads/` on your PS5 (or anywhere under `/data/` and pick them with **📂 Browse /data**):
   - `/data/plug_payloads/kstuff.elf`
   - `/data/plug_payloads/ShadowMountPlus.elf`
   - `/data/plug_payloads/GTA6 [MOD THAI][PLUG].elf`
   - `/data/plug_payloads/ps5-vicefx.elf`
2. Send `output\[PLUG]-ing - Payload.elf` to your PS5 (`192.168.1.167:9021`):
   ```bat
   python "..\tools\send_elf.py" "..\output\[PLUG]-ing - Payload.elf" --host 192.168.1.167 --port 9021
   ```
3. Watch for the PS5 toast notification showing **`Open http://192.168.1.167:1717 on your phone`**, then open that URL in Safari (iPhone) or Chrome (Android).

## Rebuilding on Windows
Double-click `build.bat` (or run `python tools\build_elf.py`). It repacks the PWA UI into `src\web_assets.h`, cross-compiles all C files with LLVM `clang` + `ld.lld` + `ps5-payload-dev/sdk`, and writes the binary to both `ps5-payload\[PLUG]-ing - Payload.elf` and `output\[PLUG]-ing - Payload.elf`.
