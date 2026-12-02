<div align="center">
  <img src="assets/images/pitik.png" alt="PITIK Logo" width="120"/>

  # PITIK

  **IoT Monitoring and Climate-Control System for Quail Farming**

  [![Flutter](https://img.shields.io/badge/Flutter-3.x-02569B?style=flat-square&logo=flutter)](https://flutter.dev)
  [![Firebase](https://img.shields.io/badge/Firebase-Realtime%20DB-FFCA28?style=flat-square&logo=firebase)](https://firebase.google.com)
  [![ESP32](https://img.shields.io/badge/ESP32-IoT%20Hardware-E7352C?style=flat-square&logo=espressif)](https://www.espressif.com)
  [![Dart](https://img.shields.io/badge/Dart-3.11-0175C2?style=flat-square&logo=dart)](https://dart.dev)
  [![License](https://img.shields.io/badge/License-MIT-green?style=flat-square)](LICENSE)

  *Monitor temperature, humidity and air quality in a quail house in real time, and control the fan, pump and feeder from anywhere.*

</div>

---

## About

PITIK is an ESP32-based climate-control system for quail farming. A DHT22 sensor and an ammonia gas sensor feed a Temperature Humidity Index (THI) controller that switches a fan and an evaporative-cooling pump. The system can be operated from two interfaces: a Flutter mobile app (through Firebase Realtime Database) and a Nextion touch panel at the cage, which keeps working without internet.

The project was earlier named **SmartQuail**; some file and firmware names keep that name.

This repository contains:

- the **Flutter app** (`lib/`, `test/`, platform folders),
- the **ESP32 firmware**, both the current production build and the build used in the research paper (`firmware/`),
- the **experiment data and analysis scripts** behind the paper (`data/`, `analysis/`).

---

## Research paper and reproducibility

This repository accompanies:

> R. Rudiansyah, M. Asanuddin, J. V. Moniaga and W. Budiharto, "PITIK: Pilot Engineering Validation of a Dual-Interface ESP32 IoT Climate-Control System for Quail Farming with Species-Specific THI Thresholds", manuscript PAPER024015-1 (under revision).

The paper reports the firmware **v1.6-nx** prototype (classic ESP32, DHT22, MQ135, relay fan and pump, Nextion NX4827T043). It is a different hardware and firmware generation from the current production build (v8.4.2 on ESP32-S3). The exact paper version is preserved in the tag `v1.6-nx-paper`.

| Path | Contents | Paper reference |
|---|---|---|
| `firmware/paper_v1.6-nx/SmartQuail_v1.6-nx4827/` | Firmware v1.6-nx used in all Session 2 tests (Arduino-ESP32 core 2.0.17, Firebase_ESP_Client by Mobizt). The source is kept byte-identical to the flashed build. | Section 2.2, Algorithm 1, Tables 2–3 |
| `data/session1/` | Session 1 records (10 July 2026), including E2 sensor accuracy: 46 paired DHT22 / reference readings | Section 3.3, Table 7 |
| `data/session2/` | Session 2 records (20–27 November 2026): E1, E1b, E3, E4, E5, E6 and the change log | Sections 3.2–3.7, Tables 6, 8–11, A1–A2 |
| `data/firebase_export/` | Raw Firebase logs: `control_log`, `system_log`, `heartbeat_log`, `sync_log2`, `history` | Tables 8, 11, A2 |
| `analysis/reproduce_stats.py` | Recomputes every statistic in the paper and redraws Figs. 6–7 from the data files | Sections 3.1–3.7 |

### Reproducing the results

```bash
pip install -r analysis/requirements.txt
python analysis/reproduce_stats.py \
  --s1 data/session1/SmartQuail_Data_Template_pew1.xlsx \
  --s2 data/session2/Pencatatan_Eksperimen_SmartQuail_Sesi_2.xlsx \
  --out analysis/output
```

The script prints the values reported in the paper and writes Fig. 6 and Fig. 7 to `analysis/output/`. The only random element is a fixed seed used to spread the dots in Fig. 6.

### Building the paper firmware

1. Copy `firmware/paper_v1.6-nx/SmartQuail_v1.6-nx4827/secrets.example.h` to `secrets.h` in the same folder and fill in your Wi-Fi and Firebase values.
2. In Arduino IDE, install **ESP32 core 2.0.17** (Firebase_ESP_Client does not build on core 3.x), the libraries *Firebase Arduino Client Library for ESP8266 and ESP32* (Mobizt), *DHT sensor library* and *RTClib* (Adafruit), select **ESP32 Dev Module**, and upload.

Paper prototype wiring:

| Component | ESP32 pin | Notes |
|---|---|---|
| DHT22 | GPIO 4 | Temperature and relative humidity |
| MQ135 | GPIO 33 (ADC) | Ammonia indicator; linear ADC mapping, not calibrated ppm |
| Fan relay | GPIO 26 | Active-LOW |
| Pump relay | GPIO 27 | Active-LOW |
| Nextion NX4827T043 | GPIO 16 (RX), GPIO 17 (TX) | Serial2, 9600 baud |
| RTC DS1307 | SDA 21, SCL 22 | Fallback clock; NTP is primary |

THI and control rule used in the paper:

```
THI = (1.8·T + 32) − (0.55 − 0.0055·RH) · (1.8·T − 26)        T in °C, RH in %
Fan:  ON at THI ≥ 75, OFF at THI ≤ 73
Pump: ON at THI ≥ 80, OFF at THI ≤ 77        (checked every 5 s)
```

---

## Current system (production build)

```
 DHT22 (temperature/RH) · MQ-137 (ammonia, ADC) · Nextion touch panel
 Fan relay (GPIO47) · Pump relay (GPIO21) · Feeder servo (GPIO5)
                         │
                 ESP32-S3 — firmware v8.4.2
                         │  HTTPS (Firebase_ESP_Client, Mobizt 4.4.17)
         Firebase Realtime Database (asia-southeast1)
                         │  realtime listener (firebase_database)
                 PITIK Flutter app (this repository)
                         │
         Firebase Auth: phone number (OTP) or guest (anonymous)
```

Key rules:

- **The firmware defines the data contract.** The app adapts to the firmware, not the other way round.
- The **Nextion** panel can control the fan, pump and feeder **without internet**; the ESP32 syncs those changes to `/controls`, and the app always follows `/controls` in real time.
- The app **writes only to `/controls`**. `/sensor_data`, `/history` and `/control_log` are written only by the ESP32. This rule is enforced by `test/architecture_test.dart`.
- Dates and times use **WIB (UTC+7)**; `timestamp`, `ts` and `epoch` are UTC epoch seconds.

### App features

- **Dashboard:** live temperature, humidity, THI and MQ-137 reading (raw ADC, labelled "not calibrated"), device online/offline status, THI level (Normal / Warning / Danger) using thresholds from `/controls`, fan, pump and feeder status, and a reconnect button.
- **History:** 1 h / 24 h / 7 d / 30 d charts for temperature, humidity, THI and MQ-137, tap-to-read values, summary statistics and CSV copy.
- **Control:** automatic-mode switch, fan and pump requests shown separately from the reported device state, atomic presets, and feed-now.
- **Settings:** masked phone number, device information, THI thresholds, three feeding times, and account management.
- **Guest mode:** read-only.

The app UI is in Indonesian, for the intended users.

### Running the app

Requirements: Flutter 3.44.x (Dart ≥ 3.11), Android SDK and JDK 17+, and a Firebase project with Realtime Database, Phone Authentication and Crashlytics.

```bash
flutter pub get
flutter analyze
flutter test
flutter run
```

To use your own Firebase project, run `flutterfire configure` to regenerate `lib/firebase_options.dart`, and place your `google-services.json` in `android/app/`.

A local preview with simulated data (no Firebase) is available:

```bash
flutter run -d web-server -t lib/main_preview.dart --web-hostname 127.0.0.1 --web-port 8080
```

### Firmware

| Path | Build |
|---|---|
| `firmware/pitik_v8_4_d2d4/` | **v8.4.2**, current production build (ESP32-S3) |
| `firmware/pitik_v8_4/` | v8.4.1 (D2 fix only) |
| `firmware/paper_v1.6-nx/` | v1.6-nx, the build evaluated in the paper (classic ESP32) |
| `firmware/patches/`, `firmware/tools/` | Separate patches and local Firebase-emulator validation tools |

See [`firmware/README.md`](firmware/README.md) for build instructions.

---

## Documentation

| Document | Contents |
|---|---|
| [`docs/DOCUMENTATION.md`](docs/DOCUMENTATION.md) | Full documentation of the app and firmware v8.4.2: data contract, architecture, changelog, testing, APK build, security notes |
| [`docs/CHANGES_APP_FIRMWARE_v8.4.md`](docs/CHANGES_APP_FIRMWARE_v8.4.md) | Details of the app migration to the firmware v8.4 data contract |
| [`docs/archive/`](docs/archive/) | Earlier notes from the ICIC-EL paper period (paper v1.1–v1.2); kept for reference and partly outdated |
| `PITIK_redesign/` | Design exports and visual review captures of the UI redesign |

---

## Security notes

- Never commit `secrets.h`; copy `secrets.example.h` instead.
- The Firebase client configuration in `lib/firebase_options.dart` and `android/app/google-services.json` is public by design. Database access must be restricted with Firebase Security Rules (see `docs/DOCUMENTATION.md`, section 10).

---

## Team

| Name | Role |
|---|---|
| Ricky Rudiansyah | Mobile developer (Flutter, Firebase) |
| Marcellino Asanuddin | IoT and hardware engineer (ESP32, sensors) |
| Jurike V. Moniaga | Supervisor |
| Prof. Dr. Ir. Widodo Budiharto | Supervisor |

BINUS University, Jakarta, Indonesia.

---

## License

This project is released under the [MIT License](LICENSE).
