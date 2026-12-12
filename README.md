# Smart Delivery Box (CO3060 / 3YP Cyber-Physical System)

**University of Peradeniya — Department of Computer Engineering (CO3060 Computer Systems Design Project)**

An offline-first, tamper-resistant **Smart Parcel Drop-Box** powered by a single **`ESP32-S3-CAM (N16R8)`**, featuring:
- **1D/2D Barcode Courier Authentication** (`GM65` optical scanner + offline `LittleFS` cache)
- **Metrological Fraud Detection** (`10 kg` floating load cell + `HX711` relative delta-weight $\Delta W$ verification)
- **Internal Proof-of-Delivery Photography** (direct DVP `OV2640` camera + white LED flash)
- **Scannable QR Payment-on-Delivery (Digital COD)** (`HMAC-SHA256` cryptographically signed QR rendered on the front `2.0"` color screen *only* after door closure and weight verification pass)
- **User-Known PIN Access** (`4×4` weather-sealed tactile keypad + salted `SHA-256` verification, replacing RFID keycards)

![Smart Parcel Drop-Box 4-View Architecture](Smart_Parcel_DropBox_Updated.png)

---

## Repository Guide

| File / Folder | Description |
| :--- | :--- |
| **[`Wokwi_Developer_Guide.md`](Wokwi_Developer_Guide.md)** | **Start Here for Developers:** Step-by-step Wokwi simulator setup, what is real vs. mocked, and test checklists after each EP. |
| **[`Agent_Execution_Plans.md`](Agent_Execution_Plans.md)** | Ordered implementation roadmap (`EP-01` through `EP-10`), frozen `ESP32-S3` GPIO pin map, and MQTT/QR contracts. |
| **[`Project_Execution_Plan.pdf`](Project_Execution_Plan.pdf)** | 12-week 7-phase engineering & de-risking plan (Wokwi → Cloud Loop → Benchtop Bring-Up → 12V UPS Test → Final Case). |
| **[`Idea.pdf`](Idea.pdf)** | Full Cyber-Physical System Master Specification, Deterministic 10-State FSM, BOM (`~38,000 LKR`), and End-to-End Scenario. |
| **[`firmware/`](firmware/)** | PlatformIO + Wokwi `ESP32-S3` firmware project (`diagram.json`, `platformio.ini`, `include/pins.h`, `src/main.cpp`). |
