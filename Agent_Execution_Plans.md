# Smart Parcel Drop-Box (CO3060 / 3YP) — Agent Execution Plans (EP-01 to EP-10)

> **Purpose of This Document:** This is the master step-by-step implementation playbook and live progress tracker for building the entire **Smart Parcel Drop-Box** cyber-physical system without missing a single wire, state transition, security check, or API endpoint.
>
> **How to Guide the Agent:** Simply tell the agent **`"Start EP-01"`** (or whichever EP is next). At the end of **every EP moving forward (EP-03 onward)**, the agent **automatically launches an independent QA Verification Subagent** to audit the code, wiring, contracts, build output, and documentation before reporting completion, and appends the EP's plain-English guide to [`Wokwi_Developer_Guide.md`](Wokwi_Developer_Guide.md). Once verified, the agent marks that EP `[x]` here and waits for your go-ahead before starting the next EP.

---

## 0. Frozen System Contracts (Locked Across All EPs)

Locking these three contracts upfront guarantees that Wokwi firmware, physical `ESP32-S3-CAM` hardware, backend APIs, QR verification, and web dashboards plug together with **zero refactoring**.

### 0.1 Frozen Repository Folder Structure
All code will be created cleanly inside the project workspace under dedicated subdirectories:
- `firmware/` — PlatformIO + Wokwi ESP32-S3 project (`platformio.ini`, `wokwi.toml`, `diagram.json`, `include/`, `src/`, `data/`)
- `backend/` — FastAPI (Python) + PostgreSQL + Mosquitto MQTT Broker (`docker-compose.yml`, `app/`, `certs/`)
- `frontend/` — Homeowner Web/PWA App + Courier QR Claim Receipt Page + Multi-Box Fleet Admin Dashboard
- `simulator/` — 50-Node Virtual Apartment Fleet MQTT Simulator (`fleet_sim.py`)
- `hardware/` — 5 standalone benchtop hardware bring-up & 50-cycle solenoid/UPS stress-test sketches

### 0.2 Frozen ESP32-S3 GPIO Pin Map (Zero Re-Wiring From Wokwi to Real `ESP32-S3-CAM N16R8`)
All peripheral pins intentionally avoid `GPIO 4–13, 15–18` (reserved for the real `OV2640` parallel DVP camera), `GPIO 35–37` (reserved for 8 MB Octal PSRAM), and `GPIO 19–20` (reserved for Native USB-C JTAG/flashing):

