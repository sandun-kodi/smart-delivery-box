# Smart Parcel Drop-Box — Wokwi Developer Setup & Testing Guide

> **Living Team Document:** This guide explains how any team member can clone/open the project, run the **Wokwi ESP32-S3 simulation**, understand **what is real firmware vs. what is mocked hardware**, and verify each Execution Plan (**EP**) step by step.  
> *(Complete — covers **EP-01 through EP-10**, from Wokwi simulation to physical ESP32-S3-CAM hardware bring-up!)*

---

## 1. One-Time Developer Setup (VS Code / Antigravity + Wokwi)

Every teammate only needs to do this setup **once** on their machine:

### Step 1: Install the Wokwi Extension
1. Open **Antigravity** (or **VS Code**) and open the project root folder (`CO3060 - Computer System Design Project`).
2. Go to the **Extensions** sidebar (`Ctrl + Shift + X`), search for **`Wokwi Simulator`**, and click **Install**.
3. Press `Ctrl + Shift + P` (or `F1`), type **`Wokwi: Request a New License`**, and click **Approve** in your browser (free personal/academic license).

### Step 2: Install PlatformIO (Compiles C++ Code Into `firmware.bin`)
Wokwi inside the IDE does not compile C++ code on its own—it runs the compiled binary produced by **PlatformIO** (`firmware/.pio/build/esp32s3_wokwi/firmware.bin`).

- **Option A (Recommended — Install PlatformIO IDE Extension):**  
  Search Extensions (`Ctrl + Shift + X`) for **`PlatformIO IDE`** and install it, **or**
- **Option B (Lightweight Python CLI — Fast):**  
  Open a PowerShell terminal and run:
  ```powershell
  python -m venv "$env:USERPROFILE\.platformio\penv"
  & "$env:USERPROFILE\.platformio\penv\Scripts\python.exe" -m pip install -U pip platformio
  ```

### Step 3: Build the Firmware & Launch the Simulator
1. Anytime firmware code changes, compile it from a PowerShell terminal:
   ```powershell
   cd firmware
   & "$env:USERPROFILE\.platformio\penv\Scripts\pio.exe" run
   ```
   *(Note: The very first build downloads the ESP32-S3 compiler toolchain and libraries, which takes a few minutes. Every build after that takes ~3–5 seconds.)*
2. Open [`firmware/diagram.json`](firmware/diagram.json), press **`Ctrl + Shift + P`** (or **`F1`**), and run:
   ```text
   Wokwi: Start Simulator
   ```
   *(Or click the green **Play `▶`** button in the diagram tab.)*

---

## 2. EP-by-EP Implementation & Testing Log

### EP-01: Base Circuit, Front Screen UI & Actuator Outputs

#### A. What Is Implemented (Real Firmware & Real Pin Assignments)
- **Frozen `ESP32-S3` Pin Map (`firmware/include/pins.h`):** All GPIO numbers are locked to their final hardware pins (intentionally keeping camera pins `4–13, 15–18`, PSRAM pins `35–37`, and USB pins `19–20` free so no wires change later).
- **Front Portrait UI (`240×320` Hardware SPI):** Renders the top header bar, live `PARCEL HATCH: CLOSED / OPEN` badge, center instruction card (`BOX READY`, `DOOR OPEN`, `OPEN DOOR`, `SNAP PHOTO`, `TAMPER!`), and bottom live output pills (`LOCK`, `FLASH`, `SIREN`).
- **16-LED `WS2812B` RGB Status Ring (`GPIO 46`):** Real NeoPixel color driver (**Blue** = Ready, **Amber** = Door Open, **Green** = Unlocked, **Red** = Security Alarm).
- **Audio Feedback (`GPIO 45`):** 3-note startup chime and feedback beeps using `tone()`.
- **Live Door-Switch Edge Detection & Output Control:** Continuously monitors the hatch sensor (`GPIO 3`) and controls the Lock (`GPIO 40`), Camera Flash (`GPIO 41`), and Tamper Siren (`GPIO 42`) pins with auto-shutoff timers.

#### B. What Is Mocked in Wokwi (Because There Is No Physical Hardware Yet)
| Real Box Hardware | Wokwi Mock Used in `EP-01` | Why It Works Cleanly |
| :--- | :--- | :--- |
| **2.0" `ST7789` IPS Color Screen** | `wokwi-ili9341` (`240×320` SPI TFT) | Identical `240×320` resolution and SPI pins (`14, 21, 47, 48`); only 1 display driver line changes on real hardware. |
| **Magnetic Door Reed Switch** | `wokwi-slide-switch` (`PARCEL DOOR SWITCH`) | Sliding left pulls `GPIO 3` to `GND` (`LOW` = Door Shut); sliding right pulls `GPIO 3` to `3.3V` (`HIGH` = Door Open), identical to a real magnetic switch. |
| **12V Solenoid Lock + MOSFET** | **Green LED** (`LOCK` on `GPIO 40`) | Shows visibly whenever the `ESP32-S3` energizes the door-unlock pin (`HIGH`). |
| **Inside PoD Camera White Flash** | **White LED** (`FLASH` on `GPIO 41`) | Lights up whenever the `ESP32-S3` triggers the internal camera flash pin (`HIGH`). |
| **12V 100 dB Piezo Tamper Siren** | **Red LED** (`SIREN` on `GPIO 42`) + Buzzer | Lights up whenever the `ESP32-S3` triggers the physical security alarm pin (`HIGH`). |

#### C. What to Try Out (Step-by-Step `EP-01` Test Checklist)
Start the Wokwi simulator and verify these **5 checks**:

1. **Boot Self-Test:**
   - **Action:** Watch the simulator boot up.
   - **Expected:** 3-note startup chime plays, the 16-LED ring glows **Blue**, the screen shows **`BOX READY`** with a green **`PARCEL HATCH: CLOSED`** pill, and all three bottom pills read `LOCK:SHUT`, `FLASH:OFF`, `SIREN:OFF`.
2. **Open & Close the Virtual Parcel Door:**
   - **Action:** Click the **`PARCEL DOOR SWITCH`** (to the left of the ESP32-S3) to slide it open, then click it again to slide it shut.
   - **Expected:** When opened, a beep sounds, the LED ring turns **Amber**, and the screen switches to **`DOOR OPEN`** (*"Place parcel on bottom tray and slide door switch shut"*). Sliding it shut beeps and returns the screen and ring to **Blue (`BOX READY`)**.
3. **Test the Door Solenoid Unlock (`1`):**
   - **Action:** Click inside the **Wokwi Serial Monitor** at the bottom, type **`1`**, and press `Enter`.
   - **Expected:** The **Green `LOCK` LED** turns ON, the ring turns **Green**, the screen shows **`OPEN DOOR`**, and after **3 seconds** it automatically re-locks (`LOCK:SHUT`) and returns to Ready.
4. **Test the Inside Camera Flash (`2`):**
   - **Action:** Type **`2`** (+ `Enter`) in the Serial Monitor.
   - **Expected:** The **White `FLASH` LED** turns ON, the screen shows **`SNAP PHOTO`**, and after **1.5 seconds** it automatically turns OFF.
5. **Test the Tamper Alarm & Reset (`3` then `0`):**
   - **Action:** Type **`3`** (+ `Enter`) in the Serial Monitor, then type **`0`** (+ `Enter`).
   - **Expected:** On `3`, the **Red `SIREN` LED** turns ON, the ring turns solid **Red**, an alarm tone plays, and the screen warns **`TAMPER!`**. Typing `0` disarms the siren and resets the box to **`BOX READY`**.

---

### EP-02: Sensors & Input Hardware Abstraction Layer (`HX711`, `4×4` Keypad, `MPU6050`, Scanner, Bay Fill & Camera Stub)

#### A. What Is Implemented (Real Firmware Logic & HAL Modules)
- **Weighing Scale & Metrological Filter (`hal_scale.h/.cpp` on `GPIO 38/39`):** Direct 24-bit signed `HX711` ADC driver plus the **15-sample trimmed-mean filter** (sorts 15 readings, drops the lowest 3 and highest 3 outliers, averages the middle 9, and checks `spread <= 5.0 g` after a `700 ms` vibration-settling delay), tare/zeroing, and relative $\Delta W$ helper.
- **Non-Blocking `4×4` PIN Keypad Scanner (`hal_keypad.h/.cpp`):** Debounced matrix scanner with masked PIN buffering (`******`), `*` to clear, `#` to submit PIN / confirm batch, and diagnostic shortcut keys (`A` = Tare scale, `B` = Force 15-sample settled weight check, `C` = Capture PoD JPEG + Flash, `D` = Disarm alarm). Includes the real I2C `PCF8574 (0x20)` scanner branch under `#if !WOKWI_SIM`.
- **Barcode Scanner Parser (`hal_scanner.h/.cpp`):** Non-blocking line parser listening on `UART1` (`GPIO 43/44` for the real `GM65`) and USB `Serial` (for Wokwi barcode injection), distinguishing full tracking IDs (e.g., `DEX-LK-884199`) from 1-key debug commands (`0, 1, 2, 3, w, p`).
- **Tamper IMU & Bay Fill Sensor (`hal_sensors.h/.cpp`):** Configures `MPU6050 (0x68)` on the shared `I2C` bus (`GPIO 1/2`) at `±8g` scale (`4096 LSB/g` so shocks above `2.0g` never clip!), computes 3D acceleration vector magnitude $G = \sqrt{a_x^2 + a_y^2 + a_z^2}$, latches `SHOCK_DETECTED` + Red Siren whenever $G > 2.20\text{ g}$, and maps vertical bay clearance (`30 cm` empty → `0%`, `3 cm` full → `100%`).
- **Internal PoD Camera HAL (`hal_camera.h/.cpp`):** Pulses the white camera flash (`GPIO 41`) for `80 ms` and returns a valid `4,096`-byte JFIF JPEG buffer (`FFD8 ... FFD9`) in RAM so cloud uploads can be tested before physical `OV2640` hardware is connected.
- **Flicker-Free Live Sensor Cockpit (`src/main.cpp`):** Selectively redraws only changed sensor tiles on the `240×320` color screen (Weight `g`, Bay Fill `%`, Masked Keypad PIN, Last Scanned Barcode, and IMU G-Force).

#### B. What Is Mocked in Wokwi (Because There Is No Physical Hardware Yet)
| Real Box Hardware | Wokwi Mock Used in `EP-02` | Why Firmware Transfers Cleanly |
| :--- | :--- | :--- |
| **`10 kg` Bar Load Cell + `HX711`** | `wokwi-hx711` (`5kg` interactive slider) | Same 24-bit 2-wire `DOUT 38 / SCK 39` protocol (`0.42` counts/g in Sim vs. `~420` counts/g on real bar). |
| **`4×4` Keypad + `PCF8574` (`0x20`)** | `wokwi-membrane-keypad` on idle camera pins `GPIO 4–11` | Wokwi has no built-in `PCF8574` part; `#if WOKWI_SIM` scans `GPIO 4–11` while `#else` scans `PCF8574` over `I2C` behind the identical `keypadPollKey()` API. |
| **`GM65` Optical Barcode Scanner** | Typing barcode text (e.g., `DEX-LK-884199`) in Serial Monitor | Real `GM65` outputs plain `\r\n`-terminated ASCII over `UART1`; the exact same parser reads both. |
| **`MPU6050` 6-Axis Tamper IMU** | `wokwi-mpu6050` (`X/Y/Z` acceleration sliders on `I2C 0x68`) | 100% real `I2C` register reads (`0x6B`, `0x1C`, `0x3B..0x40`) on `GPIO 1/2`. |
| **`VL53L0X` Laser Fill Sensor (`0x29`)** | `wokwi-hc-sr04` distance slider (`GPIO 15/16` in Sim only) | Wrapped behind `sensorsReadBayFillPercent()` (`30 cm = 0%`, `3 cm = 100%`); swaps to `VL53L0X` on `I2C` in `EP-10`. |
| **`OV2640` DVP PoD Camera** | `cameraCapturePoDJpeg()` `4 KB` valid JPEG RAM buffer + White Flash LED | Pulses real `GPIO 41` flash pin for `80 ms` and returns a valid JPEG byte array ready for `EP-07` cloud upload. |

