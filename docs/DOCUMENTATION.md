# PITIK — Full App and Firmware Documentation

**IoT monitoring and climate-control system for quail houses**
(Flutter app + ESP32-S3 + Firebase Realtime Database)

| Item | Value |
|---|---|
| App version | `1.0.0+1` (`pubspec.yaml`) |
| ESP32 firmware | **v8.4.2** (v8.4 + D2 and D4 fixes) — `firmware/pitik_v8_4_d2d4/` |
| Firebase project | `pitik-1ad2d` — Realtime Database region **asia-southeast1** |
| Flutter / Dart | Flutter 3.44.3 (stable), Dart 3.12.2 (`sdk: ^3.11.0`) |
| Quality status | `flutter analyze`: **No issues found** · `flutter test`: **264 tests pass** |
| Field status | Tested by the project owner on an Android device (Samsung S23 Ultra) and reported to work well (6 October 2026) |
| Document date | 6 October 2026 (translated to English on 2 December 2026) |

> This is the **main documentation** for the current version. Other documents:
> - `docs/CHANGES_APP_FIRMWARE_v8.4.md` — details of the migration to firmware v8.4.
> - `firmware/README.md` — how to build each firmware version.
> - `PITIK_redesign/review/batch_1..4/README.md` — visual documentation of the redesign (captures).
> - `docs/archive/` — notes from the earlier paper period; partly outdated (see [§12](#12-older-documents)).
>
> The firmware v1.6-nx evaluated in the research paper is a separate, earlier hardware generation; see the main `README.md`.

---

## Contents

1. [System Overview](#1-system-overview)
2. [Current App Features](#2-current-app-features)
3. [Firebase Data Contract (summary)](#3-firebase-data-contract-summary)
4. [App Code Architecture](#4-app-code-architecture)
5. [Changelog](#5-changelog)
6. [ESP32 Firmware v8.4.2](#6-esp32-firmware-v842)
7. [Testing and Validation](#7-testing-and-validation)
8. [Building and Installing the Android APK](#8-building-and-installing-the-android-apk)
9. [Local Preview (without Firebase)](#9-local-preview-without-firebase)
10. [Security and Open Items](#10-security-and-open-items)
11. [Next Development Plan: Notifications](#11-next-development-plan-notifications)
12. [Older Documents](#12-older-documents)

---

## 1. System Overview

```
 DHT22 (temperature/RH) · MQ-137 (ammonia, ADC) · Nextion (touch panel)
 Fan relay (GPIO47) · Pump relay (GPIO21) · Feeder servo (GPIO5)
                         │
                 ESP32-S3 — firmware v8.4.2
                         │  HTTPS (Firebase_ESP_Client mobizt 4.4.17)
         Firebase Realtime Database — pitik-1ad2d (asia-southeast1)
                         │  realtime listener (firebase_database)
              PITIK Flutter app (this repository)
                         │
            Firebase Auth: phone number (OTP) or Guest (anonymous)
```

Main principles:

- **The firmware is the source of truth for the data contract.** The app adapts to the firmware,
  not the other way round (see [§3](#3-firebase-data-contract-summary)).
- The **Nextion** panel at the cage can control the fan, pump and feeder **without internet**; the ESP32
  syncs changes to `/controls`, so the app always follows `/controls` in real time
  (there is no optimistic state in the app).
- The app **writes only to `/controls`**. `/sensor_data`, `/history` and `/control_log` are written
  only by the ESP32. This rule is enforced automatically by `test/architecture_test.dart`.
- Dates and times use **WIB (UTC+7)**; `timestamp`/`ts`/`epoch` are UTC epoch seconds.

---

## 2. Current App Features

UI language: **Indonesian**. Theme: Material 3 with PITIK design tokens (accent `#2F62D9`,
text contrast verified against WCAG). Bottom navigation with 4 tabs: **Dashboard · History · Control · Settings**.

### 2.1 Login and Account
- **Phone number + OTP login** (Firebase Phone Auth, +62 prefix) or **sign in as Guest** (anonymous).
- **Guest = view only.** Controls, THI thresholds and feeding schedule are locked, with a
  "Guest mode — view only" banner and a "Sign in with phone number" action.
- The phone number is shown **masked** in Settings (e.g. `+62 812-••••-1234`). The
  "Verified" badge is shown only for non-guest accounts that actually have a phone number in Firebase Auth.

### 2.2 Dashboard
- **Connection row**: "Updated x ago" + WIB date/time of the last report + a **Reconnect** button
  with an inline result (server connected ≠ device online).
- **Device Online/Offline status** is computed from the age of `timestamp` (offline if > 60 seconds or
  `timestamp == 0`), refreshed every 5 seconds and corrected with `.info/serverTimeOffset`.
- **THI status card** (Normal / Warning / Danger) uses thresholds from `/controls` (not hardcoded).
  When data is stale: "Current status unavailable" + the last status with its time.
- **KPIs**: Temperature, Humidity, THI; **Ammonia gas (NH3) · MQ-137** as a raw ADC value
  labelled "not calibrated" (not ppm).
- **Sensor error (DHT22)** is shown clearly (`--`); old numbers are never shown as valid.
- **Device Status** (last known fan/pump state), **Feeding** (last feed + schedule),
  **THI Monitor** (gauge on a 50–100 scale + full-scale text for accessibility).

### 2.3 History
- Periods **1 Hour / 24 Hours / 7 Days / 30 Days** (5-minute data; 30 Days takes every 6th point).
- 4 charts (fl_chart, straight lines without smoothing): **Temperature (°C), Humidity (%), THI index**
  (Normal/Warning/Danger zones from `/controls`), **MQ-137 gas sensor (ADC)**.
- Tap a chart → **readout** of the date/time and value of the actual data point.
- Statistics: mean/min/max; **Estimated cooling cycles** (computed from samples, not an exact count).
- **Copy CSV** (`date,time,ts,temperature,humidity,thi,mq137_raw,fan,pump`) — enabled only when
  the displayed data matches the selected period.
- Complete states: loading, empty (no fake zeros), failed + "Try Again", period change
  (the old chart keeps its period label), late responses ignored.

### 2.4 Control
- **Climate Mode**: automatic-mode switch (Request vs Device status), THI thresholds from Settings,
  explanation of firmware behaviour (Nextion; returns to Manual after a restart).
- **Main fan** and **Water pump / misting**: the switch = **Request** (`/controls`), separate from
  **Device status** (`/sensor_data.relay_*`, i.e. the output state commanded by the firmware —
  not a physical motor sensor).
- Atomic **Quick Presets**: "All off", "Fan only", "Fan + pump".
- **Feeder**: "Feed Now", last feed, schedule ("Change in Settings").
- Write feedback (without claiming device confirmation):
  | State | Text |
  |---|---|
  | Writing | "Sending command…" (all controls temporarily locked) |
  | Write done | "Request saved. Waiting for device status." / "Feed request saved. Waiting for device." |
  | Request ≠ device status | "Waiting for device status to change." (does not lock other controls) |
  | Failed | "Failed to send command. Check the connection." |
- **Lock rules** (unchanged since the v8.4 migration): offline, `relays_enabled == false`,
  automatic mode ("Controlled automatically"), `feeder_enabled == false`, `feed_now == true`
  ("Waiting for device…"), guest. One command at a time; no automatic retry.

### 2.5 Settings
- **Account** (masked number / Guest mode).
- **Device**: Cage Name ("App display label"), Device ID, Firmware, Device Clock
  (`--:-- (NTP not synced)` when NTP is not yet synced), Uptime — stale data is labelled
  "Value from the device's last report · {time}".
- **Connection**: device connection status, Server (Firebase), one Reconnect button + inline result.
- **THI thresholds**: "Normal threshold (fan)" and "Danger threshold (pump)" — sliders 50–100 in steps of 0.5,
  validation normal < danger, "Reset to Default (72/78)", "Cancel", draft status
  "No changes" / "Not saved", and a "Save changes" button.
- **Feeding Schedule**: Feed 1–3 via the system time picker (24-hour), reset with confirmation.
- Save feedback: "Saving changes…" → "Changes saved." (about 5 seconds) /
  "Failed to save changes. Check the connection."; static helper
  "The device will use these settings when connected." (not a device confirmation).
- **Notifications / Language / Theme**: shown **disabled** with the label "Not available yet"
  (placeholders; SharedPreferences values are still read).
- **Info**: About the App, Help, Privacy Policy · **Sign Out** (with confirmation) ·
  version footer.

### 2.6 Accessibility and UI performance
- Tested at 360/393 dp widths and text scales 1.0–2.0 without overflow; the last content is not hidden behind the navigation bar.
- Bottom navigation: one row when the labels fit, automatically a 2×2 grid when they do not (based on text measurement).
- Semantics for buttons, switches, sliders and status; **reduced motion** support (no repeating animations).

---

## 3. Firebase Data Contract (summary)

Do not rename paths or fields without changing the firmware as well.

| Path | Writer | Main contents |
|---|---|---|
| `/sensor_data` | ESP32 | `sensor_ok`, `temperature`, `humidity`, `thi`, `mq137_raw`, `mq137_volt`, `relay_fan`, `relay_pump`, `relays_enabled`, `feeder_enabled`, `auto_mode`, `timestamp`, `hour`, `minute`, `uptime_s`, `device_id`, `fw`, `last_feed`, `last_feed_ts` |
| `/controls` | App ⇄ ESP32 | `fan`, `pump`, `auto_mode`, `feed_now`, `fan_speed` (ESP32), `thi_normal`, `thi_danger`, `feed_hour1..3`, `feed_min1..3` |
| `/history/{YYYY-MM-DD}/{HH:MM}` | ESP32 (every 5 minutes) | `t`, `h`, `thi`, `mq137_raw`, `f`, `p`, `ts` |
| `/control_log/{pushId}` | ESP32 (automatic mode) | `event`, `thi`, `fan`, `pump`, `epoch` |

Important firmware behaviour: the device always boots in **Manual with relays OFF**; in automatic mode (checked every 5 seconds)
the fan turns ON when THI ≥ `thi_normal` (OFF at ≤ normal − 2) and the pump turns ON when THI ≥ `thi_danger` (OFF at ≤ danger − 3).

---

## 4. App Code Architecture

```
lib/
├── main.dart                 ← Firebase init → AuthWrapper → Login / MainNavigation (IndexedStack, 4 tabs)
├── main_preview.dart         ← PREVIEW ENTRY POINT (simulated data, no Firebase) — not for production
├── firebase_options.dart     ← FlutterFire configuration (do not edit by hand)
├── models/
│   ├── sensor_data.dart      ← /sensor_data
│   ├── controls.dart         ← /controls + FeedTime + threshold/schedule validation
│   ├── history_point.dart    ← /history + HistoryStats + CSV
│   └── json_parse.dart       ← tolerant parsing of RTDB values
├── services/
│   ├── pitik_repository.dart ← the ONLY RTDB access; writes only /controls
│   ├── device_state.dart     ← ChangeNotifier: one realtime subscription, online status, reconnect
│   └── auth_service.dart     ← phone OTP and anonymous sign-in
├── theme/pitik_tokens.dart   ← colours, radius, spacing, typography, motion (design tokens)
├── utils/wib_time.dart       ← WIB time formatting and conversion
├── widgets/                  ← components: pitik_card, status_chip, metric_card, connection_row,
│                                pitik_bottom_nav, history_chart_card, thi_gauge, guest_banner, …
├── screens/                  ← dashboard, history, control, settings, login, otp, info, splash
└── preview/                  ← simulated device and repository for main_preview.dart
```

Data flow:

```
Firebase RTDB ─► PitikRepository ─► DeviceState (ChangeNotifier) ─► Dashboard / History / Control / Settings
                        ▲
Screen ── command ──────┘  setFan · setPump · setFanPump (atomic) · setAutoMode · triggerFeed ·
                           setThresholds · setFeedSchedule  → all update() /controls
```

Dependencies (no extra state-management package): `firebase_core`, `firebase_database`,
`firebase_auth`, `firebase_crashlytics`, `fl_chart`, `shared_preferences`.

---

## 5. Changelog

### Phase 1 — Migration to the firmware v8.4 contract (30 Sep 2026)
Full details: `docs/CHANGES_APP_FIRMWARE_v8.4.md`. Summary:
- New data layer: `PitikRepository` (the only RTDB access) + `DeviceState` + `SensorData`,
  `Controls` and `HistoryPoint` models; `api_service.dart` and `history_service.dart` removed.
- Ammonia → `mq137_raw` (ADC, not calibrated); online status from the age of `timestamp`;
  sensor errors handled; THI thresholds and feeding schedule read from and written to `/controls`; guests are read-only.
- Bugs fixed: THI gauge listener leak, History race condition, mismatched SharedPreferences
  keys, optimistic mode switch, history validation.

### Phase 2 — "Reconnect" button
- `DeviceState.reconnect()` (goOffline → goOnline → resubscribe → wait for fresh data ≤ 15 seconds)
  with three results: device online / server connected but device silent / server unreachable.
- Server status from `.info/connected`. The button does not write to the database (so guests may use it) and
  does **not** mark the device Online just because the server is connected.

### Phase 3 — UI redesign (Batches 1–4, all approved)
- **Batch 1 — Foundation + Dashboard + Navigation**: design tokens (`lib/theme/pitik_tokens.dart`),
  reusable components, adaptive bottom navigation (one row / 2×2 grid), new Dashboard.
- **Batch 2 — History**: 4 charts + readout, statistics, CSV, all loading/empty/failed/period-change states.
- **Batch 3 — Control**: Request vs Device status, write feedback without confirmation claims,
  new presets ("All off", "Fan only", "Fan + pump"), blue feed button, a single offline banner.
- **Batch 4 — Settings**: tidy setting groups, masked number, THI thresholds with draft status,
  feeding schedule, "Not available yet" placeholders, final save copy ("Changes saved.").
- Review captures: `PITIK_redesign/review/batch_1..4/`. Local preview: `lib/main_preview.dart`.

### Phase 4 — Fan/pump control from the app (firmware v8.4.2)
- **Symptom:** the fan and pump did not switch on from the app, while automatic feeding still worked.
  The local path (Nextion/firmware) was shown to work.
- **Root cause:** the app writes `/controls` with `update()`; the ESP32 receives this as a
  **`patch` event at path `/`**. Firmware v8.4 treated **every** event at `/` as a snapshot
  (initial/reconnect) and deliberately skipped `fan`, `pump` and `auto_mode` → commands from the app were ignored.
  (`feed_now`, thresholds and schedule were still processed, so feeding worked.)
- **Fix (firmware, D2):** distinguish `put "/"` (snapshot → fan/pump/auto_mode are still not
  restored; boot stays Manual + relays OFF) from `patch "/"` (all keys in the payload are processed,
  including atomic presets). The Flutter write strategy (`update()`, atomic presets) is **unchanged**.
- **D4 (telemetry):** changes to `relay_fan`, `relay_pump`, `auto_mode` and `sensor_ok` also trigger
  a `/sensor_data` send in the next send cycle (no timing guarantee; the cadence and the delay
  while the feeder is running are unchanged).
- **D3 (not merged, needs a decision):** stale `feed_now` in the snapshot. See [§10](#10-security-and-open-items).
- Validation: `static_assert` self-tests (evaluated by the ESP32 compiler), mutation tests, and event recordings
  in a local Firebase Emulator (see [§7](#7-testing-and-validation)).

### Phase 5 — APK build and Android startup fix
- **Symptom:** the first APK stayed on the splash screen on the phone.
- **Root cause:** `android/app/google-services.json` for project `pitik-1ad2d` did not contain
  `firebase_url`, while `firebase_options.dart` contained the asia-southeast1 `databaseURL`.
  `firebase_core` detected different options and threw `[core/duplicate-app]` before `runApp()`.
- **Fix:** `google-services.json` was downloaded again from the Firebase Console (it now contains
  a `firebase_url` identical to `firebase_options.dart`). No code changes.

### Repository security housekeeping
- Firmware credentials moved to `secrets.h` (ignored by git); `secrets.example.h` is provided.
- `.gitignore`: `firmware/**/secrets.h`, `android/build/`.
- `README.md`: the old project API key was replaced with a placeholder.
- 2 December 2026: Wi-Fi credentials and saved AI-chat pages were removed from the entire git history,
  and commit messages were translated to English (history rewritten with the owners' agreement).

---

## 6. ESP32 Firmware v8.4.2

| Path | Contents |
|---|---|
| `firmware/pitik_v8_4_d2d4/pitik_v8_4_d2d4.ino` | **Firmware in use (v8.4.2 = v8.4 + D2 + D4)** |
| `firmware/pitik_v8_4_d2d4/control_stream_policy.h` (+ `_selftest.h`) | `/controls` stream event policy |
| `firmware/pitik_v8_4_d2d4/telemetry_policy.h` (+ `_selftest.h`) | Telemetry send policy (D4) |
| `firmware/pitik_v8_4_d2d4/secrets.example.h` | Example credentials (placeholders) |
| `firmware/pitik_v8_4/` | D2-only variant (v8.4.1) |
| `firmware/patches/D3_feed_now_snapshot.patch` | Separate patch, **not approved** |
| `firmware/patches/D4_telemetry_state.patch` | D4 relative to D2 (already included in v8.4.2) |
| `firmware/tools/` | Local emulator validation tools (see §7) |

**Unchanged from v8.4:** pins (DHT22 GPIO4, MQ-137 GPIO6, servo GPIO5, fan relay GPIO47,
pump relay GPIO21, Nextion RX18/TX17), relay polarity (active-high), safety flags, boot in Manual +
relays OFF, Nextion commands 1–5, automatic climate control, feeder behaviour.

**Build (Arduino IDE / arduino-cli):**
1. Copy `secrets.example.h` → `secrets.h` in the sketch folder and fill in the Wi-Fi and API key. **Do not commit it.**
2. Board **ESP32S3 Dev Module** (tested with esp32 core 3.3.12), library *Firebase Arduino Client Library
   for ESP8266 and ESP32* (mobizt) **4.4.17**, DHT sensor library, ESP32Servo.
3. `arduino-cli compile --fqbn esp32:esp32:esp32s3 firmware/pitik_v8_4_d2d4`
   — size about 1,239,612 / 1,310,720 bytes (default 4 MB partition).

**Runtime check after upload:** the serial log shows `v8.4.2` and `[Relay] Boot: semua OFF`;
`/sensor_data/fw = "8.4.2"`; the fan/pump/preset/mode buttons in the app produce
`[App] Fan ON` / `[App] Pump ON` / `[App] Auto mode ON` on the serial log.

**Rollback:** upload the old v8.4 sketch with the same board settings. This is safe for the data (no
new fields/NVS), but the fan/pump-from-app bug will return.

---

## 7. Testing and Validation

### 7.1 Flutter app
```bash
flutter pub get
flutter analyze   # No issues found
flutter test      # 264 tests pass
```
GitHub Actions CI (`.github/workflows/ci.yml`) runs `flutter analyze` + `flutter test`
with Flutter 3.44.3 on every push/PR to `main`.

| Area | Test file |
|---|---|
| Models and parsing | `test/models/*_test.dart` |
| WIB time | `test/utils/wib_time_test.dart` |
| Realtime state, online/offline, reconnect | `test/services/device_state_test.dart` |
| Auth | `test/services/auth_service_test.dart` |
| Dashboard (+ responsive 360/393 dp × text scale) | `test/screens/dashboard_screen_test.dart`, `dashboard_responsive_test.dart` |
| History (periods, states, late responses, CSV, accessibility) | `test/screens/history_screen_test.dart` |
| Control (lock rules, Request vs Status, write/failure, semantics) | `test/screens/control_screen_test.dart` |
| Settings (thresholds, schedule, placeholders, account, connection) | `test/screens/settings_screen_test.dart` |
| Bottom navigation, colour tokens, sensor error widgets | `test/widgets/*`, `test/theme/*` |
| Architecture rules (only the repository accesses RTDB, only `/controls` is written) | `test/architecture_test.dart` |

### 7.2 Firmware
- **Policy self-tests** (`*_selftest.h`): `static_assert`s evaluated by the `xtensa-esp32s3` compiler
  on every build — the build fails if a policy changes unintentionally. Mutation tests confirm that
  regressions (e.g. the old v8.4 behaviour) are caught.
- **Event recordings in a local Firebase Emulator** (`firmware/tools/verify_stream_events.mjs`, 127.0.0.1 only,
  `demo-*` namespace): initial snapshot = `put "/"`; `update()` of fan/pump/preset/auto_mode =
  `patch "/"`; setting a child = `put "/fan"`; reconnect = `put "/"`; an identical payload produces no event.
  The recorded events are converted into `static_assert`s (`gen_policy_asserts.py`) against the real C++ headers.
  ```bash
  firebase emulators:start --only database --project demo-pitik --config firmware/tools/firebase.emulator.json
  node firmware/tools/verify_stream_events.mjs events.json
  python firmware/tools/gen_policy_asserts.py events.json recorded_asserts.cpp
  ```
  (The emulator needs Java 21+.)

### 7.3 Owner testing
The project owner tested the app on an Android device (Samsung S23 Ultra) and reported that
the system works well.

---

## 8. Building and Installing the Android APK

Requirements: Android SDK, **JDK 17+** (the Android Gradle Plugin rejects Java 11; the JDK bundled with Android
Studio/JBR can be used), and an `android/app/google-services.json` that contains `firebase_url`.

```bash
# Standard
flutter build apk --release

# Alternative via Gradle (skips uploading the Crashlytics mapping to Firebase)
cd android
./gradlew assembleRelease -x uploadCrashlyticsMappingFileRelease
```

Output: `build/app/outputs/flutter-apk/app-release.apk` (universal: arm64-v8a, armeabi-v7a, x86_64).

Notes:
- The current APK is signed with the **debug key** (enough for manual installation, e.g. via Google Drive;
  Play Protect may show a warning). A Play Store release needs a release keystore and an
  `applicationId` other than `com.example.*`.
- If OTP login fails, register the SHA-1/SHA-256 of the signing certificate in
  Firebase Console → Project settings → Android app.
- **This APK uses the production Firebase project** — the Control buttons move the real device.

---

## 9. Local Preview (without Firebase)

`lib/main_preview.dart` shows the four real screens with simulated data
(no Firebase/Auth/Crashlytics):

```bash
flutter run -d web-server -t lib/main_preview.dart --web-hostname 127.0.0.1 --web-port 8080
```

URL parameters: `scenario` (online, stale, sensorError, staleSensorError, noData, reconnecting,
serverErrorFresh, serverOkStale, auto, relayMismatch, feedPending), `tab` (0–3), `history`
(ok, slow, failOthers, empty, error), `write` (ok, slow, error, noApply), `guest=1`, `scale`, `ui=0`.

---

## 10. Security and Open Items

| # | Item | Status / Recommendation |
|---|---|---|
| 1 | **Firebase RTDB Rules** | The deployed rules have not been audited. The firmware uses `signer.test_mode=true` (no authentication), so the database is effectively open. Plan: a dedicated Firebase Auth account for the device → flash firmware with authentication → test the Rules in the emulator → only then deploy the Rules (this order matters so the device is not cut off). |
| 2 | Guest restrictions | Currently enforced only in the UI; must be enforced through Rules (anonymous = read only). |
| 3 | Device ownership | Not implemented; all authenticated users share one device (root path). |
| 4 | Firmware TLS | Without a CA certificate the library calls `setInsecure()` → the server certificate is not verified. Recommendation: set a root CA. |
| 5 | Credentials in git history | Real Wi-Fi passwords had been committed in old firmware files. They were removed from the entire history on 2 December 2026, but the repository had been public, so **change those Wi-Fi passwords anyway.** Restrict the Web API key in the Google Cloud Console. |
| 6 | Value type validation | The firmware interprets strings other than "true"/"1" as `false` (e.g. `pump:"yes"` turns the pump off). Add type `.validate` rules. |
| 7 | **D3 — stale `feed_now`** | Not merged. A feed command left pending while the ESP32 is off or the stream is down is currently **executed** when it reconnects. D3 would discard it, but it may also discard a legitimate command; an unconditional reset could erase a newer command. A complete fix needs a new contract (command timestamp/ID + acknowledgement). |
| 8 | Signing and App ID | The release build uses the debug key and `applicationId` `com.example.pitik_app`. |
| 9 | Version shown in the app | "PITIK v1.0.0" is still fixed text (package info is not read). |
| 10 | Device Status | `relay_fan/relay_pump` are the commanded output states, not physical feedback (there is no current sensor). |
| 11 | App Check | Not yet compatible with the ESP32 without a custom provider; postponed until device authentication exists. |

> Note: local hardware testing does not prove backend security. Security changes are handled
> as a separate batch, without automatic deployment.

---

## 11. Next Development Plan: Notifications

**Push Notification, Alert Sound and Email Alert** in Settings are still placeholders
("Not available yet"). Proposed design:

### 11.1 Proposed alert types
| Alert | Trigger | Notes |
|---|---|---|
| THI Danger | THI ≥ `thi_danger` | Use hysteresis (e.g. reset below `thi_danger − 3`) and a cooldown to avoid spam |
| THI Warning (optional) | THI ≥ `thi_normal` | Can be turned off per user |
| Sensor error | `sensor_ok == false` for > N minutes | Avoid notifying for momentary failures |
| Device offline | age of `timestamp` > M minutes | Needs a scheduled server-side check (a dead device sends nothing) |
| Feeding | missed schedule / feeding running | Based on `last_feed_ts` vs the schedule |
| Ammonia | after the MQ-137 is calibrated | Currently raw ADC — do not alert in ppm |

### 11.2 Architecture options
| Option | How it works | Advantages | Disadvantages |
|---|---|---|---|
| **A. FCM + Cloud Functions (recommended)** | A function watches `/sensor_data` (RTDB trigger) + a scheduled function for offline detection → sends FCM to user tokens | Works even when the app is closed; central logic; testable in the emulator | Needs the Blaze plan; needs new paths for tokens and alert state (contract change) |
| B. Local notifications only | The app watches the stream and shows `flutter_local_notifications` | No server | Unreliable when the app is closed / restricted by Android battery management |
| C. ESP32 sends directly | The ESP32 calls FCM | No server | Server credentials on the device — **not recommended** |

### 11.3 Technical steps (Option A)
1. **New contract (needs approval):** e.g. `/users/{uid}/fcm_tokens/{token}`,
   `/users/{uid}/notif_prefs`, `/alert_state/*` (for cooldown/hysteresis). Written by the app/Functions,
   not by the ESP32.
2. **App:** add `firebase_messaging` (+ `flutter_local_notifications` for foreground display),
   the `POST_NOTIFICATIONS` permission (Android 13+), a notification channel, token storage/refresh,
   and tapping a notification opens the related tab. Turn the Settings placeholders into real controls
   (stored in the database so the server respects them, not only in SharedPreferences).
3. **Cloud Functions:** evaluate thresholds from `/controls`, hysteresis + cooldown, scheduled functions
   for offline/sensor errors, and send FCM to users who enabled alerts.
4. **Security:** complete device authentication and Rules (§10 items 1–3) first, because tokens
   and user preferences are personal data.
5. **Testing:** unit tests for the alert evaluation logic; Firebase Emulator Suite (Database +
   Functions); notification permission tests on Android 13+; check there is no spam while THI moves around a threshold.
6. **Copy:** in Indonesian, without overclaiming (e.g. "THI has reached the danger limit (79.2). The pump
   will turn on if automatic mode is active." — not "The pump is now on").

---

## 12. Older Documents

| Document | Outdated parts |
|---|---|
| `docs/archive/PAPER_v1.2_NOTES.md` | Describes the paper v1.2 firmware folder (`esp32_pitik_paper/`), which is no longer in the repository; the paper firmware is now in `firmware/paper_v1.6-nx/`. |
| `docs/archive/APP_PAPER_v1.1_NOTES.md` | Still refers to `api_service.dart`, `history_service.dart` and `fan_sent_at`, which have been removed. |
| `docs/CHANGES_APP_FIRMWARE_v8.4.md` | Accurate for Phase 1; some UI texts (e.g. "Full Cool", "Feed Now", "Save to Device", the reconnect snackbar) were replaced by the redesign (see §2 and §5 of this document). |
| `PITIK_redesign/review/batch_4/` | Captures were rendered before the final copy corrections (noted in that batch's README). |
