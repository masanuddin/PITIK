# PITIK — Paper v1.2 notes (archived)

> **Archived document (10 July 2026).** It describes the system as prepared for the earlier ICIC Express Letters paper.
> Folder names in this document (`esp32_pitik_paper/`, `esp32_pitik_v9/`, `PITIK_firmware_v1.2/`) are no longer in the repository.
> The firmware evaluated in the current paper is in `firmware/paper_v1.6-nx/`; see the main `README.md`.

**ESP32 & Firebase-based IoT climate-control system for quail houses**

> Status at the time: **READY FOR TESTING** — all 6 paper experiments ready to run.
> THI thresholds were unified to the paper values (75/80) in the firmware, Flutter and Firebase.

---

## 1. Project Identity

| Aspect | Detail |
|-------|--------|
| **Name** | PITIK — IoT-Based Intelligent Climate Control for Quail Farming |
| **Target paper** | ICIC Express Letters (ICIC-EL) |
| **Institution** | BINUS University, Jakarta |
| **Developers** | Ricky Rudiansyah (Flutter), Marcellino Asanuddin (ESP32/IoT) |
| **Supervisor** | Prof. Dr. Ir. Widodo Budiharto |
| **Version at the time** | Paper v1.2 (2026-07-10) |
| **License** | MIT |

---

## 2. System Architecture

```
┌─────────────────┐     Firebase RTDB      ┌─────────────────┐
│   ESP32         │◄──────────────────────►│  Flutter App    │
│                 │  /sensor_data (write)  │  (Android/iOS)  │
│  ● DHT22        │  /controls   (stream)  │                 │
│  ● MQ-135       │  /history    (write)   │  ● Dashboard    │
│  ● Relay Fan    │  /heartbeat  (write)   │  ● History+CSV  │
│  ● Relay Pump   │  /system_log (write)   │  ● Control      │
│  ● Nextion LCD  │  /control_log(write)   │  ● Settings     │
│  ● RTC DS1307   │  /sync_log   (write)   │                 │
└─────────────────┘                        └─────────────────┘
```

**Data flow:**
- The ESP32 reads the DHT22 and MQ135 → sends to `/sensor_data` every 5 seconds (smart send: only when a value changes by at least a threshold)
- The ESP32 streams `/controls` in real time → reads fan/pump/feed/auto_mode/threshold commands
- The ESP32 writes `/history/{YYYY-MM-DD}/{HH:MM}` every 5 minutes (epoch and format validated)
- Flutter reads `/sensor_data` and `/controls` via streams → updates the UI in real time
- Flutter writes commands to `/controls` → the ESP32 receives them via the stream callback

---

## 3. Hardware

| Component | ESP32 pin | Function |
|----------|-----------|--------|
| DHT22 | GPIO 4 | Temperature (°C) & humidity (%) |
| MQ-135 | GPIO 33 (ADC) | Ammonia gas NH₃ (indicative, linear mapping) |
| Fan relay | GPIO 26 | Fan (active-LOW: LOW = ON) |
| Pump relay | GPIO 27 | Misting pump (active-LOW) |
| Nextion LCD | RX 16, TX 17 | Display & local control (9600 baud) |
| RTC DS1307 | I2C (SDA 21, SCL 22) | Backup clock (optional — NTP primary) |

---

## 4. Software Stack

| Layer | Technology | Version |
|-------|-----------|-------|
| **Firmware** | Arduino C++ (ESP32) | Core **2.0.17** (REQUIRED, not 3.x) |
| **Mobile** | Flutter (Dart) | 3.x / Dart 3.11 |
| **Database** | Firebase Realtime Database | `asia-southeast1` |
| **Auth** | Firebase Phone Auth (OTP) | +62 Indonesia |
| **Charts** | fl_chart | 1.2.0 |
| **Persistence** | SharedPreferences | 2.x |

**ESP32 libraries (Arduino Library Manager):**
| Library | Author |
|---------|--------|
| Firebase ESP32 Client | Mobizt |
| DHT sensor library | Adafruit |
| RTClib | Adafruit |

> **WHY core 2.0.17:** Firebase_ESP_Client (Mobizt) is not compatible with ESP32 Arduino Core 3.x (BearSSL linker error).

---

## 5. THI Formula & Thresholds (IMPORTANT)

### 5.1 THI formula (Fahrenheit scale — as in the quail literature)

```cpp
THI = (1.8 × T + 32) - (0.55 - 0.0055 × RH) × (1.8 × T - 26)
```

- **T** = temperature (°C)
- **RH** = relative humidity (%)
- Result: range **70–90** for tropical quail-house conditions