#### C. What to Try Out (Step-by-Step `EP-02` Test Checklist)
Rebuild (`pio run` inside `firmware/`) and start the Wokwi simulator, then verify these **5 checks**:

1. **Weighing Scale & 15-Sample Settled Filter (`HX711`):**
   - **Action:** Click the **`10kg PARCEL SCALE (HX711)`** chip on the bottom-left and drag the load slider to **`1.31 kg`**.
   - **Expected:** Screen immediately updates to **`1310 g`**, and after `700 ms` of settling the banner turns green: **`Settled: 1310 g (spread 0.0g)`** (Serial logs `[SCALE] ... 15-sample trimmed mean: 1310 g (spread 0.0 g) -> STABLE`). Press **`A`** on the virtual keypad to test zeroing/taring (`0 g`), or **`B`** to trigger a 15-sample check manually.
2. **4×4 User PIN Keypad Input:**
   - **Action:** Click **`2` → `5` → `8` → `0` → `3` → `6`** on the virtual **`4x4 USER PIN KEYPAD`**, then click **`#`** (also try typing a few digits and clicking **`*`**).
   - **Expected:** Each key press beeps and displays **`******`** (masked PIN) on the front screen; pressing **`#`** flashes the RGB ring **Green**, shows **`PIN SENT!`**, and logs `[KEYPAD] '#' Submitted PIN: 258036 (masked: ******)` in Serial. Pressing **`*`** clears the typed digits.
3. **Barcode Scanner Injection (`GM65` UART Mock):**
   - **Action:** Click inside the bottom **Wokwi Serial Monitor**, type **`DEX-LK-884199`**, and press `Enter`.
   - **Expected:** Double scanner-beep plays, RGB ring flashes **Green**, screen updates **`LAST BARCODE SCAN: DEX-LK-884199`**, and Serial logs `[SCANNER] Valid Barcode Decoded: DEX-LK-884199`.
4. **Bay Fill Percentage (`HC-SR04` → `VL53L0X` Wrapper):**
   - **Action:** Click the **`BAY FILL SENSOR`** (bottom-center right) and drag the distance slider from **`30 cm`** down to **`12 cm`** (and **`3 cm`**).
   - **Expected:** **`BAY FILL`** on the TFT screen climbs smoothly from **`0%`** → **`67%`** → **`100%`**.
5. **Physical Shock Tamper Alarm (`MPU6050`) & Camera Stub (`C`):**
   - **Action:** Click **`C`** on the keypad to test the PoD camera stub; then click **`TAMPER IMU (MPU6050)`** and drag **`Accel X`** above **`2.3 g`**, then drag it back to `0 g` and click **`D`** on the keypad (or type `0` in Serial).
   - **Expected:** Clicking **`C`** pulses the White **`FLASH`** LED (`80 ms`) and logs `[CAMERA] PoD JPEG Captured: 4096 bytes (Valid JPEG SOI/EOI: YES)`. Dragging acceleration `> 2.2 g` fires the Red **`SIREN`** LED + Red RGB ring + **`SHOCK_DETECTED!`** banner; pressing **`D`** disarms and resets to Ready.

---

### EP-03: `LittleFS` Flash Storage, Salted `SHA-256` Homeowner PIN Security & Offline Event Queue

#### A. What Is Implemented (100% Real Production Firmware)
- **Persistent Order Cache (`storage_manager.h/.cpp` → `/orders.json` in `LittleFS`):** Stores expected Daraz tracking orders (`order_id`, `label`, expected weight range `w_min_g–w_max_g`, `is_cod`, `cod_amount_lkr`, `otp_pin`, and `PENDING / CONSUMED` anti-replay status) right inside ESP32-S3 flash memory. Automatically seeds Kasun's 2 default scenario orders on first boot:
  - `DEX-LK-884102` — USB-C Hub (`Prepaid`, `150–400 g`, Courier OTP `441102`)
  - `DEX-LK-884199` — Mechanical Keyboard (`COD 12,500 LKR`, `900–1350 g`, Courier OTP `441199`)
  - Supports both **exact** and **Daraz substring** barcode matching (so extra carrier prefix/suffix digits still match cleanly!).
- **Salted `SHA-256` Homeowner PIN Auth (`security_auth.h/.cpp` → `/auth.json`):** Uses the ESP32-S3's hardware-accelerated `mbedtls_sha256` engine + a random 16-byte salt (`esp_random()`) and constant-time comparison so the plaintext PIN is **never stored anywhere in flash**. Default test PIN is **`258036`**. Enforces a **60-second keypad lockout + Red Siren alarm** after **5 consecutive wrong PIN attempts**.
- **Offline Store-and-Forward Event Ring Buffer (`/queue.jsonl` + `/meta.json`):** Every PIN unlock, courier OTP match, barcode match, and tamper/lockout alert is written atomically to flash with an RFC-4122 hardware-TRNG **UUID** and persistent **monotonic sequence number** (`seq = 1, 2, 3...`), capped at 64 events so flash never overflows.

