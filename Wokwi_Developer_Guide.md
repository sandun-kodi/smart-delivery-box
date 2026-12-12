# Smart Parcel Drop-Box — Wokwi Developer Setup & Testing Guide

> **Living Team Document:** This guide explains how any team member can clone/open the project, run the **Wokwi ESP32-S3 simulation**, understand **what is real firmware vs. what is mocked hardware**, and verify each Execution Plan (**EP**) step by step.  
> *(Currently covers up to **EP-01**. A new section is appended after each EP is completed.)*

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

> **Zero-Install Browser Fallback (Optional):** If a teammate wants a quick look without installing PlatformIO locally, open https://wokwi.com/projects/new/esp32-s3, paste [`firmware/wokwi_browser_ready/sketch.ino`](firmware/wokwi_browser_ready/sketch.ino) into `sketch.ino`, paste [`firmware/diagram.json`](firmware/diagram.json) into `diagram.json`, add `Adafruit ILI9341` + `Adafruit NeoPixel` in `Library Manager`, and press **Play `▶`**.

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

*(Next sections — `EP-02` onward — will be added here as each EP is implemented.)*
