# Smart Parcel Drop-Box — Physical Hardware Benchtop Bring-Up (`EP-10`)

Before building the final `380 × 320 × 240 mm` wall-mounted enclosure, run these **5 isolated benchtop unit tests** on your physical `ESP32-S3-WROOM-1 CAM (N16R8)` to verify every sensor, bus, and power rail individually.

## Benchtop Test Order & Pass Criteria

| # | Sketch Folder | What It Verifies | Pass Criteria |
| :-: | :--- | :--- | :--- |
| **1** | `01_ov2640_dvp_psram_test/` | 8 MB Octal PSRAM + OV2640 DVP + White Flash MOSFET (`GPIO 41`) | `psramFound() == true`, valid `SVGA` JPEG (`FFD8...FFD9`) captured in `< 80 ms` |
| **2** | `02_shared_i2c_scanner/` | Shared `I2C0` bus (`GPIO 1 SDA / GPIO 2 SCL` @ `400 kHz`) | Detects `0x20` (`PCF8574`), `0x29` (`VL53L0X`), `0x68` (`MPU6050`), and `0x30` (`OV2640`) |
| **3** | `03_st7789_qr_scan_test/` | 2.0" `ST7789` IPS Display (`SPI2`: `21/14/47/48`) + Signed COD QR | Real smartphone decodes the `/pay/claim` URL in `< 1 s` under bright room light |
| **4** | `04_gm65_uart1_test/` | `GM65` Auto-Induction Barcode Scanner (`UART1`: `TX 43 / RX 44`) | Prints real Daraz shipping label tracking IDs cleanly with confirmation beep |
| **5** | `05_hx711_cal_and_50cycle_ups_stress/` | `HX711` 10 kg Load-Cell Calibration + 50-Cycle Solenoid/UPS Stress | Outputs real `CALIBRATION_FACTOR` and completes 50 lock+flash cycles with **zero** brownout resets when unplugging AC mains |

## Flashing Production Hardware Firmware

Once all 5 benchtop tests pass, flash the main firmware using the hardware PlatformIO target (`-D WOKWI_SIM=0`):

```powershell
cd firmware
pio run -e esp32s3_hardware -t upload
pio device monitor -b 115200
```
