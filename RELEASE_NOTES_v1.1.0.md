# ⚡ [PLUG]-ing - Payload v1.1.0

**MAKE BY PLUG** — Major UI Overhaul + Lite JB Auto-Boot Manager + Live Kernel Process & RAM Monitor + Safe PS5 Rest Mode & Wake Auto-Restore (`~595 KB` standalone PS5 `.elf`)

---

## 🇺🇸 English — What's New in v1.1.0

### ✨ 1. Spotlight Hero + Floating Bottom Glass Dock UI
- **Clean, decluttered console & mobile dashboard:** Featured **Spotlight Hero** card at the top with a blurred HD backdrop pulled from `ShadowMountPlus` and a one-tap **`▶ Play Now`** button.
- **Floating 6-tab Glass Dock:** `🎮 Games` • `⚡ Send .elf` • `🚀 Auto` • `📊 Procs` • `🌙 Rest` • `⚙️ System` (Logs & Settings are neatly tucked into collapsible Show/Hide accordion panels).
- Includes all **5 built-in 100% offline animated themes** (`Dark Black OLED`, `Spider-Man`, `Wolverine`, `Dr. Doom`, `Vice City Neon`) and full **Thai / English** language switching.

### 🚀 2. Lite JB Auto-Boot Manager & One-Click Self-Updater
- Queue up to **16 `.elf` payloads** to run automatically in order after **Lite JB** (per-item ON/OFF toggles, reorder, custom `ms` delays, automatic skip for already-running payloads — including versioned filenames like `kstuff-ng_v1.05.elf` and `ShadowMountPlus_1.7beta12.elf`).
- **Safe `/data/ps5_autoloader/autoload.txt` manager** with live file preview, `elfldr-ps5.elf` detection, and 3 clear modes: **Replace Payload Manager Only**, **Run Alongside Existing**, and **↩️ Revert Back to Payload Manager / Original** (auto-backs up to `autoload.txt.bak`).
- Added a one-tap **`📦 Launch Payload Manager`** button (`/data/ps5_autoloader/pldmgr.elf`) whenever you need it.
- **One-Click Self-Updater:** Pick a new `.elf` directly from `/data/` on the PS5 TV browser (no `CE-116960-3` file-picker crash!) or upload straight from your PC/phone browser with **Auto-Update + instant reload**!

### 📊 3. Live Kernel Process & RAM Monitor
- Reads the live PS5 kernel process table (`sysctl KERN_PROC_PROC`) to display real `RSS` & `VSZ` RAM usage, thread count, and uptime, with safe per-process termination (`SIGTERM → SIGKILL`).
- **System Guard:** Automatically hides and protects critical PS5 OS processes (`Sce*`, `AgcCompositor`, `*.self`, kernel threads) and hides internal helper children (`ps5u-*`) — with a **"Show All Processes"** toggle when you want to inspect everything.

### 🌙 4. Safe PS5 Rest Mode Prep + Wake Auto-Restore
- Safely closes crash-prone background add-ons (`ShadowMount+`, `ps5upload`, `nanoDNS`, `tailscale`, etc.) while keeping essential payloads (`kstuff`, `pldmgr`, `elfldr`, and `[PLUG]-ing`) alive.
- Optional **`⚡ Enter Rest Mode Immediately`** toggle (`sceSystemStateMgrEnterStandby(0)`).
- **Rest Mode Survival & Wake Auto-Restore:** Automatically re-binds port `:1717` on wake, locates closed add-on `.elf` files (including nested `/data/pldmgr/payloads/{local,repo}/`), and waits 15 seconds after confirmed wake before gently re-launching them.

### ⭐ 5. Recursive Pinned Folder Bookmarks
- Pin a folder like `/data/pldmgr/payloads` once to browse all nested `local/` and `repo/` `.elf` binaries in one tap across **Quick Send**, **Auto-Boot**, and the **Game Profile Editor**.

---

## 🇹🇭 ภาษาไทย — มีอะไรใหม่ใน v1.1.0

### ✨ 1. ยกเครื่อง UI ใหม่ (Spotlight Hero + แถบ Dock ลอยด้านล่าง)
- **หน้าหลักโล่งสะอาดตา:** การ์ดเกมเด่น (Spotlight Hero) ด้านบนพร้อมปก HD เบลอจาก `ShadowMountPlus` และปุ่ม **`▶ เล่นทันที`**
- **แถบ Glass Dock ลอยด้านล่าง 6 เมนู:** `🎮 เกม` • `⚡ ส่ง .elf` • `🚀 Auto` • `📊 โปรเซส` • `🌙 โหมดพัก` • `⚙️ ระบบ` (รวมบันทึกสดและตั้งค่าไว้ในการ์ด **พับซ่อน/แสดง** ไม่รกหน้าหลัก)
- ครบทั้ง **5 ธีมอนิเมชัน (Offline 100%)** และสลับภาษา **ไทย / อังกฤษ**