#### B. What Is Mocked vs. Real in `EP-03`
- **100% Real Embedded Software:** `LittleFS` flash storage, `mbedtls` hardware `SHA-256`, hardware TRNG UUIDs, constant-time PIN verification, and the 60-second brute-force lockout all run natively on the emulated `ESP32-S3` flash—zero mocking!
- **One Wokwi Note on Persistence:** Pressing the **ESP32-S3 Reset (`RST`) button** inside a running Wokwi session keeps `LittleFS` flash intact so you can watch your saved orders and event queue survive a reboot! *(Stopping and restarting the whole Wokwi simulator tab starts from a fresh flash image, which automatically re-seeds the 2 default orders and re-hashes `258036`.)*

#### C. What to Try Out (Step-by-Step `EP-03` Test Checklist)
Rebuild (`pio run` inside `firmware/`) and launch Wokwi, then verify these **5 checks**:

1. **Correct Homeowner PIN (`258036#`):**
   - **Action:** Click **`2 → 5 → 8 → 0 → 3 → 6 → #`** on the virtual `4×4` keypad.
   - **Expected:** Verifies in `< 5 ms` (Serial prints exact microseconds, e.g., `PIN VERIFIED in ~120 us`), turns the Green `LOCK` LED ON for 3 seconds, shows **`PIN OK!`**, and increments **`Queue: 1`** on the TFT screen.
2. **Courier One-Time Delivery PIN (`441199#`):**
   - **Action:** Click **`4 → 4 → 1 → 1 → 9 → 9 → #`** on the keypad.
   - **Expected:** Matches Kasun's COD order (`DEX-LK-884199`), unlocks the door for 3 seconds, shows **`OTP MATCH!`**, and appends a `COURIER_OTP_MATCH` event to `/queue.jsonl`.
3. **5-Try Brute-Force Lockout & Tamper Siren:**
   - **Action:** Enter any wrong PIN (e.g., `1 1 1 1 #`) **5 times in a row**.
   - **Expected:** Attempts 1–4 warn **`WRONG PIN (1/5)` … `(4/5)`**. On the **5th wrong attempt**, the keypad locks out with a live **`KEYPAD LOCKED OUT: 60s`** countdown, fires the Red **`SIREN`** LED + Red RGB ring, and appends a `PIN_LOCKOUT_TAMPER` event to `/queue.jsonl`. *(Press **`D`** on the keypad or **`0`** in Serial to clear lockout early.)*
4. **Barcode Cache Matching (`DEX-LK-884199` vs. Unknown ID):**
   - **Action:** Type **`DEX-LK-884199`** (+ `Enter`) in the Serial Monitor, then type **`FAKE-999999`** (+ `Enter`).
   - **Expected:** `DEX-LK-884199` plays a double beep and displays **`DEX-LK-884199 [COD 12500]`**; `FAKE-999999` buzzes and displays **`UNKNOWN TRACKING ID`**.
5. **Inspect `LittleFS` Flash & Reboot Persistence (`s`):**
   - **Action:** Type **`s`** (+ `Enter`) in the Serial Monitor to inspect `/orders.json`, `/auth.json` *(confirming no plaintext `258036` is stored!)*, and `/queue.jsonl`. Then click the small **`RST`** button on the virtual `ESP32-S3` board and type **`s`** again.
   - **Expected:** All queued events and sequence numbers survive the reboot cleanly! *(Type **`r`** anytime to restore seed orders and clear the queue.)*

---

### EP-04: Full 10-State Deterministic FSM & Scannable Cryptographic COD Payment QR

#### A. What Is Implemented (Complete Offline Digital Twin — Zero Physical Cash!)
- **Cryptographic `HMAC-SHA256` COD QR Generator & TFT Renderer (`qr_payment.h/.cpp`):**
  - After physical hatch closure **and** weight validation pass on a COD delivery, the `ESP32-S3` generates a random 8-hex-char anti-replay `nonce`, signs `"box_id|order_id|cod_lkr|delta_w_g|ts|nonce"` using `HMACBuilder` (`HMAC-SHA256`), and builds the compact settlement URL (`http://pay.smartbox.lk/pay/claim?b=BOX-14&o=...&a=12500&w=1310&t=...&n=...&s=...`).
  - Encodes that URL with Nayuki's ISO-18004 `qrcodegen` (ECC Level M) and renders a high-contrast, pure black-and-white **smartphone-scannable 2D QR code** inside a white quiet-zone card on the `240×320` TFT screen (`DELIVERY VERIFIED - COD QR`).
- **Complete 10-State Deterministic FSM (`fsm_controller.h/.cpp`):**
  - `IDLE` → Ready Blue ring; accepts courier barcodes, courier OTPs (`441102#` / `441199#`), or homeowner 6-digit PIN (`258036#`).
  - `SESSION_BUILD` → Amber 4-second multi-parcel batch window (sums combined `[W_min,total, W_max,total]` and total COD LKR; ignores duplicate scans; `#` locks immediately).
  - `DROP_OPEN` → Green ring; unlocks front door solenoid (`GPIO 40`) and waits for hatch open → close transition (with 45s open-door reminder).
  - `VERIFY_WEIGHT` → Waits `700 ms`, takes 15-sample trimmed-mean $\Delta W = W_{\text{after}} - W_{\text{before}}$ (`spread <= 5 g`); routes to `PROOF_CAPTURE` (pass), `MISMATCH_HOLD` (out of bounds), or `TAMPER_ALERT` ($\Delta W < -20\text{ g}$ theft!).
  - `PROOF_CAPTURE` → Pulses internal white flash (`80 ms`) + captures `4 KB` PoD JPEG, marks batch orders **`CONSUMED`** in `LittleFS` (blocking replay attacks), logs `BATCH_DELIVERY`, and enters **`COD_QR_DISPLAY`** (if COD) or `IDLE` (if prepaid).
  - `COD_QR_DISPLAY` → Displays the scannable COD Payment QR for `60 s` (or until `#` pressed / `PAID` ack received).
  - `MISMATCH_HOLD` → **Strictly suppresses the COD Payment QR**, turns ring Red, captures evidence photo, and awaits homeowner `OVERRIDE` (`REMOTE_COD_OVERRIDE`), `REOPEN` (`REMOTE_REOPEN`), or `*` / 60s dispute cancel.
  - `USER_COLLECT` → Unlocks hatch for homeowner PIN pickup; upon close confirms remaining weight (`< 30 g` → `AVAILABLE`).
  - `TAMPER_ALERT` → Fires Red Siren + evidence photo on `MPU6050` shock (`> 2.2 g`), parcel theft ($\Delta W < -20\text{ g}$), or 5 wrong PINs.