| Peripheral / Function | ESP32-S3 GPIO(s) | Bus / Protocol | Wokwi Component | Real Hardware Component |
| :--- | :--- | :--- | :--- | :--- |
| **Shared I2C Bus (`SDA / SCL`)** | `GPIO 1` / `GPIO 2` | Hardware `I2C0` (400 kHz) | `PCF8574 (0x20)`, `MPU6050 (0x68)` | + `VL53L0X (0x29)`, `OV2640 SCCB (0x30)` |
| **4×4 PIN Keypad** | via `PCF8574 (0x20)` | I2C (`GPIO 1/2`) | `wokwi-membrane-keypad` (+ I2C/HAL) | 4×4 Weather-Sealed Tactile Matrix + `PCF8574` |
| **2.0" Color QR Display** | `MOSI 14, SCLK 21, CS 47, DC 48` | Hardware `SPI2` | `wokwi-ili9341` (240×320) | 2.0" `ST7789` IPS Color TFT (240×320) |
| **10 kg Load Cell + `HX711`** | `DOUT 38` / `SCK 39` | 2-Wire Digital (10 SPS) | `wokwi-hx711` (gram slider) | 10 kg Aluminum Bar Load Cell + `HX711` |
| **Barcode Scanner (`GM65`)** | `TX1 43` / `RX1 44` | `UART1` (9600/115200) | Serial Monitor ASCII inject (`\r\n`) | `GM65` 1D/2D CMOS Optical Scanner |
| **Front Hatch Reed Switch** | `GPIO 3` (`INPUT_PULLUP`) | GPIO Interrupt | `wokwi-slide-switch` (`LOW` = Closed) | Magnetic Ferromagnetic Reed Switch |
| **12V Hatch Solenoid Lock** | `GPIO 40` (10 kΩ pull-down) | GPIO Digital Out | Green LED (`wokwi-led`) | `IRLZ44N` MOSFET + `1N4007` + 12V Solenoid |
| **PoD Camera White Flash** | `GPIO 41` | GPIO Digital Out | White LED (`wokwi-led`) | MOSFET + High-Power White LED |
| **12V 100 dB Tamper Siren** | `GPIO 42` | GPIO Digital Out | Red LED (`wokwi-led`) | MOSFET + 12V 100 dB Piezo Siren |
| **Guidance Active Buzzer** | `GPIO 45` | GPIO / LEDC PWM | `wokwi-buzzer` | 5V Piezo Buzzer |
| **RGB Status Ring (16-LED)** | `GPIO 46` | 1-Wire RMT | `wokwi-neopixel` / Ring | `WS2812B` 16-LED RGB Ring |
| **OV2640 DVP Camera** | `GPIO 4–13, 15–18` | `LCD_CAM` DVP GDMA | `hal_camera` 4 KB RAM JPEG stub | Direct 24-pin FPC `OV2640` (`PWDN` sleep) |
| **Distance Fill Sensor (Sim)** | `TRIG 15 / ECHO 16` *(Sim only)* | Pulse / I2C (`0x29` real) | `wokwi-hc-sr04` distance slider | `VL53L0X` Laser ToF on I2C `GPIO 1/2` |

### 0.3 Frozen MQTT Topic & Cryptographic COD QR Payload Contract
- **MQTT Topics:**
  - `fleet/{complex_id}/box/{box_id}/telemetry` — `{seq, ts, state, weight_g, fill_pct, hatch_closed, batt_v, rssi}`
  - `fleet/{complex_id}/box/{box_id}/events` — `{event_uuid, seq, ts, type, order_ids, delta_w_g, cod_lkr, qr_nonce, photo_key}`
  - `fleet/{complex_id}/box/{box_id}/cmd` — `{cmd_uuid, action, payload}` (`SYNC_ORDERS`, `SET_PIN_HASH`, `REMOTE_UNLOCK`, `REMOTE_COD_OVERRIDE`, `COD_PAID`)
- **Scannable COD Payment QR URL (~108 chars, Version 5/6 QR Code, ECC Level M):**
  - `http://{host}/pay/claim?b={box_id}&o={batch_ref}&a={cod_lkr}&w={delta_w_g}&t={unix_ts}&n={nonce8}&s={hmac_hex16}`
  - `s` = truncated 64-bit / 128-bit `HMAC-SHA256(device_secret_key, "b|o|a|w|t|n")` — cryptographically verifiable by the cloud backend even when the box itself has no Wi-Fi!

---

## Master EP Status Tracker

