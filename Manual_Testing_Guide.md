# Smart Parcel Drop-Box — Complete Manual Testing Guide

> **How to use this guide:** Follow these tests in order to verify **every single feature** of your Smart Parcel Drop-Box yourself — from the Wokwi ESP32-S3 circuit, to the Digital COD QR payment page, to the Homeowner Web App, to the 50-box Apartment Fleet Dashboard.  
> Every test tells you **exact inputs** and **exactly what you should expect to see** (on the TFT screen, RGB ring, LEDs, Serial Monitor, and Web Browser).

---

## Quick Reference Cheat Sheet (Keep Handy While Testing)

| Item | Default Value |
| :--- | :--- |
| **Box ID & Complex** | `BOX-14` (`colombo-heights` — Kasun Perera, Apt 4B) |
| **Homeowner Secret PIN** | `258036` (press `#` after typing; `*` clears; `A` tares scale; `D` disarms/resets) |
| **Seeded Order #1 (Prepaid)** | Barcode: `DEX-LK-884102` · Weight Window: `150 g – 400 g` · Courier OTP: `441102` |
| **Seeded Order #2 (Digital COD)** | Barcode: `DEX-LK-884199` · Weight Window: `900 g – 1350 g` · COD: `12,500 LKR` · Courier OTP: `441199` |
| **Homeowner Web App** | `http://localhost:8000/` |
| **Fleet Admin Dashboard** | `http://localhost:8000/admin` |
| **Swagger API Docs** | `http://localhost:8000/docs` |
| **Wokwi Serial Shortcuts** | `WIFI OFF`, `WIFI ON`, `OVERRIDE`, `REOPEN`, `PAID`, `UNLOCK`, `DISARM`, `r` (reset default orders), `s` (print storage/queue status) |

---

## Test 0 — 10-Second Automated Sanity Check (Before Opening Anything)

Before testing manually, confirm the backend tests and firmware build are healthy.

1. Open a PowerShell terminal in the project root folder and run:
   ```powershell
   cd backend
   .\.venv\Scripts\pytest.exe -v tests/test_ep05.py tests/test_ep06.py tests/test_ep08.py tests/test_ep09.py
   ```
2. **What to Expect:**
   - **`19 passed`** in ~2 seconds with **0 failures**.

---

## Setup — Start Your Two Live Windows (Keep Both Open)

### Window 1: Cloud Backend + Web Apps
In PowerShell:
```powershell
cd backend
.\.venv\Scripts\uvicorn.exe app.main:app --host 0.0.0.0 --port 8000
```
- **What to Expect:** Terminal prints `Uvicorn running on http://0.0.0.0:8000`.
- Open **`http://localhost:8000/`** in your browser → you should see the **Smart Drop-Box Homeowner Portal** (`Kasun Perera · Apt 4B · BOX-14`) with the 2 seeded orders (`DEX-LK-884102` and `DEX-LK-884199`).

### Window 2: Wokwi ESP32-S3 Simulator (Inside VS Code / Antigravity)
1. Open **`firmware/diagram.json`** in VS Code / Antigravity and click **Start Simulation** (Green Play button).
2. **What to Expect on Boot:**
   - **Buzzer:** Plays a 3-note startup chime.
   - **RGB Status Ring:** Glows steady **Blue** (Ready / `IDLE`).
   - **Color TFT Screen (`240×320`):** Shows `SMART DROP-BOX #14`, `SCAN PARCEL OR ENTER PIN`, live weight (`0 g`), compartment fill (`0%`), and queue/network status (`NET:OK` or `Q:0`).
   - **Serial Monitor:** Prints:
     - `TaskCore1_FSM started on Core 1`
     - `TaskCore0_Net started on Core 0`
     - `[NET/Core0] Wi-Fi CONNECTED!`
     - Lists Kasun's 2 default orders (`DEX-LK-884102`, `DEX-LK-884199`).

> **Tip before starting:** Make sure the **Slide Switch** (Hatch Reed Switch) is slid to the **Closed** side (`LOW`) and the **HX711 Load Cell** slider is at **`0.00 kg`**.