#### B. What Is Mocked vs. Real in `EP-04`
- **100% Real Embedded FSM & Scannable QR:** The state machine, `HMAC-SHA256` signature, and ISO-18004 QR code rendered on the virtual `ILI9341` screen are real—you can literally **point your real smartphone camera at your laptop monitor** and scan the signed URL right off the Wokwi display!
- **Temporary Serial Hooks for Cloud Commands (Replaced by MQTT in `EP-07`):** Before we build the backend in `EP-05`/`EP-06`, you can simulate remote cloud commands by typing **`OVERRIDE`**, **`REOPEN`**, **`PAID`**, or **`UNLOCK`** in the Wokwi Serial Monitor.

#### C. What to Try Out (Step-by-Step `EP-04` Test Checklist — 4 Complete Scenarios!)
Rebuild (`pio run` inside `firmware/`) and launch Wokwi, then run these **4 scenarios**:

1. **Test A — Multi-Parcel + Scannable COD Payment QR (Happy Path):**
   - **Action:** Type **`DEX-LK-884102`** (+ `Enter`) in Serial → within 4 seconds type **`DEX-LK-884199`** (+ `Enter`) → press **`#`** on the keypad. Now slide **`PARCEL DOOR SWITCH`** Open, drag the **`HX711`** weight slider to **`1.31 kg`**, and slide the Door Switch Closed.
   - **Expected:** Box weighs `1310 g` (inside `[1050, 1750] g`), pulses the White **`FLASH`** LED, turns the RGB ring **Green**, and draws a sharp **COD Payment QR Code** (`COD: 12500 LKR | +1310g`) on the screen! **Point your real phone camera at the Wokwi screen** — your phone decodes the full signed `http://pay.smartbox.lk/pay/claim?...` URL! Press **`#`** (or type **`PAID`**) to finish.
2. **Test B — Anti-Replay Protection:**
   - **Action:** Type **`DEX-LK-884199`** (+ `Enter`) again in Serial.
   - **Expected:** Reject buzz + red header **`REPLAY BLOCKED: CONSUMED!`** — the door stays locked.
3. **Test C — Empty-Box Fraud Guard (`MISMATCH_HOLD` Suppresses QR) + Remote Override:**
   - **Action:** Type **`r`** (+ `Enter`) to reset seed orders, set scale to `0 kg`, scan **`DEX-LK-884199`**, wait 4s (or press `#`), open hatch, drag scale to **`0.20 kg`** (`200 g`, way below `900 g`!), and close hatch.
   - **Expected:** Enters **`MISMATCH_HOLD`** — RGB ring turns **Red**, screen says **`QR BLOCKED`** (*Expected 900–1350g vs Measured 200g*), and **no COD QR is shown**. Now type **`OVERRIDE`** (+ `Enter`) in Serial → box approves the override and immediately displays the scannable COD Payment QR!
4. **Test D — Homeowner PIN Parcel Collection:**
   - **Action:** Return to `IDLE` (`#`), then click **`2 5 8 0 3 6 #`** on the keypad → slide hatch Open → drag scale slider back to **`0.00 kg`** → slide hatch Closed.
   - **Expected:** Unlocks for **`USER_COLLECT`**, logs `PARCELS_COLLECTED (Bay AVAILABLE)`, and returns cleanly to **`IDLE`**.

---

### EP-05: Cloud Backend API, PostgreSQL Schema & MQTT Broker Stack (`backend/`)

#### A. What Is Implemented (Real Multi-Tenant Cloud Backend)
- **Containerized Production Stack (`backend/docker-compose.yml` + `backend/Dockerfile` + `backend/mosquitto/mosquitto.conf`):** Runs **PostgreSQL 16**, **Eclipse Mosquitto 2** (`1883` MQTT + `9001` WebSockets), and the **FastAPI** backend (`8000`) together with one command (`docker compose up --build`), while also supporting zero-Docker local development on Windows using an automatic SQLite fallback (`smartbox.db`).
- **7 Multi-Tenant Database Tables (`backend/app/models.py` + `database.py`):** `Complex`, `Homeowner`, `Box`, `Order`, `DeliveryEvent`, `CodPaymentClaim`, and `TelemetryLog` — automatically seeded on first startup with **Colombo Heights Residences**, **Kasun Perera**, **`BOX-14`**, and his 2 demo Daraz orders (`DEX-LK-884102` Prepaid, `DEX-LK-884199` COD `12,500 LKR` with `ESCROW_HELD`).
- **QoS 1 Deduplicating MQTT Worker (`backend/app/mqtt_worker.py`):** Subscribes to `fleet/+/box/+/telemetry` and `fleet/+/box/+/events`, deduplicates retried QoS 1 events using the unique `event_uuid` column, updates live box status (`AVAILABLE` / `OCCUPIED` / `MISMATCH_HOLD` / `TAMPER_ALERT`) and order status (`CONSUMED`), and publishes downlink commands (`SYNC_ORDERS`, `SET_PIN_HASH`, `REMOTE_UNLOCK`, `REMOTE_COD_OVERRIDE`, `COD_PAID`) to `fleet/{complex_id}/box/{box_id}/cmd`.
- **REST & PoD Media APIs (`backend/app/routes/`):**
  - `GET /health` & interactive Swagger UI at `http://localhost:8000/docs`
  - `GET/POST/DELETE /api/orders` (with 5 built-in category weight presets + automatic `SYNC_ORDERS` MQTT publish)
  - `GET /api/boxes`, `GET /api/boxes/{box_id}/events`, `GET /api/boxes/{box_id}/telemetry`, `POST /api/boxes/{box_id}/cmd`
  - `POST /api/media/presign`, `PUT /api/media/upload/{photo_key}` (validates real `FFD8...FFD9` JPEG markers & 2 MB cap), `GET /api/media/{photo_key}`