- [x] **EP-01:** Project Scaffolding & Wokwi Base UI/Actuator Circuit Bring-Up *(Completed & Documented in `Wokwi_Developer_Guide.md`)*
- [x] **EP-02:** Sensors & Input HAL in Wokwi (`HX711`, `4×4` Keypad, `MPU6050`, Barcode UART & Fill Distance) *(Completed & Documented in `Wokwi_Developer_Guide.md`)*
- [x] **EP-03:** `LittleFS` Storage, Salted `SHA-256` Homeowner PIN Security & Offline Event Ring Buffer *(Completed, QA-Verified & Documented in `Wokwi_Developer_Guide.md`)*
- [x] **EP-04:** Deterministic 10-State FSM & Scannable Cryptographic COD Payment QR on TFT *(Completed, QA-Verified & Documented in `Wokwi_Developer_Guide.md`)*
- [x] **EP-05:** Cloud Backend API, PostgreSQL Schema & MQTT Broker Stack (`backend/`) *(Completed, QA-Verified & Documented in `Wokwi_Developer_Guide.md`)*
- [x] **EP-06:** Scannable QR Payment-on-Delivery Verification & Digital Escrow Receipt Flow (`/pay/claim`) *(Completed, QA-Verified & Documented in `Wokwi_Developer_Guide.md`)*
- [x] **EP-07:** Wokwi Wi-Fi Cloud Sync, Offline Store-and-Forward Flush & Dual-Core FreeRTOS Pinning *(Completed, QA-Verified & Documented in `Wokwi_Developer_Guide.md`)*
- [x] **EP-08:** Homeowner Web/PWA App (Tracking Presets, COD Pre-Auth, PIN Manager, PoD & Remote Override) *(Completed, QA-Verified & Documented in `Wokwi_Developer_Guide.md`)*
- [x] **EP-09:** Multi-Box Fleet Admin Dashboard & 50-Node Virtual Apartment Fleet Simulator *(Completed, QA-Verified & Documented in `Wokwi_Developer_Guide.md`)*
- [x] **EP-10:** Physical Hardware HAL Swap (`OV2640` DVP + `VL53L0X` + `ST7789`) & 5 Benchtop Stress Tests *(Completed, QA-Verified & Documented in `Wokwi_Developer_Guide.md`)*

---

## Detailed Execution Plans (Step-by-Step)

### EP-01: Project Scaffolding & Wokwi Base UI/Actuator Circuit Bring-Up
- **Status:** `[x] COMPLETED`
- **Dependencies:** None (Day-1 Starting Point)
- **Objective:** Set up a reproducible PlatformIO + Wokwi project for `ESP32-S3` and verify that the color display, RGB status ring, buzzer, hatch reed switch, and solenoid/flash/siren outputs work cleanly in simulation.
- **Files to Create:**
  - `firmware/platformio.ini` (ESP32-S3 environment, `Adafruit ILI9341` / `Adafruit GFX`, `Adafruit NeoPixel`, `ArduinoJson`, `QRCode`)
  - `firmware/wokwi.toml` & `firmware/diagram.json` (wiring `ESP32-S3` to `ILI9341` TFT, 16-pixel `NeoPixel` ring, `Buzzer`, `Hatch Reed` slide-switch, and labeled `Solenoid Lock`, `PoD Flash`, and `Tamper Siren` LEDs using Section 0.2 pins)
  - `firmware/include/pins.h` (single source of truth for all GPIO constants)
  - `firmware/src/main.cpp` (boot self-test UI banner, RGB ring color helper, tone helper, and live hatch switch status indicator)
- **Implementation Checklist:**
  1. Configure `ESP32-S3-DevKitC-1` with 16 MB Flash + LittleFS partition table in `platformio.ini`.
  2. Lay out `diagram.json` neatly so every interactive control (screen, keypad space, switches, sliders, LEDs) is clearly visible without overlapping wires.
  3. Implement `ui_manager` basics (header bar, status badge, center prompt area, bottom telemetry bar) and `ux_feedback` (Blue Ready, Green Verified, Amber Queue, Red Alert + audio beeps).
- **User Verification Gate (How We Know EP-01 Works):**
  - Build firmware (`pio run`) with zero errors and launch Wokwi simulation.
  - Screen displays `"SMART PARCEL DROP-BOX #14 — READY"`, RGB ring glows solid **Blue**, buzzer plays startup chime, and flipping the virtual Hatch Slide Switch toggles `"HATCH: OPEN / CLOSED"` instantaneously on screen.
- **Prompt to Trigger:** `"Start EP-01"`

---