### 5.2 Automatic climate-control thresholds

| Parameter | Value | Firebase path | Meaning |
|-----------|-------|---------------|------|
| `thiNormalMax` | **75.0** | `/controls/thi_normal` | THI ≥ 75 → Fan ON |
| `thiDangerMax` | **80.0** | `/controls/thi_danger` | THI ≥ 80 → Fan + Pump ON |

### 5.3 Hysteresis (anti-flapping)

| Transition | Condition |
|----------|---------|
| Fan OFF → ON | THI ≥ `thiNormalMax` (75) |
| Fan ON → OFF | THI ≤ `thiNormalMax - 2` (73) |
| Pump OFF → ON | THI ≥ `thiDangerMax` (80) |
| Pump ON → OFF | THI ≤ `thiDangerMax - 3` (77) |

### 5.4 Threshold synchronisation flow

```
1. Flutter Settings screen: sliders thiNormal=75, thiDanger=80
2. User taps "Sync to ESP32" → PUT /controls/thi_normal=75, /controls/thi_danger=80
3. ESP32 streamCallback receives the update → thiNormalMax=75.0, thiDangerMax=80.0
4. autoClimateControl() uses the new values immediately (no restart)
```

> **NOTE:** The Flutter default thresholds (settings_screen.dart) were unified to 75/80 for Paper v1.2.
> There was a bug before: Flutter defaulted to 72/78 while the paper required 75/80. **Fixed on 10 Jul 2026.**

---

## 6. Firebase RTDB Structure

### Nodes written by the ESP32:

```
/sensor_data            ← updateNode (fixed path, smart send)
{
  temperature, humidity, ammonia, thi,
  relay_fan, relay_pump, online,
  timestamp (UTC epoch), hour, minute, device_id, seq
}

/history/YYYY-MM-DD/HH:MM  ← setJSON (once per 5 minutes)
{ t, h, a, thi, f, p, ts }

/heartbeat              ← updateNode (once per minute)
{ uptime_s, wifi_rssi, free_heap, epoch }

/connection_status      ← updateNode (Wi-Fi transitions)
{ status, downtime_s, disconnect_count, epoch, wifi_rssi }

/system_log             ← push (once per boot)
{ reset_reason, boot_epoch }

/control_log            ← push (automatic-climate transitions)
{ event, thi, fan, pump, epoch }

/sync_log/0 .. /sync_log/9   ← setJSON (10-entry ring buffer)
{ dir, epoch, uptime_ms }

/test_log               ← push (only when test_mode=true; flag set manually in the Firebase Console)
{ feature, result, detail, epoch }
```

### Node read by the ESP32 via stream:

```
/controls
{
  fan: bool, pump: bool, feed_now: bool,
  auto_mode: bool,
  thi_normal: 75,    ← fan ON threshold
  thi_danger: 80     ← pump ON threshold
}
```

### Nodes written by Flutter:

```
/controls/fan, /controls/pump        (actuator commands)
/controls/feed_now                   (feed trigger)
/controls/auto_mode                  (automatic climate toggle)
/controls/thi_normal, thi_danger     (threshold sync)
/controls/fan_sent_at                (Flutter → ESP32 timestamp, separate path)
/controls/pump_sent_at               (Flutter → ESP32 timestamp, separate path)
```

---

## 7. Setup Guide (at the time)

### 7.1 ESP32 firmware

1. Open Arduino IDE → Board Manager → install **ESP32 2.0.17**
2. Install the libraries via Library Manager:
   - Firebase ESP32 Client (Mobizt)
   - DHT sensor library (Adafruit)
   - RTClib (Adafruit)
3. Open `esp32_pitik_paper/esp32_pitik_paper.ino`
4. Adjust the configuration:
   ```cpp
   #define WIFI_SSID     "your-wifi-ssid"
   #define WIFI_PASSWORD "your-wifi-password"
   #define DEVICE_ID     "ESP32-01"
   ```
5. Upload to the ESP32 → open the Serial Monitor (115200 baud)
6. Check for the log line: `PITIK Paper v1.2 Ready!`

### 7.2 Flutter app

```bash
flutter pub get
flutter run
```

Firebase was already configured in `lib/firebase_options.dart` and `android/app/google-services.json`.

### 7.3 Firebase database

Default rules at the time (`public` for testing):
```json
{
  "rules": {
    ".read": true,
    ".write": true
  }
}
```

---

## 8. The 6 Paper Experiments (as planned at the time)