#### B. How a Developer Runs & Tests `EP-05`
1. **Option A (No Docker needed — Local Windows PowerShell):**
   ```powershell
   cd backend
   .\.venv\Scripts\uvicorn.exe app.main:app --host 0.0.0.0 --port 8000 --reload
   ```
   Open **http://localhost:8000/docs** to explore and test every API interactively, or run the automated test suite:
   ```powershell
   cd backend
   .\.venv\Scripts\pytest.exe -v tests/test_ep05.py
   ```
2. **Option B (Full PostgreSQL 16 + Mosquitto + FastAPI via Docker):**
   ```powershell
   cd backend
   docker compose up --build
   ```

---

### EP-06: Scannable QR Payment-on-Delivery Verification & Digital Escrow Receipt Flow (`/pay/claim`)

#### A. What Is Implemented (Real Cryptographic QR Settlement — Zero Physical Cash!)
- **Constant-Time `HMAC-SHA256` Verifier (`backend/app/crypto_verify.py`):** Recomputes the exact 16-hex-char `HMAC-SHA256` over `"b|o|a|w|t|n"` using the target box's provisioned secret (`CO3060-BOX14-DEV-SECRET-2026` matching `firmware/src/qr_payment.cpp`) and verifies it with `hmac.compare_digest()`. Any forged or modified amount/weight/order URL is rejected with **HTTP 403**.
- **Mobile Courier Payout & Receipt Page (`backend/app/routes/pay_claim.py`):**
  - `GET /pay/claim?b=...&o=...&a=...&w=...&t=...&n=...&s=...` — Mobile-responsive courier confirmation card showing the Drop-Box ID, Order Ref, verified parcel mass (`+1310 g`), COD amount (`12,500.00 LKR`), cryptographic hardware seal (`HMAC-SHA256 OK`), and a **Claim Instant Payout** button.
  - `POST /pay/claim/settle` — Atomically records the `CodPaymentClaim` (using unique `nonce` to block QR screenshot double-claim replays with **HTTP 409**), transitions the order's escrow to **`SETTLED_TO_COURIER`** + `CONSUMED`, logs a `COD_PAID` audit event, and publishes `{"action": "COD_PAID"}` over MQTT to automatically dismiss the QR on Box #14.
  - `GET /api/pay/lan-info` — Auto-detects the host PC's LAN IPv4 (`192.168.x.x:8000`) so a real smartphone on the same Wi-Fi opens the live receipt page when scanning the Wokwi/physical screen!

#### B. How a Developer Tests `EP-06`
1. Run the automated verification suite:
   ```powershell
   cd backend
   .\.venv\Scripts\pytest.exe -v tests/test_ep06.py
   ```
2. **Live Browser / Phone Test:** Start `uvicorn app.main:app --host 0.0.0.0 --port 8000`, copy the signed `/pay/claim?...` URL printed in Wokwi's Serial Monitor (replacing `pay.smartbox.lk` with `localhost:8000` or your LAN IP from `/api/pay/lan-info`), open it on your phone/browser, click **Claim Instant Payout**, and then refresh the page to confirm **`Already Settled (Replay Protected)`**.

---

### EP-07: Wokwi Wi-Fi Cloud Sync, Offline Store-and-Forward Flush & Dual-Core FreeRTOS Pinning

#### A. What Is Implemented (Real Dual-Core ESP32-S3 Architecture)
- **Asymmetric Dual-Core FreeRTOS Pinning (`firmware/src/main.cpp`):**
  - **`TaskCore1_FSM` (Core 1, Priority 3):** Exclusively owns the deterministic FSM, `HX711` load-cell sampling, `4×4` PIN keypad, `ILI9341` QR screen, solenoid lock, and tamper alarms — never stalled by Wi-Fi reconnects or HTTP uploads!
  - **`TaskCore0_Net` (Core 0, Priority 1):** Exclusively owns `Wokwi-GUEST` Wi-Fi, `PubSubClient` MQTT pub/sub (`fleet/colombo-heights/box/BOX-14/cmd|events|telemetry`), presigned `HTTPClient` PoD JPEG uploads, and chronological `LittleFS` offline queue flushing.
- **Thread-Safe Cross-Core Bridges (`net_manager.h/.cpp` & `storage_manager.cpp`):**
  - A recursive FreeRTOS mutex (`FsLockGuard`) protects all `LittleFS` operations across both cores.
  - MQTT downlink commands (`SYNC_ORDERS`, `SET_PIN_HASH`, `REMOTE_UNLOCK`, `REMOTE_COD_OVERRIDE`, `REMOTE_REOPEN`, `COD_PAID`) are parsed on Core 0 and passed through a FreeRTOS `QueueHandle_t` to Core 1 so all display & FSM updates stay 100% single-threaded!