### 🚀 2. ระบบ Auto-Boot หลัง Lite JB & อัปเดตตัวแอปในคลิกเดียว
- ตั้งคิวรัน `.elf` อัตโนมัติหลังเปิด Lite JB ได้สูงสุด **16 ไฟล์** (เปิด/ปิดรายตัว, สลับลำดับ, ตั้งหน่วงเวลา `ms`, ข้ามตัวที่ทำงานอยู่แล้วอัตโนมัติ รองรับชื่อไฟล์ที่มีเลขเวอร์ชัน)
- จัดการ `/data/ps5_autoloader/autoload.txt` ปลอดภัยครบ 3 แบบ: **แทนที่เฉพาะ Payload Manager**, **ผูกคู่กับตัวเดิม**, และ **↩️ ย้อนกลับไป Payload Manager / ค่าเดิม** (แสดงเนื้อหาไฟล์จริง + เช็กสถานะ `elfldr-ps5.elf`)
- เพิ่มปุ่ม **`📦 เปิด Payload Manager`** (`/data/ps5_autoloader/pldmgr.elf`) เรียกใช้งานได้ทุกเมื่อ
- **อัปเดตตัว `.elf` ในคลิกเดียว:** เลือกไฟล์ `.elf` จาก `/data/` บนจอ PS5 (ไม่เด้ง `CE-116960-3`) หรืออัปโหลดตรงจากคอม/มือถือ พร้อมโหมด **Auto-Update + รีสตาร์ทเวอร์ชันใหม่ทันที**

### 📊 3. ตัวดูโปรเซส & แรมจริง (Kernel Process & RAM Monitor)
- อ่านตารางโปรเซสจริงจากเคอร์เนล PS5 แสดงแรมจริง `RSS`, `VSZ`, เธรด, เวลาทำงาน และกดปิดเฉพาะตัว (`SIGTERM → SIGKILL`)
- **โหมดป้องกันระบบ:** ซ่อนและล็อกโปรเซสระบบ PS5 (`Sce*`, `AgcCompositor`, `*.self`, kernel threads) และซ่อนโปรเซสลูก `ps5u-*` พร้อมติ๊ก **แสดงโปรเซสทั้งหมด** ได้เมื่อต้องการดู

### 🌙 4. โหมดพักเครื่อง PS5 (Rest Mode) + เปิดตัวเสริมกลับอัตโนมัติ
- ปิดตัวเสริมที่เสี่ยงค้าง (`ShadowMount+`, `ps5upload`, `nanoDNS`, `tailscale` ฯลฯ) โดย **คง `kstuff`, `pldmgr`, `elfldr` และ `[PLUG]-ing` ไว้**
- ตัวเลือก **`⚡ เข้า Rest Mode ทันทีหลังปิดตัวเสริม`** (`sceSystemStateMgrEnterStandby(0)`)
- **รอดข้าม Rest Mode & เปิดกลับอัตโนมัติ:** รีไบน์พอร์ต `:1717` อัตโนมัติเมื่อตื่น, ค้นหาไฟล์ `.elf` รวมถึงใน `/data/pldmgr/payloads/{local,repo}/`, และรอ 15 วิหลังตื่นจริงก่อนทยอยเปิดกลับให้พร้อมใช้

### ⭐ 5. ปักหมุดโฟลเดอร์สแกนลึก (Recursive Bookmarks)
- ปักหมุดโฟลเดอร์เช่น `/data/pldmgr/payloads` ครั้งเดียว สแกนดึงไฟล์ `.elf` ลึกทุกชั้น (`local/`, `repo/`) ใช้ร่วมกันได้ทุกหน้า (**ส่ง .elf**, **Auto-Boot**, และ **แก้ไขโปรไฟล์เกม**)

---

## 📦 Installation / วิธีติดตั้งและอัปเดต
- **Exact Filename for Lite JB (`[PLUG]-ing - Payload.elf`):** Download **`plug-ing-payload-v1.1.0.zip`** and extract it to get the exact **`[PLUG]-ing - Payload.elf`** filename (GitHub strips `[ ]` and spaces from raw `.elf` uploads, so the `.zip` preserves the exact name!).
- **Direct `.elf` (No Unzip Needed):** Download **`plug-ing-payload.elf`** directly — if you link Lite JB from the **🚀 Auto** tab, it automatically copies/normalizes it to `/data/ps5_autoloader/[PLUG]-ing - Payload.elf` for you!
- **Upgrading / อัปเดตจากเวอร์ชันก่อน:** Open `http://<PS5_IP>:1717` on your PC or phone → **🚀 Auto** → **⚙️ Link Lite JB** → **📤 Upload from PC / Phone** → pick the `.elf` with **Auto-Update** checked!
