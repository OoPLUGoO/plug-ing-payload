# ⚡ [PLUG]-ing - Payload v1.1.0

**MAKE BY PLUG** — Major UI Overhaul + Lite JB Auto-Boot Manager + Kernel Process/RAM Monitor + Safe PS5 Rest Mode & Wake Auto-Restore (`~595 KB` standalone PS5 `.elf`)

## 🆕 What's New in v1.1.0 (ไทย / English)

### ✨ 1. Spotlight Hero + Floating Bottom Glass Dock UI
- **โฉมใหม่โล่งสะอาดตา:** การ์ดเกมเด่น (Spotlight Hero) ด้านบนพร้อมปก HD เบลอจาก ShadowMount+ และปุ่ม **`▶ เล่นทันที`**
- **แถบ Dock ลอยด้านล่าง 6 เมนู:** `🎮 เกม` • `⚡ ส่ง .elf` • `🚀 Auto` • `📊 โปรเซส` • `🌙 โหมดพัก` • `⚙️ ระบบ` (รวมบันทึกสดและตั้งค่าไว้ในระบบ **พับซ่อน/แสดง Accordion** ไม่รกหน้าหลัก)
- ครบทั้ง **5 ธีมอนิเมชัน (Offline 100%)** และสลับภาษา **ไทย / อังกฤษ**

### 🚀 2. Lite JB Auto-Boot Manager & One-Click Self-Updater
- ตั้งคิวรัน `.elf` อัตโนมัติหลังเปิด Lite JB ได้สูงสุด **16 ไฟล์** (เปิด/ปิดรายตัว, สลับลำดับ, ตั้งหน่วงเวลา `ms`, ข้ามตัวที่ทำงานอยู่แล้วอัตโนมัติ, รองรับชื่อไฟล์ที่มีเลขเวอร์ชัน เช่น `kstuff-ng_v1.05.elf`, `ShadowMountPlus_1.7beta12.elf`)
- จัดการ `/data/ps5_autoloader/autoload.txt` ได้ปลอดภัยครบ 3 แบบ: **แทนที่เฉพาะ Payload Manager**, **ผูกคู่กับตัวเดิม**, และ **↩️ ย้อนกลับไป Payload Manager / ค่าเดิม** (พร้อมแสดงเนื้อหาไฟล์จริงและเช็กสถานะ `elfldr-ps5.elf`)
- เพิ่มปุ่ม **`📦 เปิด Payload Manager`** (`/data/ps5_autoloader/pldmgr.elf`) สำหรับเรียกใช้ได้ทุกเมื่อ
- **อัปเดตตัวแอปได้ในคลิกเดียว:** เลือกไฟล์ `.elf` จาก `/data/` บนจอ PS5 (ไม่เด้ง `CE-116960-3`) หรืออัปโหลดตรงจากคอม/มือถือ พร้อมโหมด **Auto-Update + รีสตาร์ทเป็นเวอร์ชันใหม่ทันที**

### 📊 3. Live Kernel Process & RAM Monitor
- อ่านตารางโปรเซสจริงจากเคอร์เนล PS5 (`sysctl KERN_PROC_PROC`) แสดงแรมจริง `RSS`, `VSZ`, จำนวนเธรด, เวลาทำงาน และกดปิดเฉพาะตัว (`SIGTERM → SIGKILL`)
- **โหมดป้องกันระบบ:** ซ่อนและล็อกโปรเซสระบบ PS5 (`Sce*`, `AgcCompositor`, `*.self`, kernel threads) รวมถึงซ่อนโปรเซสลูก `ps5u-*` (`ps5u-inst-conn`) พร้อมติ๊ก **แสดงโปรเซสทั้งหมด** ได้เมื่อต้องการดู

### 🌙 4. Safe PS5 Rest Mode Prep + Wake Auto-Restore
- ปิดตัวเสริมที่เสี่ยงค้าง (`ShadowMount+`, `ps5upload`, `nanoDNS`, `tailscale` ฯลฯ) โดย **คง `kstuff`, `pldmgr`, `elfldr` และ `[PLUG]-ing` ไว้**
- ตัวเลือก **`⚡ เข้า Rest Mode ทันทีหลังปิดตัวเสริม`** (`sceSystemStateMgrEnterStandby(0)`)
- **รอดข้าม Rest Mode & เปิดกลับอัตโนมัติ:** รีไบน์พอร์ต `:1717` อัตโนมัติเมื่อตื่นจาก Rest Mode, สแกนหาไฟล์ `.elf` ของตัวที่ปิดไป (รวมถึงใน `/data/pldmgr/payloads/repo/` และ `local/`), และรอ 15 วิหลังตื่นจริงก่อนทยอยเปิดกลับให้พร้อมใช้งาน

### ⭐ 5. Recursive Pinned Folder Bookmarks
- ปักหมุดโฟลเดอร์อย่าง `/data/pldmgr/payloads` ครั้งเดียว สแกนดึงไฟล์ `.elf` ลึกทุกชั้น (`local/`, `repo/`) ใช้ร่วมกันได้ทุกหน้า (**ส่ง .elf**, **Auto-Boot**, และ **แก้ไขโปรไฟล์เกม**)

---

## 📦 Installation / Upgrade
- **Fresh Install:** Download **`[PLUG]-ing - Payload.elf`** below, copy to your PS5 payloads folder (e.g., `/data/ps5_autoloader/` or `/data/OnionHEN/payloads/`), and run it once.
- **Upgrading from v1.1.x:** Open `http://<PS5_IP>:1717` on your PC or phone → **🚀 Auto** → **⚙️ ผูกกับ Lite JB** → **📤 Upload from PC / Phone** → pick the new `.elf` with **Auto-Update** checked!
