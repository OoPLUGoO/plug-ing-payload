# ⚡ [PLUG]-ing - Payload v1.1.1

**MAKE BY PLUG** — Added **PS5 FW 14.23 / 14.40 / 14.42** Support (ElNino / BreadJS) + Latest SDK CRT Stability Fixes (`~595 KB` standalone PS5 `.elf`)

---

## 🇺🇸 English — What's New in v1.1.1
- 🔥 **PS5 Firmware 14.23 / 14.40 / 14.42 Support:** Rebuilt with the latest upstream `ps5-payload-dev/sdk` CRT (`dfcd88c`), enabling full compatibility with **ElNino / BreadJS** on **FW 14.00 – 14.42** (including kernel authid elevation, native game launching, Media tab shortcut, live kernel Process/RAM monitor, and Rest Mode control).
- 🛡️ **Upstream SDK Fixes:** Includes upstream `crt/rtld.c` dangling-list fix and `kernel_proc_copyin/copyout` buffer-overflow fixes.
- ✨ **All v1.1.0 Features Included:** Spotlight Hero + 6-Tab Floating Glass Dock UI, Lite JB Auto-Boot Manager + One-Click Self-Updater, Live Kernel Process & RAM Monitor, Safe PS5 Rest Mode + Wake Auto-Restore, Recursive Pinned Bookmarks, 5 Offline Animated Themes, and Thai/English UI.

---

## 🇹🇭 ภาษาไทย — มีอะไรใหม่ใน v1.1.1
- 🔥 **รองรับ PS5 FW 14.23 / 14.40 / 14.42 (ElNino / BreadJS):** อัปเดตคอมไพล์ด้วย `ps5-payload-dev/sdk` CRT ล่าสุด (`dfcd88c`) รองรับครบทุกฟีเจอร์บน **FW 14.00 – 14.42** (เปิดเกมอัตโนมัติ, แอปหน้าสื่อ `PLUG01717`, ตัวดูโปรเซส & แรมสด, และโหมดพักเครื่อง Rest Mode)
- 🛡️ **รวมแพตช์ความเสถียรจาก SDK ล่าสุด:** แก้ไข `crt/rtld.c` และ `kernel_proc_copyin/copyout`
- ✨ **ฟีเจอร์ครบจาก v1.1.0:** UI โฉมใหม่ Spotlight + Floating Bottom Glass Dock 6 เมนู, ระบบ Auto-Boot + อัปเดต `.elf` ในคลิกเดียว, ตัวดูโปรเซส/แรมสด, Rest Mode + เปิดตัวเสริมกลับอัตโนมัติ, ปักหมุดสแกนลึก, 5 ธีม Offline และ ไทย/อังกฤษ

---

## 📦 Installation / วิธีติดตั้งและอัปเดต
- **Fresh Install / ติดตั้งใหม่:** Download **`plug-ing-payload-v1.1.1.zip`** below and extract it to get **`[PLUG]-ing - Payload.elf`** (exact filename ready for `/data/ps5_autoloader/`), copy to your PS5 payloads folder, and run it once.
- **Upgrading / อัปเดตจากเวอร์ชันก่อน:** Extract `[PLUG]-ing - Payload.elf` from the ZIP, then open `http://<PS5_IP>:1717` on your PC or phone → **🚀 Auto** → **⚙️ Link Lite JB** → **📤 Upload from PC / Phone** → pick `[PLUG]-ing - Payload.elf` with **Auto-Update** checked!
