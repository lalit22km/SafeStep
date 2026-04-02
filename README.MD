# ESP32 Fall Detection Device — MPU6050

## Overview
A two-phase fall-detection firmware for the ESP32 using an MPU6050 IMU.  
It distinguishes real falls from everyday bumps by requiring **both** a sustained high-G impact **and** a prolonged post-impact stillness period.

---

## Hardware

| Component       | ESP32 Pin |
|-----------------|-----------|
| MPU6050 SDA     | GPIO 21   |
| MPU6050 SCL     | GPIO 22   |
| MPU6050 VCC     | 3.3 V     |
| MPU6050 GND     | GND       |
| Buzzer (+)      | GPIO 25   |
| Status LED      | GPIO 2 (onboard) |
| Cancel Button   | GPIO 0 (BOOT)    |

> **Note:** The BOOT button is active-LOW with an internal pull-up. Press it during an alert to silence the alarm.

---

## Algorithm (Two-Phase)

```
Normal monitoring
      │
      ▼  |accel| > IMPACT_THRESHOLD (20 m/s²)
Phase 1 – IMPACT DETECTION
      │
      ▼  sustained for ≥ IMPACT_DURATION_MS (80 ms)
Phase 2 – STILLNESS CHECK
      │
      ▼  |accel - g| < STILLNESS_THRESHOLD (3 m/s²)
         for ≥ STILLNESS_DURATION_MS (1500 ms)
FALL CONFIRMED → Alert
```

### Why two phases?
- **Phase 1 only** → false positives from hitting a table or slamming a door.  
- **Phase 2 only** → false positives when someone lies down normally.  
- **Combined** → the device only alerts when a high-G event is followed by prolonged motionlessness.

---

## Thresholds (tunable in code)

| Constant               | Default   | Meaning |
|------------------------|-----------|---------|
| `IMPACT_THRESHOLD`     | 20 m/s²   | Acceleration magnitude that starts Phase 1 |
| `IMPACT_DURATION_MS`   | 80 ms     | How long the impact must sustain |
| `STILLNESS_THRESHOLD`  | 3 m/s²    | Max deviation from 1 g to count as "still" |
| `STILLNESS_DURATION_MS`| 1500 ms   | How long the person must be still |
| `ALERT_DURATION_MS`    | 30 000 ms | Auto-silence after 30 s |
| `SAMPLE_INTERVAL_MS`   | 10 ms     | Polling rate (100 Hz) |

---

## Required Libraries
Install via **Arduino Library Manager** or **PlatformIO**:

```
Adafruit MPU6050
Adafruit Unified Sensor
Adafruit BusIO
```

---

## Serial Monitor Output
Baud rate: **115200**

```
=== ESP32 Fall Detector ===
[OK] MPU6050 initialised.
     Accel range : ±8 g
     Impact thr  : 20.0 m/s²
     Stillness   : 3.0 m/s²  for 1500 ms
[READY] Monitoring for falls...

[   12340 ms] IMPACT START                             | |a| = 23.45 m/s²
[   12420 ms] IMPACT CONFIRMED — checking stillness    | |a| = 22.10 m/s²
!!! FALL DETECTED — ALERTING !!!
[CANCEL] Button pressed
```

---

## Extending the Project

### Wi-Fi / SMS Alert
Add inside `triggerAlert()`:
```cpp
#include <WiFi.h>
#include <HTTPClient.h>
// POST to Twilio, IFTTT webhook, Firebase, etc.
```

### GPS Location
Attach a Neo-6M GPS module on UART2 and include `TinyGPSPlus` to embed coordinates in the alert message.

### Battery + Deep Sleep
Use `esp_sleep_enable_timer_wakeup()` between samples to extend battery life dramatically; wake on MPU6050's interrupt pin for zero-idle-power operation.

### OLED Display
Wire an SSD1306 to the same I²C bus and show real-time acceleration and device state.