### EP-02: Sensors & Input HAL in Wokwi (`HX711`, `4×4` Keypad, `MPU6050`, Barcode UART & Fill Distance)
- **Status:** `[x] COMPLETED`
- **Dependencies:** `EP-01`
- **Objective:** Add all remaining sensors and user inputs to the Wokwi circuit behind clean Hardware Abstraction Layer (`hal_*.h`) interfaces so ~95% of firmware remains identical between Wokwi and real hardware.
- **Files to Create / Update:**
  - `firmware/diagram.json` (add `wokwi-hx711`, `wokwi-membrane-keypad`, `wokwi-mpu6050`, `wokwi-hc-sr04`)
  - `firmware/include/hal_scale.h` & `src/hal_scale.cpp` (15-sample `HX711` acquisition, drop top/bottom 3 trimmed mean, `spread <= 5.0g` stability gate, relative `delta_w` calculator)
  - `firmware/include/hal_keypad.h` & `src/hal_keypad.cpp` (non-blocking keypad scanner supporting digits `0–9`, `*` clear/cancel, `#` enter/confirm)
  - `firmware/include/hal_scanner.h` & `src/hal_scanner.cpp` (reads `\r\n`-terminated barcode strings from `Serial` in Wokwi and `Serial1` `GPIO 43/44` on real `GM65`)
  - `firmware/include/hal_sensors.h` & `src/hal_sensors.cpp` (`MPU6050` shock/tilt magnitude detector + `readBayFillPercent()` wrapping `HC-SR04` in `#ifdef WOKWI_SIM` and `VL53L0X` on real hardware)
  - `firmware/include/hal_camera.h` & `src/hal_camera.cpp` (`capturePoDJpeg()` pulsing `FLASH_LED_PIN` for 80 ms and returning a valid embedded 4 KB JPEG byte array in Wokwi, ready for `esp_camera_fb_get()` in `EP-10`)
- **User Verification Gate:**
  - Run Wokwi diagnostic mode:
    1. Drag `HX711` load-cell slider to `1310g` → screen/serial reports settled trimmed-mean weight `1310 g (spread 0.0 g)`.
    2. Click keys `2 5 8 0 3 6 #` on virtual `4×4` keypad → masked PIN `******` appears on TFT and logs submission.
    3. Type `DEX-LK-884199` in Wokwi Serial Monitor → recognized as valid barcode scan event.
    4. Drag `MPU6050` acceleration slider > `2.2g` → logs `SHOCK_DETECTED`; drag distance slider → updates `Fill: 0%–100%`.
- **Prompt to Trigger:** `"Proceed to EP-02"`

---

### EP-03: `LittleFS` Storage, Salted `SHA-256` Homeowner PIN Security & Offline Event Ring Buffer
- **Status:** `[x] COMPLETED`
- **Dependencies:** `EP-02`
- **Objective:** Implement persistent offline-first flash storage on `LittleFS` so tracking orders, CONSUMED replay-protection flags, salted Homeowner PIN hashes, and offline delivery events survive power resets.
- **Files to Create / Update:**
  - `firmware/include/storage_manager.h` & `src/storage_manager.cpp`
  - `firmware/include/security_auth.h` & `src/security_auth.cpp`
- **Implementation Checklist:**
  1. **Order Cache (`/orders.json` in LittleFS):** Store `{order_id, label, w_min_g, w_max_g, is_cod, cod_amount_lkr, otp_pin, status: PENDING|CONSUMED}`; support exact and Daraz substring barcode matching.
  2. **Default Seed Data (for instant offline Wokwi testing):** Pre-populate Kasun's two scenario orders on first boot if `/orders.json` is absent:
     - `DEX-LK-884102` (USB-C Hub, Prepaid, `150g–400g`, OTP `441102`)
     - `DEX-LK-884199` (Mechanical Keyboard, COD `12,500 LKR`, `900g–1350g`, OTP `441199`)
  3. **Salted `SHA-256` PIN Auth (`/auth.json`):** Hash `salt + pin` via hardware-accelerated `mbedtls_sha256` (never store plaintext PINs; default test PIN `258036`). Track failed attempts and enforce a **60-second lockout + tamper alert** after 5 consecutive bad PINs.
  4. **Offline Store-and-Forward Ring Buffer (`/queue.jsonl`):** Append atomic JSON events with RFC-4122 UUIDs and monotonic sequence numbers; mark flushed only upon MQTT `PUBACK`.
