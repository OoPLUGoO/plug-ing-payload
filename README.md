<div align="center">

<img src="docs/images/logo.png" alt="[PLUG]-ing - Payload Logo" width="210" style="border-radius: 28px;" />

# ⚡ [PLUG]-ing - Payload

### **One-Tap PS5 Automated Payload Launcher & Game Companion**
**MAKE BY PLUG**

![Platform](https://img.shields.io/badge/Platform-PlayStation%205-0070D1?style=for-the-badge&logo=playstation&logoColor=white)
![Size](https://img.shields.io/badge/ELF%20Size-528%20KB-ff2a85?style=for-the-badge)
![UI](https://img.shields.io/badge/Web%20UI-100%25%20Offline%20PWA-10b981?style=for-the-badge)
![Language](https://img.shields.io/badge/Language-Thai%20%2F%20English-8b5cf6?style=for-the-badge)
![License](https://img.shields.io/badge/License-MIT-f59e0b?style=for-the-badge)

[![Download Latest Release](https://img.shields.io/badge/%E2%AC%87%EF%B8%8F%20Download%20%5BPLUG%5D--ing%20-%20Payload.elf-v1.0.0-ff2a85?style=for-the-badge&logo=github)](https://github.com/OoPLUGoO/plug-ing-payload/releases/latest)

**[🇹🇭 ภาษาไทย](#-ภาษาไทย) • [🇺🇸 English](#-english) • [📸 ภาพตัวอย่าง](#-screenshots--ภาพตัวอย่าง) • [🚀 วิธีติดตั้ง](#-วิธีติดตั้งและใช้งาน-quick-start) • [🛠️ วิธีคอมไพล์](#-build-from-source)**

</div>

---

## 🇹🇭 ภาษาไทย

### ทำไมต้อง `[PLUG]-ing - Payload`?

เบื่อไหมกับเวลาจะเข้าเล่นเกมหนึ่งเกมบน PS5 (เช่น GTA VI + ม็อดภาษาไทย + Frame Gen + Mod Menu) แล้วต้องมานั่งกดส่งไฟล์ `.elf` ทีละตัว รอเปิดเกม จับเวลาเองอีก 45–60 วินาที แล้วค่อยส่งไฟล์หลังเข้าเกมซ้ำอีกที?

**`[PLUG]-ing - Payload`** คือ Native PS5 `.elf` Payload แบบ **Standalone** ที่รันค้างไว้บนตัวเครื่อง PS5 ได้เลยเหมือน `ShadowMountPlus` — **ไม่ต้องเปิดคอม ไม่ต้องต่อเน็ต** กดปุ่ม **"เล่น"** แค่ครั้งเดียวจากหน้า **สื่อ (Media)** บน PS5 หรือจากมือถือ ระบบจะจัดการทุกขั้นตอนให้อัตโนมัติตั้งแต่ต้นจนจบ!

### ✨ ฟีเจอร์เด่น (Key Features)

| ฟีเจอร์ | รายละเอียด |
| :--- | :--- |
| 🚀 **One-Tap 3-Step Automation** | กดเล่นทีเดียวจบ: **(1)** ส่งชุดไฟล์ก่อนเข้าเกม `1 → 2 → 3 ...` (สูงสุด 8 ไฟล์) → **(2)** สั่ง **ShadowMount+** เตรียมเกม + เปิดเกมบน PS5 อัตโนมัติ → **(3)** นับถอยหลังสดๆ แล้วส่งชุดไฟล์หลังเข้าเกม (สูงสุด 8 ไฟล์) เรียงตามลำดับ |
| 📺 **แอปทางลัดบนหน้าสื่อ PS5 (`PLUG01717`)** | ติดตั้งไอคอน `[PLUG]-ing - Payload` ลงในแท็บ **สื่อ (Media)** บนหน้าหลัก PS5 อัตโนมัติ กดเปิดใช้งานจากจอย DualSense บนทีวีได้เลยโดยไม่ต้องหยิบมือถือ |
| 🎮 **ดึงปกเกม HD จาก ShadowMount+** | ซิงก์รายชื่อเกม PS5/PS4 พร้อมหน้าปกคมชัดระดับ `512×512 HD` จาก `ShadowMountPlus` (`127.0.0.1:10101`) อัตโนมัติ พร้อมฟิลเตอร์ **มีโปรไฟล์ / ทั้งหมด / PS5 / PS4** และช่องค้นหา |
| ⏱️ **Floating Countdown & ควบคุมสด** | หน้าต่างนับถอยหลังแบบ Popup มุมล่างขวา ย่อ/ขยายได้ พร้อมปุ่ม **หยุด/นับต่อ**, **+10 วิ**, **ส่งเลย**, **ยกเลิก**, ปุ่ม **ส่งซ้ำ** แยกรายไฟล์ทุกบรรทัด และ Popup ใหญ่ **"กด O เพื่อไปที่เกม"** ตอนเปิดบนจอ PS5 |
| ⚡ **ส่งเดี่ยว (Quick Send) + ปักหมุดโฟลเดอร์** | เลือกปักหมุดโฟลเดอร์เก็บ `.elf` ที่ใช้บ่อยใต้ `/data/` กดสลับโฟลเดอร์แล้วจิ้มส่งไฟล์เดี่ยวเข้า `127.0.0.1:9021` ได้ในพริบตา |
| 🎨 **5 ธีมอนิเมชัน (Offline 100%)** | เปลี่ยนธีมได้ทันทีโดยไม่พึ่งอินเทอร์เน็ต: **Dark Black (OLED)** *(ค่าเริ่มต้น)*, **Spider-Man** *(ลายใยแมงมุม)*, **Wolverine** *(รอยกรงเล็บ Adamantium)*, **Dr. Doom** *(วงแหวนคาถา Arcane หมุนเรืองแสง)*, และ **Vice City Neon (GTA VI)** |
| 🌐 **สลับภาษา ไทย / อังกฤษ ได้ทันที** | แปลครบทุกหน้าจอ ปุ่ม สถานะ และข้อความแจ้งเตือน |
| 📂 **โปรไฟล์ JSON แชร์ให้เพื่อนได้** | เก็บโปรไฟล์เกมแยกเป็นไฟล์ JSON ใน `/data/plug_payloads/presets/` รองรับ **นำเข้า (Import)** และ **ส่งออก (Export)** แชร์ชุดม็อดให้กันได้ง่ายๆ |
| 🪶 **เบาเครื่องสุดๆ & รันค้างไว้ถาวร** | ไฟล์ `.elf` ขนาดเพียง **`528 KB`** (`.bss` แค่ `43 KB`, Stack ต่อ thread `128 KB`, `0 B` heap สำหรับคำขอ `GET`) รันค้างไว้ในเบื้องหลังตลอดเวลาเหมือน `ShadowMountPlus` ไม่ต้องยิง `.elf` ซ้ำทุกครั้ง |

---

## 📸 Screenshots / ภาพตัวอย่าง

<div align="center">

| 📺 แอปบนหน้าสื่อ PS5 (PS5 Media Tab) | 🖥️ ใช้งานบนทีวี PS5 (Built-in WebView) |
| :---: | :---: |
| <img src="docs/images/ps5-media-tab.jpg" alt="PS5 Media Tab Shortcut" width="430" /> | <img src="docs/images/ps5-tv-ui.jpg" alt="PS5 TV UI with Floating Countdown" width="430" /> |

**📱 ใช้งานบนมือถือ iPhone / Android (PWA — Vice City Neon Theme)**

<img src="docs/images/mobile-ui-vicecity.jpg" alt="Mobile PWA Vice City Neon UI" width="320" />

</div>

---

## 🏗️ สถาปัตยกรรมระบบ (Architecture)

```mermaid
flowchart LR
    TV["📺 PS5 Media Tab<br/>(PLUG01717 • 127.0.0.1:1717)"] --> HTTP["⚡ [PLUG]-ing - Payload.elf<br/>Embedded HTTP + Offline UI<br/>(0.0.0.0:1717 • 528 KB)"]
    Phone["📱 Phone / PC PWA<br/>(http://PS5_IP:1717)"] --> HTTP
    HTTP -->|"1. Pre & 3. Post .elf<br/>Raw TCP"| ELFLDR["🔧 elfldr<br/>(127.0.0.1:9021)"]
    HTTP -->|"HD Covers + Pre-Mount"| SMP["🗂️ ShadowMountPlus<br/>(127.0.0.1:10101)"]
    HTTP -->|"2. Native Auto-Launch"| PS5["🎮 PS5 Game<br/>(sceLncUtilLaunchApp)"]
    HTTP <-->|"JSON Presets & Logs"| DATA["💾 /data/plug_payloads/"]
```

---

## 🚀 วิธีติดตั้งและใช้งาน (Quick Start)

### 1. ติดตั้งบนเครื่อง PS5
1. ดาวน์โหลดไฟล์ **`[PLUG]-ing - Payload.elf`** จากหน้า **[Releases (ดาวน์โหลดที่นี่)](https://github.com/OoPLUGoO/plug-ing-payload/releases/latest)**
2. ก๊อปไฟล์ไปไว้ในโฟลเดอร์ payload บน PS5 ของคุณ (เช่น `/data/OnionHEN/payloads/` หรือ `/data/payloads/`)
3. รัน `[PLUG]-ing - Payload.elf` ผ่าน **Payload Manager** (ทำแค่ครั้งเดียวหลังเปิดเครื่อง — แอปจะทำงานค้างไว้เบื้องหลังเหมือน `ShadowMountPlus`)
4. เมื่อมีแจ้งเตือน `[PLUG]-ing - Payload Ready!` ขึ้นที่มุมจอ:
   - **ใช้งานบนจอ PS5**: ไปที่แท็บ **สื่อ (Media)** แล้วเปิดไอคอน **`[PLUG]-ing - Payload`** ได้เลย
   - **ใช้งานบนมือถือ / คอมพิวเตอร์**: เปิดเบราว์เซอร์แล้วเข้า `http://<PS5_IP>:1717` (เช่น `http://192.168.1.167:1717`)
   - **เพิ่มลงหน้าจอโฮม (iPhone / Android)**: กดปุ่มแชร์ → **Add to Home Screen (เพิ่มไปยังหน้าจอโฮม)** เพื่อใช้งานเต็มจอแบบแอปแท้

### 2. การตั้งค่าโปรไฟล์เกม (3 ขั้นตอนง่ายๆ)
1. กดปุ่ม **✏️ (แก้ไข)** หรือ **••• → ผูกชุดไฟล์ให้เกมนี้** ที่หน้าปกเกม
2. ตั้งค่าเรียงตามลำดับจริง:
   - **1. ไฟล์ก่อนเข้าเกม**: กด `📂` เลือกไฟล์ `.elf` จาก `/data/` และตั้งเวลาหน่วง (`ms`) — กด `+ เพิ่มแถว` ได้สูงสุด 8 ไฟล์
   - **2. เปิดเกมบน PS5 & หน่วงเวลา**: ติ๊กเปิดเกมอัตโนมัติ / ให้ ShadowMount+ เตรียมเกมก่อน และตั้ง **⏱ หน่วงหลังเปิดเกม (วิ)** (เช่น `50–60` วินาที สำหรับ GTA VI)
   - **3. ไฟล์หลังเข้าเกม**: กด `📂` เลือกไฟล์ที่จะส่งหลังเกมเข้าหน้าเล่นแล้ว — กด `+ เพิ่มแถว` ได้สูงสุด 8 ไฟล์
3. กด **💾 บันทึกโปรไฟล์** แล้วกด **▶ เล่น** ได้เลย!

> [!TIP]
> **คำแนะนำสำหรับ GTA VI + Frame Gen + Leonida Mod Menu**
> - หากต้องการสลับตัวเพิ่มเฟรม (Frame Gen / FPS payload) ตัวใหม่ แนะนำให้รีสตาร์ทเครื่อง PS5 ก่อนทุกครั้ง
> - สำหรับ **Leonida Mod Menu** แนะนำตั้งเวลาหน่วงหลังเข้าเกมประมาณ `55–60` วินาที เพื่อให้เกมโหลดเข้าสู่ช่วงบังคับตัวละครใน Story Mode ก่อนส่งไฟล์หลังเข้าเกม

---

## 🇺🇸 English

### What is `[PLUG]-ing - Payload`?

**`[PLUG]-ing - Payload`** is an ultra-lightweight (**528 KB**), standalone native **PS5 `.elf` payload** with a built-in **100% offline Web UI / PWA** and an automatic **PS5 Media Tab shortcut (`PLUG01717`)**.

It automates your entire modded-game launch workflow with **one tap** directly from your PS5 TV screen or phone — no PC required:

1. **Pre-Launch Sequence (`1 → 2 → 3 ...`, up to 8 `.elf` files)** sent sequentially to loopback `elfldr` (`127.0.0.1:9021`) with configurable per-file delays.
2. **Automatic Native PS5 Launch + ShadowMountPlus Pre-Mount** (`sceLncUtilLaunchApp` + `127.0.0.1:10101`), plus a large TV-readable **"Press O to Go to the Game"** prompt when launched from the PS5 WebView.
3. **Live Countdown + Multi Post-Launch Payloads (up to 8 `.elf` files)** with **Pause/Resume**, **+10s**, **Send Now**, **Cancel**, per-file **Resend**, and **Retry Post-Launch**.

### Highlights
- **Persistent Background Daemon** — stays running in the background like `ShadowMountPlus` (`528 KB` ELF, `43 KB` `.bss`, `128 KB` thread stacks, zero heap allocation on `GET` requests).
- **PS5 Media Tab Integration (`PLUG01717`)** — registers itself under the PS5 Media tab with a custom neon icon.
- **ShadowMountPlus HD Cover Proxy** — automatically syncs your installed PS5/PS4 library with full `512×512` HD covers.
- **5 Built-in Offline Animated Themes** — `Dark Black (OLED)`, `Spider-Man`, `Wolverine`, `Dr. Doom`, and `Vice City Neon (GTA VI)`.
- **Bilingual Thai / English UI** + **Quick Send with Folder Bookmarks** + **Import/Export JSON Game Presets** (`/data/plug_payloads/presets/`).

---

## 🛠️ Build from Source

### Prerequisites
- [ps5-payload-dev/sdk](https://github.com/ps5-payload-dev/sdk) (`PS5_PAYLOAD_SDK`)
- LLVM / Clang (`clang`, `ld.lld`) + Python 3.10+

### Windows
```powershell
# Place ps5-payload-sdk at ps5-payload/.sdk/ps5-payload-sdk
python ps5-payload/tools/build_elf.py
# Output: output/[PLUG]-ing - Payload.elf
```

### Linux / macOS / WSL
```bash
export PS5_PAYLOAD_SDK=/opt/ps5-payload-sdk
cd ps5-payload
make
```

---

## 📁 Project Structure

```text
.
├── ps5-payload/                # Native PS5 C11 standalone payload source
│   ├── src/                    # HTTP server, sequence runner, presets, launcher, Media installer
│   ├── web/index.html          # Self-contained offline UI (5 themes, TH/EN, PWA)
│   ├── assets/icon0.png        # 512x512 PS5 Media Tab & App icon
│   ├── tools/                  # Asset packer & cross-compile build script
│   └── Makefile                # Linux/macOS/WSL build file
├── static/                     # PWA manifest, Service Worker & mobile icons
├── docs/images/                # Showcase screenshots & logo
├── app.py / start.bat          # Optional PC companion web server
├── LICENSE                     # MIT License
└── README.md
```

---

## ❤️ Credits & Disclaimer

- Created by **PLUG** (`MAKE BY PLUG`) 🇹🇭
- Built with [ps5-payload-dev/sdk](https://github.com/ps5-payload-dev/sdk)
- Integrates with [ShadowMountPlus](https://github.com/drakmor/ShadowMountPlus) for game library sync, HD cover art, and pre-mounting.
- **Disclaimer**: This project is intended strictly for educational, research, and homebrew automation purposes on user-owned PlayStation 5 consoles. No copyrighted game files, firmware binaries, or third-party `.elf` payloads are included in this repository.