---

## Test 1 — Standard Prepaid Delivery (Happy Path)

Tests barcode validation, solenoid lock, hatch reed switch, 15-sample $\Delta W$ metrology, camera flash, and cloud logging.

1. In Wokwi **Serial Monitor**, type:
   ```text
   DEX-LK-884102
   ```
   and press **Enter**.
2. **What to Expect:**
   - Screen switches to **Session Build** (`1 order queued`, 4-second countdown — or press **`#`** on the keypad to skip waiting).
   - After 4 seconds (or `#`), the **Green LED (Solenoid Lock)** turns **ON**, RGB Ring pulses **Cyan/Blue**, and screen says **`HATCH UNLOCKED - DROP PARCEL`**.
3. Click the **Slide Switch** to **Open** the front hatch.
4. Click the **HX711 Load Cell** and drag the weight slider to **`0.28 kg` (`280 g`)** — right inside the `150–400 g` window.
5. Click the **Slide Switch** again to **Close** the hatch.
6. **What to Expect:**
   - Screen shows **`VERIFYING WEIGHT...`** (~700 ms settle + 15-sample trimmed mean).
   - Weight passes (`+280 g` inside `[150, 400] g`)!
   - **White LED (Camera Flash)** flashes briefly (~80 ms) to capture the Proof-of-Delivery photo.
   - **RGB Ring** flashes **Green**, buzzer plays a happy confirmation tone, and screen returns to `IDLE` showing **`280 g`**.
   - **Browser (`http://localhost:8000/`):** Within ~2 seconds, `BOX-14` updates to **`OCCUPIED` (`280 g`)**, `DEX-LK-884102` changes to **`CONSUMED`**, and a **`BATCH_DELIVERY`** card appears in the **Live Delivery & PoD Feed** with a **`📷 View PoD Photo`** button!

---

## Test 2 — Digital COD Delivery + Scannable QR Payment + Replay Protection

Tests the core **no-physical-cash Digital COD** flow, `HMAC-SHA256` QR rendering, real browser/phone payout, and screenshot replay blocking.

1. *(Optional)* Press **`A`** on the keypad or reset the HX711 slider back to `0.00 kg` (or leave `280 g` inside — $\Delta W$ handles multi-parcel stacking automatically!).
2. In Wokwi **Serial Monitor**, type:
   ```text
   DEX-LK-884199
   ```
   and press **Enter** (then press `#` or wait 4 seconds for the hatch to unlock).
3. **Open** the Slide Switch, increase the HX711 slider by **`+1.15 kg`** (e.g., from `0.00 kg` → `1.15 kg`, or `0.28 kg` → `1.43 kg` — inside `900–1350 g`), and **Close** the Slide Switch.
4. **What to Expect on Wokwi:**
   - White Flash LED pulses (PoD photo captured).
   - **RGB Ring** turns bright **Green**.
   - **TFT Screen** renders a **crisp black-and-white scannable QR Code** inside a white quiet-zone card, with header **`DELIVERY VERIFIED - COD QR`**, footer **`COD: 12500 LKR`**, and a live 60-second countdown (`# Done (59s)`).
   - **Serial Monitor** prints the exact signed URL:
     ```text
     http://pay.smartbox.lk/pay/claim?b=BOX-14&o=DEX-LK-884199&a=12500&w=1150&t=...&n=...&s=...
     ```