- **Offline Outage Simulation & Auto-Flush:** Type **`WIFI OFF`** in Wokwi Serial to simulate a domestic power/Wi-Fi blackout (box operates 100% offline and queues events in `/queue.jsonl`); type **`WIFI ON`** to reconnect, upload the buffered `4 KB` PoD JPEG via `/api/media/presign`, and flush all queued events chronologically to the backend (with automatic HTTP fallback if Mosquitto isn't running locally).

#### B. What to Try Out (`EP-07` Test Checklist)
1. Start the backend (`cd backend` → `.\.venv\Scripts\uvicorn.exe app.main:app --host 0.0.0.0 --port 8000`) and launch Wokwi (`firmware/diagram.json`).
2. Confirm Serial prints `TaskCore1_FSM started on Core 1`, `TaskCore0_Net started on Core 0`, and `Wi-Fi CONNECTED`.
3. Type **`WIFI OFF`** in Wokwi Serial → complete a COD delivery (`DEX-LK-884199`, drop `1.20 kg`) → watch `Q:1` / `Q:2` stay safely buffered in `LittleFS` while the COD QR still displays offline!
4. Type **`WIFI ON`** → watch Core 0 reconnect, upload the PoD JPEG, and automatically flush queued events (`Q:0`) to your backend!

---

### EP-08: Homeowner Web/PWA App (`frontend/` — Resident Portal)

#### A. What Is Implemented (Zero-Build Resident Web App Served Directly by FastAPI)
- **Resident Portal PWA (`frontend/index.html`, `styles.css`, `app.js`, `manifest.json`):** Served directly at `http://localhost:8000/` when you start the backend — no Node.js or build step required! Works cleanly on both desktop and mobile browsers (and is installable as a PWA).
- **Live Real-Time Updates (SSE + Polling Fallback):** Connects to `GET /api/boxes/BOX-14/stream` (Server-Sent Events) for instant updates of box weight (`g`), compartment fill (`%`), hatch lock state, UPS battery (`V`), active orders, PoD photos, and Digital COD receipts (falling back automatically to polling `/api/boxes/BOX-14/dashboard`).
- **Flashing Red Weight-Mismatch Alert Banner:** Automatically pops up whenever Box #14 enters `MISMATCH_HOLD` (showing measured $\Delta W$ and internal PoD photo evidence) with 1-tap buttons:
  - **Approve & Show COD QR on Box (`REMOTE_COD_OVERRIDE`)** — tells Box #14 to turn Green and render the scannable COD Payment QR immediately!
  - **Re-Open Hatch (`REMOTE_REOPEN`)** — lets the courier swap out an incorrect parcel.
  - **Keep Held / Reject** — keeps the payment QR blocked.
- **Add Daraz Order & Digital COD Escrow:** Paste any tracking ID (`DEX-LK-...`), pick a weight category preset (*Small Electronics 150–400g*, *Apparel 200–600g*, *Peripherals 900–1350g*, *Books 300–1200g*, *Heavy 1500–4500g*, or *Custom*), optionally generate a 6-digit Courier One-Time PIN, toggle **Pre-Authorize Digital COD (LankaQR Escrow)**, and push it directly to Box #14.
- **Box Access & Salted SHA-256 PIN Security (`POST /api/boxes/{box_id}/pin`):** Lets the homeowner rotate their 6-digit **User-Known PIN** safely. The backend generates a 16-byte random salt, hashes `SHA256(salt:pin)` (matching `firmware/src/security_auth.cpp` byte-for-byte), never echoes back the plaintext PIN, and publishes `SET_PIN_HASH` to Box #14. Also includes a 1-tap **Remote Unlock** button.
- **PoD Photo Viewer & Digital COD Receipts (`GET /api/boxes/{box_id}/claims`):** Click any delivery event's **View PoD Photo** button to inspect the internal camera capture in a lightbox modal, and view settled LankaQR COD receipts (`LQR-...`).

#### B. How a Developer Tests `EP-08`
1. Run the automated backend + PWA test suite:
   ```powershell
   cd backend
   .\.venv\Scripts\pytest.exe -v tests/test_ep05.py tests/test_ep06.py tests/test_ep08.py
   ```
2. **Live Browser Test:**
   ```powershell
   cd backend
   .\.venv\Scripts\uvicorn.exe app.main:app --host 0.0.0.0 --port 8000
   ```
   Open **`http://localhost:8000/`** in your browser:
   - Add a new Daraz COD order (e.g., `DEX-LK-991001`, *Peripherals*, COD `8500 LKR`) and watch it appear immediately in **Expected & Recent Orders**.
   - Rotate your 6-digit **User-Known PIN** in the **Box Access & PIN Security** card.
   - Click **Remote Unlock** to send a `REMOTE_UNLOCK` downlink command to Box #14.
   - If you trigger a weight mismatch in Wokwi (or send a `WEIGHT_MISMATCH` event), watch the **flashing red Weight Mismatch Banner** appear and click **Approve & Show COD QR on Box**!

---

### EP-09: Multi-Box Fleet Admin Dashboard (`/admin`) & 50-Node Virtual Apartment Fleet Simulator

#### A. What Is Implemented (Horizontal Scalability for Apartment Complexes)
- **Fleet Admin Backend API (`backend/app/routes/fleet.py`):**
  - `POST /api/fleet/provision` — Idempotently creates 50 virtual apartment drop-boxes (`BOX-01` through `BOX-51`, skipping `BOX-14` so your live Wokwi unit stays untouched!) with realistic apartment unit labels (`Apt 1A` – `Apt 13B`).
  - `GET /api/fleet/overview` & `GET /api/fleet/stream` (SSE) — Streams live complex-wide KPIs (online boxes, occupied vs. available, active weight mismatches & tamper alarms, low-battery UPS alerts `< 11.4 V`, total verified deliveries, and total settled LankaQR COD value) plus all 51+ box tiles.
- **Property Manager Fleet Dashboard (`frontend/admin.html` & `admin.js`):** Served at `http://localhost:8000/admin`. Shows a color-coded 51-box grid (Green = Available, Blue = Occupied, Flashing Red = Mismatch Hold, Amber = Tamper Alert), status filter buttons, search bar, live complex alarm feed, and clickable tiles that jump straight into any box's Resident Portal (`/?box=BOX-XX`).
- **50-Node Asynchronous Fleet Simulator (`simulator/fleet_sim.py`):** Spawns 50 concurrent virtual `ESP32-S3` drop-boxes that publish realistic telemetry (UPS battery discharge/recharge, fill %, parcel weights) and random delivery/pickup/mismatch/tamper events over **MQTT** (automatically falling back to **HTTP** if Mosquitto isn't running locally).

#### B. How a Developer Tests `EP-09`
1. Run the automated test suite (includes running 50 virtual boxes for 2 cycles against FastAPI):
   ```powershell
   cd backend
   .\.venv\Scripts\pytest.exe -v tests/test_ep05.py tests/test_ep06.py tests/test_ep08.py tests/test_ep09.py
   ```
2. **Live 51-Box Apartment Demo (Wokwi Box #14 + 50 Virtual Boxes):**
   - Start the backend (`cd backend` → `.\.venv\Scripts\uvicorn.exe app.main:app --host 0.0.0.0 --port 8000`).
   - Open **`http://localhost:8000/admin`** in your browser.
   - In a second terminal from the project root, launch the 50-node simulator:
     ```powershell
     backend\.venv\Scripts\python.exe simulator\fleet_sim.py --boxes 50
     ```
   - Watch all 50 virtual boxes light up live alongside your Wokwi `BOX-14` tile, with real-time deliveries, battery voltage changes, and mismatch/tamper alerts streaming across the grid!

---

### EP-10: Physical Hardware HAL Swap (`OV2640` DVP + `VL53L0X` + `ST7789`) & 5 Benchtop Stress Tests

#### A. What Is Implemented (Zero-Refactor Transition From Wokwi to Real `ESP32-S3-CAM N16R8`)
- **Production Hardware Build Target (`firmware/platformio.ini` → `[env:esp32s3_hardware]`):**
  - Compiles the exact same FSM, security, QR, and dual-core networking firmware with **`-D WOKWI_SIM=0`**, **8 MB Octal PSRAM (`-D BOARD_HAS_PSRAM`, `qio_opi`)**, and real physical drivers — while keeping `[env:esp32s3_wokwi]` 100% intact for simulation.
- **Real Hardware HAL Swaps (Zero Core Logic Changes):**
  - **Display (`firmware/include/display_hal.h`):** `BoxDisplay` swaps cleanly from Wokwi's `Adafruit_ILI9341` to the physical 2.0" **`Adafruit_ST7789`** IPS screen (`240×320` on `SPI2`).
  - **Camera (`firmware/src/hal_camera.cpp` & `pins.h`):** Swaps the 4 KB Wokwi stub for real **`esp_camera` `OV2640` DVP** (`SVGA 800×600` JPEG into Octal PSRAM) with cached buffer handoff to Core 0 and white flash MOSFET control (`GPIO 41`).
  - **Bay Fill Sensor (`firmware/src/hal_sensors.cpp`):** Swaps Wokwi's `HC-SR04` mock for the real **`Adafruit_VL53L0X`** Laser Time-of-Flight sensor on shared `I2C0` (`0x29`, `GPIO 1/2`).
  - **4×4 Keypad (`firmware/src/hal_keypad.cpp`):** Automatically switches to the real **`PCF8574` (`0x20`)** I2C expander on `GPIO 1/2`, freeing `GPIO 4–13, 15–18` for the `OV2640` DVP camera.
- **5 Standalone Benchtop Bring-Up Sketches (`hardware/`):**
  1. `hardware/01_ov2640_dvp_psram_test/` — Verifies 8 MB Octal PSRAM, white flash MOSFET, and `< 80 ms` SVGA JPEG capture.
  2. `hardware/02_shared_i2c_scanner/` — Verifies `PCF8574 (0x20)`, `VL53L0X (0x29)`, `OV2640 (0x30)`, and `MPU6050 (0x68)` on shared `GPIO 1/2`.
  3. `hardware/03_st7789_qr_scan_test/` — Verifies `ST7789` IPS wiring and real smartphone COD QR scan speed under bright room light.
  4. `hardware/04_gm65_uart1_test/` — Verifies `GM65` `UART1` (`GPIO 43/44`) barcode reading on real Daraz shipping labels.
  5. `hardware/05_hx711_cal_and_50cycle_ups_stress/` — Interactive `HX711` load-cell calibration wizard + 50-cycle solenoid & flash UPS brownout stress test.

#### B. How a Developer Builds & Flashes Physical Hardware
1. **Verify both firmware targets compile cleanly:**
   ```powershell
   cd firmware
   pio run -e esp32s3_wokwi
   pio run -e esp32s3_hardware
   ```
2. **Run the 5 benchtop tests in order** (see `hardware/README.md`), record your real load cell's `CALIBRATION_FACTOR` from Test #5, and then flash the production firmware:
   ```powershell
   cd firmware
   pio run -e esp32s3_hardware -t upload
   pio device monitor -b 115200
   ```
3. Once the benchtop full-cycle delivery + phone QR scan + PIN unlock passes, you are ready to assemble the **`380 × 320 × 240 mm`** 3-zone enclosure!
