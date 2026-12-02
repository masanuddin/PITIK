# PITIK firmware

| Folder | Version | Hardware | Status |
|---|---|---|---|
| `pitik_v8_4_d2d4/` | **v8.4.2** (v8.4 + D2 + D4) | ESP32-S3, DHT22, MQ-137, fan/pump relays, feeder servo, Nextion | Current production build |
| `pitik_v8_4/` | v8.4.1 (D2 only) | same as above | Earlier candidate |
| `paper_v1.6-nx/SmartQuail_v1.6-nx4827/` | **v1.6-nx** | Classic ESP32, DHT22, MQ135, fan/pump relays, Nextion NX4827T043, DS1307 | Build evaluated in the research paper (Session 2 tests). Kept byte-identical to the flashed build. |
| `patches/` | — | — | Separate patches (D3 not approved; D4 already included in v8.4.2) |
| `tools/` | — | — | Local Firebase-emulator validation tools |

Every sketch reads its credentials from a `secrets.h` file in the sketch folder. Copy `secrets.example.h` to `secrets.h` and fill it in. `secrets.h` is ignored by git; never commit it.

## v8.4.2 (`pitik_v8_4_d2d4/`)

### Problem fixed (D2)

Flutter writes commands with `ref('controls').update({...})`. The `/controls` listener on the ESP32 receives these as a **patch** event at path `/`.
Firmware v8.4 treated ALL events at `/` as a snapshot and skipped `fan`, `pump` and `auto_mode` → fan/pump/mode commands from the app were ignored (feeding, thresholds and schedule still worked because they were not skipped).

D2: `put "/"` (initial snapshot/reconnect) still does not restore fan/pump/auto_mode (boot in Manual + relays OFF); `patch "/"` processes every key present in the payload (including the atomic fan + pump preset).

D4: changes to `relay_fan`, `relay_pump`, `auto_mode` and `sensor_ok` also trigger a `/sensor_data` send in the next send cycle.

### Build

1. Copy `secrets.example.h` → `secrets.h` in the sketch folder and fill it in. Do not commit it.
2. Arduino IDE: open `pitik_v8_4_d2d4/pitik_v8_4_d2d4.ino`, board **ESP32S3 Dev Module** → **Verify**.
   Or with the CLI:
   ```
   arduino-cli compile --fqbn esp32:esp32:esp32s3 firmware/pitik_v8_4_d2d4
   ```
   Tested with Firebase Arduino Client (mobizt) 4.4.17 and ESP32 core 3.3.12.

### Applying the separate patches (only after approval)

```
git apply firmware/patches/D3_feed_now_snapshot.patch
```

`D4_telemetry_state.patch` is relative to D2 and is already part of v8.4.2.

## v1.6-nx (`paper_v1.6-nx/`)

1. Copy `secrets.example.h` → `secrets.h` and fill in `WIFI_SSID`, `WIFI_PASSWORD`, `FIREBASE_HOST` and `FIREBASE_API_KEY`.
2. Arduino IDE with **ESP32 core 2.0.17** (Firebase_ESP_Client does not build on core 3.x), libraries *Firebase Arduino Client Library for ESP8266 and ESP32* (Mobizt), *DHT sensor library* and *RTClib* (Adafruit), board **ESP32 Dev Module**.
3. Serial log at 115200 baud; the boot banner shows `SmartQuail Paper v1.6-nx`.

Source comments in this sketch are in Indonesian and are left unchanged so that the file matches the build that was tested.