- **User Verification Gate:**
  - Enter correct PIN `258036#` → passes auth in `<5 ms`.
  - Enter wrong PIN 5 times → enters 60-second keypad lockout and triggers alarm.
  - Restart virtual ESP32-S3 → verify `LittleFS` retains orders and queued events intact.
- **Prompt to Trigger:** `"Proceed to EP-03"`

---

### EP-04: Deterministic 10-State FSM & Scannable Cryptographic COD Payment QR on TFT
- **Status:** `[x] COMPLETED`
- **Dependencies:** `EP-03`
- **Objective:** Implement the complete cyber-physical brain of the drop-box—enforcing hardware hatch + delta-weight interlocks and rendering a real, smartphone-scannable cryptographic Payment-on-Delivery QR code on the Wokwi TFT display.
- **Files to Create / Update:**
  - `firmware/include/fsm_controller.h` & `src/fsm_controller.cpp`
  - `firmware/include/qr_payment.h` & `src/qr_payment.cpp` (`HMAC-SHA256` signer via `mbedtls_md_hmac` + `QRCode` pixel renderer onto `240×320` TFT with 4-module white quiet zone)
- **Implementation Checklist:**
  1. Implement all 10 deterministic states and timeout guards from the Master Specification:
     - `IDLE` (Barcode scan / Courier OTP → `SESSION_BUILD` or `DROP_OPEN`; Homeowner 6-digit PIN → `USER_COLLECT`)
     - `SESSION_BUILD` (4s multi-parcel batch window; `#` finishes immediately; sums `[W_min,total, W_max,total]` and total `cod_lkr`)
     - `DROP_OPEN` (Energizes `SOLENOID_PIN`; waits for hatch open → closed transition on `HATCH_REED_PIN`, with 45s open-door reminder)
     - `VERIFY_WEIGHT` (700 ms settling timer → 15-sample trimmed mean $\Delta W = W_{\text{after}} - W_{\text{before}}$ → routes to `PROOF_CAPTURE`, `MISMATCH_HOLD`, or `TAMPER_ALERT` if $\Delta W < -20\text{ g}$)
     - `PROOF_CAPTURE` (Fires PoD camera capture + 80 ms white LED flash; marks orders `CONSUMED` in `LittleFS`; logs event; routes to `COD_QR_DISPLAY` if `has_cod` else `IDLE`)
     - `COD_QR_DISPLAY` (Signs `{box_id, batch_ref, cod_lkr, delta_w_g, ts, nonce}` with `HMAC-SHA256`; draws high-contrast **Scannable COD Payment QR** + `"VERIFIED! Scan QR: 12,500 LKR"` + green RGB ring; exits on `COD_PAID`, `#` key, or 60s timeout)
     - `MISMATCH_HOLD` (**Suppresses COD QR**; Red RGB ring; `"WEIGHT MISMATCH — PAYMENT HELD"`; awaits `REMOTE_COD_OVERRIDE`, `REMOTE_REOPEN`, or 60s dispute timeout)
     - `USER_COLLECT` (Unlocks hatch for homeowner; upon hatch closure + weight $\approx 0\text{ g}$, resets box occupancy to `AVAILABLE` → `IDLE`)
     - `TAMPER_ALERT` (Fires `SIREN_PIN` + Red flashing ring + PoD evidence capture on `MPU6050` shock, parcel theft $\Delta W < 0$, or 5 failed PINs)