5. **Test Real Courier Payment Settlement:**
   - Copy that URL from Serial Monitor, replace **`pay.smartbox.lk`** with **`localhost:8000`** (or your PC's Wi-Fi IP from `http://localhost:8000/api/pay/lan-info` to open it on your smartphone!), and open it in a browser tab.
   - **What to Expect:** A mobile-styled **Verified COD Payment Claim** card loads showing `BOX-14`, `DEX-LK-884199`, `+1150 g`, **`12,500.00 LKR`**, and a green **`HMAC-SHA256 Hardware Seal OK`** badge.
   - Click **`Claim Instant Payout`**.
   - **What to Expect:** Instant green receipt appears with a **`LQR-...`** settlement reference!
   - Check the **Homeowner Portal (`http://localhost:8000/`)**: The **Digital COD Receipts (LankaQR)** section now displays the `12,500 LKR` receipt, and `DEX-LK-884199` shows **`SETTLED_TO_COURIER`**.
6. **Test Anti-Fraud Replay & Tamper Protection:**
   - **Replay Test:** Refresh the `/pay/claim?...` tab → you must see **`Already Settled (Replay Protected)`** (cannot double-claim!).
   - **Tamper Test:** In the URL bar, change `a=12500` to `a=99999` and press Enter → backend immediately rejects it with **HTTP 403 Invalid Cryptographic Signature**!
7. Press **`#`** on the Wokwi keypad (or wait for timeout / `PAID` command) to return the TFT screen to `IDLE`.

---

## Test 3 — Weight Mismatch Fraud Hold + Homeowner Web Override

Tests what happens when a courier drops a brick/wrong-weight parcel — QR is **blocked** until the homeowner approves it remotely!

1. In Wokwi Serial Monitor, type **`r`** and press Enter to restore Kasun's 2 default orders cleanly, and set HX711 back to **`0.00 kg`**.
2. Scan the COD order again: type **`DEX-LK-884199`** (expected `900–1350 g`) and wait for hatch unlock.
3. **Open** the Slide Switch, drag the HX711 slider to **`2.50 kg` (`2500 g`)** *(way too heavy!)*, and **Close** the Slide Switch.
4. **What to Expect:**
   - **Wokwi:** **RGB Ring** flashes **Red**, warning buzzer sounds, and TFT Screen shows **`WEIGHT MISMATCH HOLD`** (`Exp: 900-1350g`, `Got: +2500g`, **`COD QR BLOCKED`**).
   - **Homeowner Portal (`http://localhost:8000/`):** A **flashing red `WEIGHT MISMATCH HOLD — Action Required` banner** automatically pops up at the top of the page!
5. Click **`✓ Approve & Show COD QR on Box`** in the red banner (or if running without Mosquitto MQTT, type **`OVERRIDE`** in Wokwi Serial Monitor to simulate the downlink arriving).
6. **What to Expect:**
   - Wokwi immediately switches from Red `MISMATCH_HOLD` to **Green `COD_QR_DISPLAY`** and renders the scannable `12,500 LKR` Payment QR!

---

## Test 4 — Homeowner PIN Unlock, Parcel Collection & 5-Try Lockout

Tests the **User-Known 6-digit PIN** (which replaced the ditched RFID scanner), salted `SHA-256` verification, and brute-force lockout.

### 4A. Valid PIN Collection
1. Make sure Wokwi is in **`IDLE`** with a parcel weight on the scale (e.g., `1.15 kg`).
2. On the Wokwi **4×4 Keypad**, press: **`2` `5` `8` `0` `3` `6` `#`**.
3. **What to Expect:**
   - Screen masks digits as `******` while typing.
   - Upon `#`: **Green LED (Solenoid Lock)** turns **ON**, RGB Ring turns **Green**, screen says **`WELCOME HOMEOWNER - COLLECT PARCELS`**.
4. **Open** the Slide Switch, drag the HX711 slider back down to **`0.00 kg`** (taking your parcels out), and **Close** the Slide Switch.
5. **What to Expect:**
   - Buzzer confirms, screen returns to **`IDLE (0 g)`**, and the Homeowner Web App updates `BOX-14` back to **`AVAILABLE`**.

### 4B. 5-Try Brute-Force Lockout
1. On the Wokwi keypad, enter a **wrong PIN** (e.g., **`1` `1` `1` `1` `1` `1` `#`**) **5 times in a row**.
2. **What to Expect:**
   - Tries 1–4: Short error beep + brief Red flash (`WRONG PIN`).
   - Try 5: **Red LED (100 dB Siren)** turns **ON**, RGB Ring flashes **Red**, screen enters **`TAMPER_ALERT / PIN LOCKOUT (60s)`**.
   - Press **`D`** on the keypad (or wait 60 seconds) to disarm and return to `IDLE`.

---

## Test 5 — Tamper Shock Alarm (`MPU6050`)

Tests physical pry/hammer attack detection.

1. While Wokwi is in **`IDLE`**, click the **MPU6050** sensor module in the diagram.
2. Drag any acceleration slider (**Accel X / Y / Z**) above **`3.0 g`** (threshold is `2.2 g`).
3. **What to Expect:**
   - **Red LED (Tamper Siren)** turns **ON**, buzzer sounds alarm, RGB Ring flashes **Red**, and TFT Screen displays **`TAMPER ALARM — MPU6050 Shock`**.
   - **Homeowner Portal (`http://localhost:8000/`):** Shows the amber **`TAMPER ALARM DETECTED`** banner and logs a red **`TAMPER_ALERT`** event in the feed.
4. Set the MPU6050 slider back to normal (`0g` / `1g`) and press **`D`** on the keypad to disarm.

---

## Test 6 — Offline Wi-Fi Outage & Store-and-Forward Auto-Flush

Proves your drop-box still verifies parcels and issues offline-signed COD QRs during a domestic power/Wi-Fi cut, then syncs everything automatically when Wi-Fi returns.

1. In Wokwi Serial Monitor, type **`r`** (reset orders) and then type:
   ```text
   WIFI OFF
   ```
2. **What to Expect:** Serial prints `[NET/Core0] Simulated Wi-Fi OUTAGE enabled` and TFT footer shows **`OFFLINE`**.
3. Complete a full delivery (`DEX-LK-884102`, drop `0.25 kg`, close hatch).
4. **What to Expect:**
   - Delivery **still succeeds 100% offline**!
   - TFT footer increments the offline queue counter (**`Q:1`**) — safely saved in `LittleFS` (`/queue.jsonl`).
5. Now type:
   ```text
   WIFI ON
   ```
6. **What to Expect:**
   - Core 0 reconnects to `Wokwi-GUEST`, uploads the buffered PoD JPEG via `/api/media/presign`, flushes the queued event to the backend (`[NET/Core0] Flushed event`), and the queue counter drops back to **`Q:0`**!

---

## Test 7 — Homeowner Web App: Add New Daraz Order & Rotate PIN

Tests creating a new order with presets and rotating your 6-digit PIN from the browser.

1. Open **`http://localhost:8000/`**.
2. In the **Add Daraz Order** card:
   - Tracking ID: `DEX-LK-991001`
   - Item Label: `Sony Headphones`
   - Preset: **Small Electronics (150–400g)**
   - Click **`Gen`** next to Courier One-Time PIN (generates a random 6-digit OTP)
   - Toggle **Pre-Authorize Digital COD (LankaQR Escrow)** ON → enter **`8500`** LKR
   - Click **`+ Save & Sync Order to BOX-14`**
3. **What to Expect:**
   - Green toast confirms order saved, and `DEX-LK-991001` appears immediately in **Expected & Recent Orders** with `ESCROW_HELD` badge and its Courier OTP.
4. In the **Box Access & PIN Security** card:
   - Enter a new 6-digit PIN (e.g., `654321`) in both fields and click **`🔐 Rotate User-Known PIN on BOX-14`**.
   - **What to Expect:** Toast confirms **`Salted SHA-256 PIN hash pushed to BOX-14!`** (plaintext PIN is never stored or echoed back).

---

## Test 8 — 51-Box Apartment Fleet Admin Dashboard & 50-Node Simulator

Tests CO3060's distributed systems & horizontal scalability requirement!

1. Open **`http://localhost:8000/admin`** in your browser (or click **`🏢 Fleet Admin`** in the top bar of the Homeowner Portal).
2. Open a **second PowerShell terminal** in the project root and run:
   ```powershell
   backend\.venv\Scripts\python.exe simulator\fleet_sim.py --boxes 50
   ```
3. **What to Expect:**
   - Terminal prints `[FleetSim] Provisioned 50 virtual boxes in 'colombo-heights'` and logs throughput every 2.5 seconds (`50/50 telemetry, X events ... msg/s`).
   - Browser **`/admin`** lights up with **51 color-coded apartment drop-box tiles** (`BOX-01` through `BOX-51`, with your live Wokwi **`BOX-14`** badged **`WOKWI`**!).
   - Watch KPIs update live: **Fleet Online (`50+ / 51`)**, **Occupied / Available**, **Active Fraud / Tamper**, **Low Battery UPS (`<11.4V`)**, and **Total Deliveries**.
   - Click the filter pills (**`Occupied`**, **`Mismatch`**, **`Tamper`**, **`Low Battery`**) or search **`Apt 4B`**, and click any tile to jump straight into that unit's Resident Portal!
4. Press **`Ctrl+C`** in the simulator terminal when finished.

---

## Test 9 — Physical Hardware Bring-Up Checklist (When Components Arrive)

When you have your physical **`ESP32-S3-WROOM-1 CAM (N16R8)`** and components on your workbench:

1. Verify both firmware targets compile cleanly:
   ```powershell
   cd firmware
   C:\Users\Sandun\.platformio\penv\Scripts\pio.exe run -e esp32s3_wokwi
   C:\Users\Sandun\.platformio\penv\Scripts\pio.exe run -e esp32s3_hardware
   ```
2. Flash and pass the **5 isolated benchtop tests** in order (full details in [`hardware/README.md`](hardware/README.md)):
   - `hardware/01_ov2640_dvp_psram_test/` → Confirms 8 MB Octal PSRAM + `<80 ms` SVGA JPEG + flash MOSFET.
   - `hardware/02_shared_i2c_scanner/` → Confirms `0x20` (`PCF8574`), `0x29` (`VL53L0X`), `0x68` (`MPU6050`), and `0x30` (`OV2640`) on `GPIO 1/2`.
   - `hardware/03_st7789_qr_scan_test/` → Confirms crisp `ST7789` IPS QR scans on a real phone in `<1 s`.
   - `hardware/04_gm65_uart1_test/` → Confirms `GM65` reads real Daraz shipping barcodes on `GPIO 43/44`.
   - `hardware/05_hx711_cal_and_50cycle_ups_stress/` → Computes your exact `SCALE_COUNTS_PER_GRAM` and proves **50 solenoid + flash cycles** with zero brownout resets when unplugging AC mains on the `3S 18650` UPS.
3. Paste your real `SCALE_COUNTS_PER_GRAM` into `firmware/src/hal_scale.cpp`, update your Wi-Fi SSID/password & PC LAN IP in `firmware/src/net_manager.cpp`, and flash the production firmware:
   ```powershell
   cd firmware
   C:\Users\Sandun\.platformio\penv\Scripts\pio.exe run -e esp32s3_hardware -t upload
   ```

---

## Quick Troubleshooting

| Issue | Fix |
| :--- | :--- |
| **Wokwi says `NET:OFFLINE` or events don't reach browser** | Make sure `uvicorn` is running on `--host 0.0.0.0 --port 8000` (not `127.0.0.1`), and check Windows Firewall allows port `8000`. |
| **Wokwi keypad or barcode doesn't respond** | Click inside the Wokwi simulation pane (or Serial Monitor input box) first to give it focus; press `D` on the keypad if stuck in an alarm state. |
| **Old test orders are already `CONSUMED`** | Type **`r`** in Wokwi Serial Monitor to instantly restore Kasun's 2 default orders (`DEX-LK-884102` and `DEX-LK-884199`). |
| **Want a completely fresh backend database** | Stop `uvicorn`, delete `backend/smartbox.db`, and start `uvicorn` again — it auto-recreates and seeds `BOX-14` cleanly! |
| **Phone can't open `/pay/claim` QR link** | Ensure your phone and PC are on the same Wi-Fi, visit `http://localhost:8000/api/pay/lan-info` to get your PC's `192.168.x.x:8000` IP, and use that instead of `pay.smartbox.lk`. |