| # | Experiment | Firebase node | Method | Duration |
|---|-----------|---------------|------|--------|
| **E1** | Functional validation | `test_log` | Set test_mode=true manually in the Console → run all features → count pass/fail | ~1 h |
| **E2** | Sensor accuracy | `sensor_data` + `history` | Compare the DHT22 with a reference thermometer → export CSV → compute MAE/MAPE/RMSE | ~2 h |
| **E3** | Automatic climate control | `control_log` | auto_mode=ON → heat the DHT22 → observe fan/pump transitions | ~1 h |
| **E4** | Communication reliability | `connection_status` + `heartbeat` | Turn off Wi-Fi → record downtime → observe reconnection | ~30 min |
| **E5** | Dual-interface sync | `sync_log` + `fan_sent_at` | Send commands from Flutter and Nextion → measure the delay between interfaces | ~1 h |
| **E6** | Long-term stability | `system_log` + `heartbeat` | Run for 3–7 days → check uptime, restarts, memory | 3–7 days |

The protocols actually used in the revised paper (Session 2, November 2026) differ from this plan; see the paper and `data/session2/`.

---

## 9. Pinout

```
ESP32 Dev Module
┌──────────────────────────────────────────┐
│                                          │
│  GPIO 4   ─── DHT22 (DATA)               │
│  GPIO 33  ─── MQ-135 (AOUT)              │
│  GPIO 26  ─── Fan relay   (active-LOW)   │
│  GPIO 27  ─── Pump relay  (active-LOW)   │
│  GPIO 16  ─── Nextion RX                 │
│  GPIO 17  ─── Nextion TX                 │
│  SDA 21   ─── RTC DS1307 SDA             │
│  SCL 22   ─── RTC DS1307 SCL             │
│  5V       ─── DHT22 VCC, MQ-135 VCC      │
│  GND      ─── Common ground              │
│                                          │
└──────────────────────────────────────────┘
```

---

## 10. Brand Colours (at the time)

| Name | Hex | Use |
|------|-----|----------|
| Normal Green | `#34C759` | THI normal, online status, success |
| Warning Orange | `#FF9500` | THI warning |
| Danger Red | `#FF3B30` | THI danger, error, logout |
| Primary Blue | `#007AFF` | iOS accent, primary buttons |
| Background | `#F5F5F7` | Light grey background |
| Text Primary | `#1D1D1F` | Main text |
| Text Secondary | `#8E8E93` | Labels, grey text |

---

## 11. Known Issues & Limitations (at the time)

| # | Issue | Impact | Status |
|---|-------|--------|--------|
| 1 | MQ-135 linear mapping (`map(0,4095,0,100)`), not a calibration curve | NH₃ indicative, not absolute | Accepted — noted in the paper |
| 2 | No relay feedback pin | Actuator response time not precise | Accepted — assumed < 10 ms |
| 3 | ESP32 ↔ Flutter clock skew | Sync latency approximate | Accepted — noted in the paper |
| 4 | Self-write echo flag assumes FIFO | Possible misattribution with concurrent commands | Accepted — low command volume |
| 5 | ESP32 must use core 2.0.17 (not 3.x) | Latest core cannot be used | Mobizt library limitation |
| 6 | Nextion .HMI file not in the repository | Component names cannot be verified | Adjusted manually |

---

## 12. Changelog

### Paper v1.2 (10 Jul 2026) — Threshold fix

| Component | Change |
|-----------|-----------|
| **Flutter** | Default `thiNormal` 72.0 → **75.0**, `thiDanger` 78.0 → **80.0** in 3 places (`settings_screen.dart`: initialisation, SharedPreferences fallback, Reset button) |
| **Firebase** | `/controls/thi_normal` 72 → **75**, `/controls/thi_danger` 78 → **80** (via REST API PUT, stored as numbers) |
| **Firmware** | Defaults `thiNormalMax=75.0`, `thiDangerMax=80.0` already correct since v1.1 — unchanged |
| **Paper** | Threshold Table 2: 75/80 — following the literature (Eltarabany, 2016) |

### Paper v1.1 (26 Jun 2026) — Full instrumentation

- NTP primary + RTC fallback + system time seeding
- THI-based automatic climate control with hysteresis
- 6 logging nodes: test_log, connection_status, system_log, sync_log, control_log, heartbeat
- Flutter: autoMode toggle, CSV export, threshold sync
- Real-time `/controls` stream (not polling)
- Watchdog + exponential backoff
- Date/hour format validation in saveHistory()

---

## 13. Team

| Name | Role |
|------|------|
| **Ricky Rudiansyah** | Mobile developer (Flutter, Firebase) |
| **Marcellino Asanuddin** | IoT & hardware engineer (ESP32, sensors) |
| **Prof. Dr. Ir. Widodo Budiharto** | Supervisor |
