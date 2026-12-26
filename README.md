<div align="center">

<img src="docs/images/logo.png" alt="[PLUG]-ing - Payload Logo" width="210" style="border-radius: 28px;" />

# ⚡ [PLUG]-ing - Payload

### **One-Tap PS5 Automated Payload Launcher, Auto-Boot Manager & Rest Mode Companion**
**MAKE BY PLUG**

![Platform](https://img.shields.io/badge/Platform-PS5%20(up%20to%20FW%2014.42)-0070D1?style=for-the-badge&logo=playstation&logoColor=white)
![Size](https://img.shields.io/badge/ELF%20Size-595%20KB-ff2a85?style=for-the-badge)
![UI](https://img.shields.io/badge/Web%20UI-100%25%20Offline%20PWA-10b981?style=for-the-badge)
![Language](https://img.shields.io/badge/Language-Thai%20%2F%20English-8b5cf6?style=for-the-badge)
![License](https://img.shields.io/badge/License-MIT-f59e0b?style=for-the-badge)

[![Download Latest Release](https://img.shields.io/badge/%E2%AC%87%EF%B8%8F%20Download%20%5BPLUG%5D--ing%20-%20Payload.elf-v1.1.1-ff2a85?style=for-the-badge&logo=github)](https://github.com/OoPLUGoO/plug-ing-payload/releases/latest)

**[🇹🇭 ภาษาไทย](#-ภาษาไทย) • [🇺🇸 English](#-english) • [📸 ภาพตัวอย่าง](#-screenshots--ภาพตัวอย่าง) • [🚀 วิธีติดตั้ง](#-วิธีติดตั้งและใช้งาน-quick-start) • [🛠️ วิธีคอมไพล์](#-build-from-source)**

</div>

---

## 🇹🇭 ภาษาไทย

### ทำไมต้อง `[PLUG]-ing - Payload`?

เบื่อไหมกับเวลาเปิดเครื่อง PS5 หรือจะเข้าเล่นเกมหนึ่งเกม (เช่น GTA VI + ม็อดภาษาไทย + Frame Gen + Mod Menu) แล้วต้องมานั่งกดส่งไฟล์ `.elf` ทีละตัว รอเปิดเกม จับเวลาเองอีก 45–60 วินาที หรือก่อนเข้า Rest Mode ต้องไล่ปิดตัวเสริมทีละตัวเพื่อไม่ให้เครื่องค้าง?

**`[PLUG]-ing - Payload`** คือ Native PS5 `.elf` Payload แบบ **Standalone** ที่รันค้างไว้บนตัวเครื่อง PS5 ได้เลยเหมือน `ShadowMountPlus` — **ไม่ต้องเปิดคอม ไม่ต้องต่อเน็ต** ครบจบในแอปเดียวทั้ง **คลังเกมกดเล่นทีเดียวจบ**, **ระบบ Auto-Boot หลัง Lite JB**, **ตัวจัดการโปรเซส & แรมสด**, และ **โหมดพักเครื่อง Rest Mode อัตโนมัติ**!

### 🆕 มีอะไรใหม่ใน v1.1.1?
- 🔥 **รองรับ PS5 FW 14.23 / 14.40 / 14.42 (ElNino / BreadJS):** อัปเดต `ps5-payload-sdk` CRT ล่าสุด (`dfcd88c`) พร้อมเคอร์เนลออฟเซ็ต FW `14.23`, `14.40`, `14.42` และแพตช์แก้บั๊ก `rtld` + `kernel_proc_copyin/copyout`
- ✨ **ยกเครื่อง UI โฉมใหม่ (Spotlight Hero + Floating Bottom Glass Dock):** หน้าหลักโล่งสะอาดตา โชว์การ์ดเกมเด่นขนาดใหญ่ด้านบนพร้อมปกเบลอจาก ShadowMount+ และแถบเมนู Glass Dock ลอยด้านล่าง 6 ปุ่ม (**`🎮 เกม`** • **`⚡ ส่ง .elf`** • **`🚀 Auto`** • **`📊 โปรเซส`** • **`🌙 โหมดพัก`** • **`⚙️ ระบบ`** แบบพับซ่อน/แสดง)
- 🚀 **ระบบ Auto-Boot หลัง Lite JB (Payload Manager):**
  - จัดคิว `.elf` ที่จะรันอัตโนมัติหลังเจลเบรค (สูงสุด 16 ไฟล์, เปิด/ปิดรายตัว, สลับลำดับ, ตั้งหน่วงเวลา `ms`, ข้ามตัวที่ทำงานอยู่แล้วอัตโนมัติ)
  - รองรับการผูกกับ `/data/ps5_autoloader/autoload.txt` แบบปลอดภัย (แทนที่เฉพาะ Payload Manager, ผูกคู่กับตัวเดิม, ตรวจจับ `elfldr-ps5.elf`, และปุ่ม **↩️ ย้อนกลับไป Payload Manager** ได้ใน 1 คลิก)
  - ปุ่ม **`📦 เปิด Payload Manager`** ฉุกเฉิน และปุ่ม **อัปเดตตัว `.elf` เองได้ทันที** ทั้งจากการเลือกไฟล์ใน `/data/` บนจอ PS5 หรืออัปโหลดตรงจากคอม/มือถือ (Auto-Update + รีสตาร์ทตัวใหม่ใน 3 วิ!)
- 📊 **ตัวดูโปรเซส & แรมจริง (Kernel Process & RAM Monitor):**
  - ดึงข้อมูลโปรเซสจริงจากเคอร์เนล PS5 แสดงค่าแรมจริง (`RSS`), `VSZ`, จำนวนเธรด, เวลาทำงาน พร้อมปุ่ม **⛔ ปิดเฉพาะตัว** (`SIGTERM → SIGKILL`)
  - **โหมดป้องกันระบบ:** ซ่อนและล็อกโปรเซสระบบ PS5 (`Sce*`, `AgcCompositor`, `*.self`, kernel threads) และซ่อนโปรเซสลูก `ps5u-*` กันกดปิดพลาด พร้อมตัวเลือกติ๊กดู **แสดงโปรเซสทั้งหมด**
- 🌙 **โหมดพักเครื่อง PS5 (Rest Mode) + เปิดตัวเสริมกลับอัตโนมัติ:**
  - ปิดตัวเสริมที่เสี่ยงค้าง (`ShadowMount+`, `ps5upload`, `nanoDNS`, `tailscale` ฯลฯ) โดย **คง `kstuff`, `pldmgr`, `elfldr` และ `[PLUG]-ing` ไว้**
  - ตัวเลือก **`⚡ เข้า Rest Mode ทันทีหลังปิดตัวเสริม`** (`sceSystemStateMgrEnterStandby(0)`)
  - ตัวเลือก **`🔄 เปิดตัวเสริมที่ปิดไว้กลับอัตโนมัติ`** (ค้นหาไฟล์ `.elf` อัตโนมัติรวมถึงใน `/data/pldmgr/payloads/repo/` และ `local/`, รีไบน์พอร์ต `:1717` อัตโนมัติหลังตื่น และรอ 15 วินาทีให้เครื่องนิ่งก่อนทยอยเปิดกลับ)
- ⭐ **ปักหมุดโฟลเดอร์สแกนลึก (Recursive Bookmarks):** แตะโฟลเดอร์ที่ปักหมุดเช่น `/data/pldmgr/payloads` แล้วดึงไฟล์ `.elf` จากทุกโฟลเดอร์ย่อย (`local/`, `repo/`) ขึ้นมาให้เลือกในคลิกเดียว ใช้ได้ทั้งหน้า **ส่ง .elf**, **Auto-Boot**, และ **แก้ไขโปรไฟล์เกม**

### ✨ ฟีเจอร์หลักทั้งหมด (Key Features)

| ฟีเจอร์ | รายละเอียด |
| :--- | :--- |
| 🚀 **One-Tap 3-Step Game Automation** | กดเล่นทีเดียวจบ: **(1)** ส่งชุดไฟล์ก่อนเข้าเกม (สูงสุด 8 ไฟล์) → **(2)** สั่ง **ShadowMount+** เตรียมเกม + เปิดเกมบน PS5 อัตโนมัติ → **(3)** นับถอยหลังสดๆ แล้วส่งชุดไฟล์หลังเข้าเกม (สูงสุด 8 ไฟล์) |
| 🤖 **Lite JB Auto-Boot & Self-Updater** | รันชุด Payload อัตโนมัติหลังเจลเบรค + ปุ่มเปิด Payload Manager + อัปเดต `.elf` ผ่านเว็บหรือจาก `/data/` ในเครื่องได้ในคลิกเดียว |
| 📊 **Kernel Process & RAM Monitor** | ดูรายชื่อ `.elf` ที่กำลังรันและแรมจริง `RSS` แบบเรียลไทม์ พร้อมกดปิดเฉพาะตัวและโหมดป้องกันโปรเซสระบบ PS5 |
| 🌙 **Safe Rest Mode + Auto-Restore** | ปิดตัวเสริมเสี่ยงค้าง + สั่ง PS5 เข้า Rest Mode ทันที + รีไบน์เซิร์ฟเวอร์อัตโนมัติและเปิดตัวเสริมกลับเมื่อตื่นจาก Rest Mode |
| 📺 **แอปทางลัดบนหน้าสื่อ PS5 (`PLUG01717`)** | ติดตั้งไอคอน `[PLUG]-ing - Payload` ลงในแท็บ **สื่อ (Media)** บนหน้าหลัก PS5 อัตโนมัติ กดเปิดจากจอย DualSense บนทีวีได้เลย |
| 🎮 **Spotlight Hero & ปกเกม HD** | ซิงก์รายชื่อเกม PS5/PS4 พร้อมหน้าปกคมชัด `512×512 HD` จาก `ShadowMountPlus` (`127.0.0.1:10101`) และการ์ดเกมเด่นด้านบน |
| ⏱️ **Floating Countdown & ควบคุมสด** | Popup นับถอยหลังมุมล่างขวา ย่อ/ขยายได้ พร้อมปุ่ม **หยุด/นับต่อ**, **+10 วิ**, **ส่งเลย**, **ยกเลิก**, **ส่งซ้ำ** แยกรายไฟล์ และ Popup ใหญ่ **"กด O เพื่อไปที่เกม"** |
| 🎨 **5 ธีมอนิเมชัน (Offline 100%)** | **Dark Black (OLED)** *(ค่าเริ่มต้น)*, **Spider-Man**, **Wolverine**, **Dr. Doom**, และ **Vice City Neon (GTA VI)** + สลับภาษา **ไทย / อังกฤษ** ทันที |
| 🪶 **เบาเครื่อง & รันค้างไว้ถาวร** | ไฟล์ `.elf` ขนาดเพียง **`~595 KB`** (ใช้แรมจริง ~`5 MB` RSS, `0 B` heap สำหรับ `GET`) รันค้างไว้ในเบื้องหลังและรอดข้าม Rest Mode ได้ |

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
    TV["📺 PS5 Media Tab<br/>(PLUG01717 • 127.0.0.1:1717)"] --> HTTP["⚡ [PLUG]-ing - Payload.elf<br/>Embedded HTTP + Offline UI<br/>(0.0.0.0:1717 • ~595 KB)"]
    Phone["📱 Phone / PC PWA<br/>(http://PS5_IP:1717)"] --> HTTP
    HTTP -->|"Pre / Post / Auto-Boot .elf<br/>Raw TCP"| ELFLDR["🔧 elfldr<br/>(127.0.0.1:9021)"]
    HTTP -->|"HD Covers + Pre-Mount"| SMP["🗂️ ShadowMountPlus<br/>(127.0.0.1:10101)"]
    HTTP -->|"Native Auto-Launch &<br/>Rest Mode Standby"| PS5["🎮 PS5 OS<br/>(sceLncUtil / SystemStateMgr)"]
    HTTP <-->|"Kernel Procs & RAM"| KERN["🧠 sysctl KERN_PROC"]
    HTTP <-->|"Presets, Auto-Boot & Logs"| DATA["💾 /data/plug_payloads/"]
```

---

## 🚀 วิธีติดตั้งและใช้งาน (Quick Start)

### 1. ติดตั้งบนเครื่อง PS5
1. ดาวน์โหลดไฟล์ **`[PLUG]-ing - Payload.elf`** จากหน้า **[Releases (ดาวน์โหลดที่นี่)](https://github.com/OoPLUGoO/plug-ing-payload/releases/latest)**
2. ก๊อปไฟล์ไปไว้ในโฟลเดอร์ payload บน PS5 ของคุณ (เช่น `/data/ps5_autoloader/`, `/data/OnionHEN/payloads/` หรือ `/data/payloads/`)
3. รัน `[PLUG]-ing - Payload.elf` ผ่าน **Payload Manager** หรือส่งเข้าพอร์ต `9021` (ทำแค่ครั้งเดียวหลังเปิดเครื่อง — หรือผูกกับ **Lite JB Auto-Boot** ในแท็บ **🚀 Auto**)
4. เมื่อมีแจ้งเตือน `[PLUG]-ing - Payload Ready!` ขึ้นที่มุมจอ:
   - **ใช้งานบนจอ PS5**: ไปที่แท็บ **สื่อ (Media)** แล้วเปิดไอคอน **`[PLUG]-ing - Payload`** ได้เลย
   - **ใช้งานบนมือถือ / คอมพิวเตอร์**: เปิดเบราว์เซอร์แล้วเข้า `http://<PS5_IP>:1717`
   - **เพิ่มลงหน้าจอโฮม (iPhone / Android)**: กดปุ่มแชร์ → **Add to Home Screen (เพิ่มไปยังหน้าจอโฮม)**

### 2. การตั้งค่าโปรไฟล์เกม (3 ขั้นตอนง่ายๆ)
1. กดปุ่ม **✏️ (แก้ไข)** หรือ **••• → ผูกชุดไฟล์ให้เกมนี้** ที่หน้าปกเกม
2. ตั้งค่าเรียงตามลำดับจริง:
   - **1. ไฟล์ก่อนเข้าเกม**: กด `📂` เลือกไฟล์ `.elf` จาก `/data/` และตั้งเวลาหน่วง (`ms`) — กด `+ เพิ่มแถว` ได้สูงสุด 8 ไฟล์
   - **2. เปิดเกมบน PS5 & หน่วงเวลา**: ติ๊กเปิดเกมอัตโนมัติ / ให้ ShadowMount+ เตรียมเกมก่อน และตั้ง **⏱ หน่วงหลังเปิดเกม (วิ)** (เช่น `50–60` วินาที สำหรับ GTA VI)
   - **3. ไฟล์หลังเข้าเกม**: กด `📂` เลือกไฟล์ที่จะส่งหลังเกมเข้าหน้าเล่นแล้ว — กด `+ เพิ่มแถว` ได้สูงสุด 8 ไฟล์
3. กด **💾 บันทึกโปรไฟล์** แล้วกด **▶ เล่น** ได้เลย!

### 3. การตั้งค่า Auto-Boot หลัง Lite JB & การอัปเดตเวอร์ชันใหม่
- ไปที่แท็บ **🚀 Auto** → กด **`⚙️ ผูกกับ Lite JB`** → เลือกไฟล์ `.elf` จาก `/data/` หรือกด **`📤 อัปโหลดจากคอม / มือถือ`** เพื่อวางไฟล์ลง `/data/ps5_autoloader/`
- กด **`💾 แทนที่เฉพาะ Payload Manager`** (หรือ **`➕ ผูกคู่กับตัวเดิม`**) และสามารถกด **`↩️ ย้อนกลับไปผูก Payload Manager / ค่าเดิม`** ได้ทุกเมื่อ
- หากต้องการเปิดพอร์ต `9021` สำหรับคอมผ่าน LAN ด้วย แนะนำเพิ่ม `elfldr-ps5.elf` ไว้ลำดับท้ายสุดในชุด **🚀 Auto** ครับ

> [!TIP]
> **คำแนะนำเพิ่มเติม**
> - **Rest Mode:** แนะนำให้ปิดเกมที่เปิดค้างอยู่ก่อนเข้า Rest Mode ทุกครั้งเพื่อลดโอกาส `kstuff` ค้าง — เมื่อตื่นจาก Rest Mode ระบบจะรอ 15 วิให้เครื่องนิ่งก่อนเปิดตัวเสริมกลับอัตโนมัติ
> - **GTA VI + Frame Gen + Leonida Mod Menu:** แนะนำรีสตาร์ท PS5 ก่อนสลับ Frame Gen ตัวอื่น และตั้งหน่วงหลังเข้าเกม ~`55–60` วินาที

---

## 🇺🇸 English

### What is `[PLUG]-ing - Payload`?

**`[PLUG]-ing - Payload`** is an ultra-lightweight (**~595 KB**), standalone native **PS5 `.elf` payload** with a built-in **100% offline Web UI / PWA** and an automatic **PS5 Media Tab shortcut (`PLUG01717`)**.

It combines **one-tap modded game automation**, **Lite JB Auto-Boot management**, a **live kernel Process & RAM monitor**, and **Rest Mode add-on cleanup + auto-restore** into one sleek console/mobile dashboard — no PC required!

### 🆕 New in v1.1.1
- **Full PS5 FW 14.23 / 14.40 / 14.42 Support (ElNino / BreadJS)**: Rebuilt with the latest `ps5-payload-dev/sdk` CRT (`dfcd88c`) adding kernel offsets for FW `14.23`, `14.40`, and `14.42`, plus upstream `rtld` and `kernel_proc_copyin/copyout` fixes.
- **Redesigned Spotlight + Floating Bottom Glass Dock UI**: Clean featured game hero card with blurred ShadowMount+ HD backdrop, 6-tab floating dock (`Games`, `Send .elf`, `Auto`, `Procs`, `Rest`, `System`), and collapsible accordion panels for Logs & Settings.
- **Lite JB Auto-Boot Manager (`🚀 Auto`)**: Up to 16 ordered payloads with per-item toggles & delays, automatic skip for already-running payloads, optional PS5 WebView auto-open, one-tap **Launch Payload Manager**, safe `autoload.txt` linking/reversion, and **one-click Self-Update** (via PC/phone upload or on-PS5 `/data` picker).
- **Live Kernel Process & RAM Monitor (`📊 Procs`)**: Reads real PS5 `kinfo_proc` RSS/VSZ memory usage via `sysctl`, safely hides & protects PS5 OS processes and `ps5u-*` helper children, and lets you cleanly terminate individual `.elf` payloads.
- **Safe PS5 Rest Mode Prep + Wake Auto-Restore (`🌙 Rest`)**: Closes crash-prone add-ons (`ShadowMount+`, `ps5upload`, `nanoDNS`, etc.) while keeping `kstuff`, `pldmgr`, `elfldr`, and `[PLUG]-ing` alive; optionally invokes native `sceSystemStateMgrEnterStandby(0)`; self-heals port `:1717` on wake and automatically re-launches closed add-ons (scanning `/data/pldmgr/payloads/{local,repo}` recursively) after a 15-second settle delay.
- **Recursive Pinned Bookmarks**: Pin `/data/pldmgr/payloads` once to browse all nested `local/` and `repo/` `.elf` binaries in one tap across Quick Send, Auto-Boot, and Profile Editor.

### Core Features
- **One-Tap 3-Step Game Automation**: Up to 8 Pre-Launch `.elf` payloads → ShadowMount+ Pre-Mount & native `sceLncUtilLaunchApp` + big TV **"Press O to Go to the Game"** prompt → Live Countdown + up to 8 Post-Launch `.elf` payloads.
- **PS5 Media Tab Integration (`PLUG01717`)** + **ShadowMountPlus 512×512 HD Cover Proxy**.
- **5 Built-in Offline Animated Themes**: `Dark Black (OLED)`, `Spider-Man`, `Wolverine`, `Dr. Doom`, and `Vice City Neon (GTA VI)` + full **Thai / English** UI.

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
│   ├── src/                    # HTTP server, autoload, proc_manager, sequence, presets, launcher, Media installer
│   ├── web/index.html          # Self-contained offline UI (Spotlight + Dock, 5 themes, TH/EN, PWA)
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
