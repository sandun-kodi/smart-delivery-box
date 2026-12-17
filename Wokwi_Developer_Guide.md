# Smart Parcel Drop-Box — Wokwi Developer Setup & Testing Guide

> **Living Team Document:** This guide explains how any team member can clone/open the project, run the **Wokwi ESP32-S3 simulation**, understand **what is real firmware vs. what is mocked hardware**, and verify each Execution Plan (**EP**) step by step.  
> *(Currently covers up to **EP-02**. A new section is appended after each EP is completed.)*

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

*(Next sections — `EP-03` onward — will be added here as each EP is implemented.)*