- **User Verification Gate (Major Milestone — Full Offline Digital Twin Complete!):**
  - **Test A (Multi-Parcel + COD Happy Path):** Inject `DEX-LK-884102` then `DEX-LK-884199`, press `#`, open hatch, set weight slider to `1310g`, close hatch → Flash LED pulses, RGB turns Green, QR appears on Wokwi screen, and **scanning your laptop screen with your smartphone camera decodes the signed `/pay/claim?...` URL!**
  - **Test B (Replay Attack Blocked):** Scan `DEX-LK-884199` again → rejected (`ALREADY CONSUMED`).
  - **Test C (Empty-Box Fraud Blocked):** Seed new COD order, drop `200g` instead of `1000g` → enters `MISMATCH_HOLD`, Red ring, **no QR displayed**.
  - **Test D (Homeowner PIN Collection):** Type `258036#` → hatch unlocks, set weight slider back to `0g`, close hatch → box returns to `AVAILABLE`.
- **Prompt to Trigger:** `"Proceed to EP-04"`

---

### EP-05: Cloud Backend API, PostgreSQL Schema & MQTT Broker Stack (`backend/`)
- **Status:** `[x] COMPLETED`
- **Dependencies:** `EP-04`
- **Objective:** Stand up the multi-tenant backend server, PostgreSQL database, and MQTT broker so boxes, orders, PoD photos, telemetry, and payment states persist cleanly.
- **Files to Create:**
  - `backend/docker-compose.yml` (PostgreSQL 16 + Eclipse Mosquitto broker + FastAPI backend service; also supports running FastAPI + SQLite/Postgres natively without Docker if preferred!)
  - `backend/mosquitto/mosquitto.conf`
  - `backend/app/models.py` (`Complex`, `Box`, `Homeowner`, `Order`, `DeliveryEvent`, `CodPaymentClaim`, `TelemetryLog`)
  - `backend/app/mqtt_worker.py` (subscribes to `fleet/+/box/+/telemetry` and `/events`; deduplicates QoS 1 events by `event_uuid`; publishes `/cmd` downlinks)
  - `backend/app/routes/orders.py`, `boxes.py`, `media.py` (REST APIs + local/S3-compatible presigned PoD JPEG upload & serving)
  - `backend/app/main.py` & `backend/requirements.txt`
- **User Verification Gate:**
  - Start backend (`docker compose up` or `uvicorn app.main:app`), open `http://localhost:8000/docs`, create a test order via API, and see the backend publish `SYNC_ORDERS` to the MQTT broker.
- **Prompt to Trigger:** `"Proceed to EP-05"`

---

### EP-06: Scannable QR Payment-on-Delivery Verification & Digital Escrow Receipt Flow (`/pay/claim`)
- **Status:** `[x] COMPLETED`
- **Dependencies:** `EP-04`, `EP-05`
- **Objective:** Build the cryptographic QR verification endpoint and mobile-friendly courier settlement web page so scanning the Wokwi/physical box display with a real smartphone completes the Payment-on-Delivery loop end-to-end.
- **Files to Create / Update:**
  - `backend/app/crypto_verify.py` (recomputes `HMAC-SHA256` using Box #14's provisioned secret key over `b|o|a|w|t|n` in constant time)
  - `backend/app/routes/pay_claim.py` (`GET /pay/claim` mobile courier verification & settlement page + `POST /pay/claim/settle` instant LankaQR / pre-authorized escrow release)
- **Implementation Checklist:**
  1. Validate signature `s`, check `nonce` against replay table (preventing double-payout if a courier screenshots and re-scans a QR!), and verify delta-weight metadata.
  2. Settle the pre-authorized COD escrow ledger entry (`ESCROW_HELD` → `SETTLED_TO_COURIER`), render a crisp mobile **Verified Digital COD Payout Receipt** (Order ID, Box #14, Verified $\Delta W = 1,310\text{ g}$, Amount `12,500.00 LKR`, Settlement Ref, Timestamp), and publish `{"action": "COD_PAID"}` over MQTT to Box #14.
  3. Automatically detect the computer's LAN IP (e.g., `192.168.x.x:8000`) so a real smartphone on the same Wi-Fi (or via tunnel) opens the live page right when scanning the Wokwi TFT screen!
- **User Verification Gate:**
  - Complete a COD drop in Wokwi → point your real phone camera at the Wokwi TFT QR code → tap the link on your phone → phone shows the green **12,500 LKR Verified Settlement Receipt**, and re-scanning the same QR shows `"Already Settled (Replay Protected)"`.
- **Prompt to Trigger:** `"Proceed to EP-06"`

---

### EP-07: Wokwi Wi-Fi Cloud Sync, Offline Store-and-Forward Flush & Dual-Core FreeRTOS Pinning
- **Status:** `[x] COMPLETED`
- **Dependencies:** `EP-05`, `EP-06`
- **Objective:** Connect the Wokwi `ESP32-S3` over virtual Wi-Fi (`Wokwi-GUEST`) to your live MQTT broker and FastAPI backend, partitioning real-time FSM/metrology on **Core 1** and networking/uploads on **Core 0**.
- **Files to Create / Update:**
  - `firmware/include/net_manager.h` & `src/net_manager.cpp` (Wi-Fi state machine, `PubSubClient` / `AsyncMqttClient` MQTTS client, `HTTPClient` PoD JPEG uploader)
  - `firmware/src/main.cpp` (`xTaskCreatePinnedToCore` — `TaskCore1_FSM` at priority 3 on Core 1; `TaskCore0_Net` at priority 1 on Core 0 communicating via lock-free FreeRTOS queues)
- **Implementation Checklist:**
  1. Handle all 5 downlink commands (`SYNC_ORDERS`, `SET_PIN_HASH`, `REMOTE_UNLOCK`, `REMOTE_COD_OVERRIDE`, `COD_PAID` auto-dismissing the QR screen as soon as the courier settles on their phone!).
  2. Add a serial/UI **Simulated Power-Cut / Wi-Fi Outage Toggle** (`WIFI OFF` / `WIFI ON`) so you can test offline store-and-forward flushing deterministically in Wokwi.
- **User Verification Gate:**
  - Toggle `WIFI OFF` in Wokwi → perform COD delivery → scan offline QR on phone (settles immediately on backend!) → toggle `WIFI ON` in Wokwi → watch `LittleFS` automatically upload the buffered PoD JPEG and flush `BATCH_DELIVERY` + `COD_QR_ISSUED` to PostgreSQL with zero duplicate records.
- **Prompt to Trigger:** `"Proceed to EP-07"`

---

### EP-08: Homeowner Web/PWA App (`frontend/` — Resident Portal)
- **Status:** `[x] COMPLETED`
- **Dependencies:** `EP-07`
- **Objective:** Build a sleek, mobile-responsive Homeowner Web/PWA App for managing Daraz orders, pre-authorizing Digital COD, managing the 6-digit User-Known PIN, viewing internal PoD photos, and handling weight-mismatch overrides.
- **Files to Create:**
  - `frontend/` (React/Vite or clean modern SPA served by FastAPI for zero-hassle single-command startup)
  - Homeowner Views:
    1. **Add Order & Weight Presets:** Paste Daraz tracking ID (`DEX-LK-...`), choose preset (*Small Electronics 150–400g*, *Apparel 200–600g*, *Peripherals 900–1350g*, *Custom*) with auto tolerance preview, and toggle **Pre-Authorize Digital COD (LankaQR Escrow)**.
    2. **Box Access & PIN Security:** Set/rotate 6-digit **User-Known PIN** (pushes salted hash to Box #14), generate One-Time Delivery PINs for non-barcoded local riders, or tap *Remote Unlock*.
    3. **Live Delivery Feed & Fraud Override Modal:** Real-time WebSocket/SSE feed showing PoD photo, measured $\Delta W$ vs. expected window, and digital COD receipt—plus a flashing red **Weight Mismatch Alert Banner** with **Reject Delivery** and **Approve & Show COD QR on Box (`REMOTE_COD_OVERRIDE`)** buttons.
- **User Verification Gate:**
  - Add a new COD order in the Homeowner Web App → immediately appears in Wokwi `LittleFS` → drop an overweight parcel in Wokwi (`MISMATCH_HOLD`, Red ring) → click **Approve & Show COD QR** in the Web App → Wokwi box immediately turns Green and displays the scannable COD Payment QR!
- **Prompt to Trigger:** `"Proceed to EP-08"`

---

### EP-09: Multi-Box Fleet Admin Dashboard & 50-Node Virtual Apartment Fleet Simulator
- **Status:** `[x] COMPLETED`
- **Dependencies:** `EP-08`
- **Objective:** Satisfy CO3060's major distributed systems & horizontal scalability learning outcomes by building the Apartment Property Manager Fleet Dashboard and driving it with 50 concurrent simulated boxes alongside Box #14.
- **Files to Create:**
  - `frontend/` (Fleet Admin Dashboard route `/admin`: live 50-box visual grid color-coded by state/fill %, battery SoC low-voltage alerts, tamper alarm feed, and complex-wide COD/delivery metrics)
  - `simulator/fleet_sim.py` (asynchronous Python `asyncio` + `aiomqtt` simulator spawning 50 virtual ESP32-S3 drop-boxes publishing realistic telemetry, deliveries, battery discharge/recovery, and occasional mismatch/tamper events)
- **User Verification Gate:**
  - Run `python simulator/fleet_sim.py --boxes 50` while operating Box #14 in Wokwi → verify smooth real-time updates across all 51 boxes on `/admin` with zero broker lag.
- **Prompt to Trigger:** `"Proceed to EP-09"`

---

### EP-10: Physical Hardware HAL Swap (`OV2640` DVP + `VL53L0X` + `ST7789`) & 5 Benchtop Stress Tests
- **Status:** `[x] COMPLETED`
- **Dependencies:** `EP-09` (Software & Simulation 100% Proven; Physical Components Purchased)
- **Objective:** Transition seamlessly from Wokwi to the physical `ESP32-S3-WROOM-1 CAM (N16R8)` on your workbench using 5 isolated hardware bring-up tests before switching `#define WOKWI_SIM 0` on the production firmware.
- **Files to Create / Update:**
  - `hardware/01_ov2640_dvp_psram_test/` (verifies 8 MB Octal PSRAM, `<80 ms` DVP JPEG capture, `PWDN` `<1 mA` sleep, and white flash MOSFET)
  - `hardware/02_shared_i2c_scanner/` (verifies `PCF8574 0x20`, `VL53L0X 0x29`, `OV2640 0x30`, and `MPU6050 0x68` on `GPIO 1/2`)
  - `hardware/03_st7789_qr_scan_test/` (verifies `240×320` IPS SPI2 wiring and real phone QR scan speed under bright light)
  - `hardware/04_gm65_uart1_test/` (verifies `GPIO 43/44` Auto-Induction barcode reading on real Daraz labels)
  - `hardware/05_hx711_cal_and_50cycle_ups_stress/` (computes real load-cell `CALIBRATION_FACTOR` on scrap-wood cantilever jig and runs 50 solenoid + flash cycles while testing AC mains unplugging on the `3S 18650` UPS)
  - `firmware/platformio.ini` (add `[env:esp32s3_hardware]` build target with `-D WOKWI_SIM=0` enabling real `esp_camera`, `Adafruit_VL53L0X`, `PCF8574`, and `ST7789` drivers)
- **User Verification Gate (Ready for Final `380 × 320 × 240 mm` Enclosure!):**
  - All 5 benchtop unit tests pass with zero brownout resets → flash `[env:esp32s3_hardware]` → complete the full end-to-end physical delivery + real PoD camera upload + IPS QR phone payment + PIN unlock on the bench → proceed to cardboard mock-up and laser-cut case assembly!
- **Prompt to Trigger:** `"Proceed to EP-10"`
