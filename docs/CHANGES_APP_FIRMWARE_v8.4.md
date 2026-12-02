# PITIK App Changes — Migration to the Firmware v8.4 Contract

**Date:** 30 September 2026
**Scope:** the `lib/` and `test/` folders of the PITIK / SmartQuail Flutter app
**Reference:** the Firebase data contract of ESP32 firmware v8.4 (tested on hardware); see `docs/DOCUMENTATION.md` §3

---

## 1. Summary

The app previously read several Firebase fields that the firmware no longer sent, used
hardcoded threshold values, and determined online status from a field that was always `true`.
All of these were aligned with firmware v8.4, which is the source of truth.

| Indicator | Before | After |
|---|---|---|
| `flutter analyze` | 90 issues (1 warning) | **No issues found** |
| `flutter test` | 1 test failing | **93 tests pass** |
| Files accessing Firebase RTDB | 5 files (spread across screens) | **1 file** (`services/pitik_repository.dart`) |
| Realtime listeners | 5 listeners in 3 screens | **1 listener per path** (`DeviceState`) |

Working rules that were kept:
- Firebase path and field names were not changed, and no new fields were added.
- The app does not write to `/sensor_data`, `/history` or `/control_log`; it writes only to `/controls`.
- `firebase_options.dart` was not touched.
- No new packages. State management uses Flutter's built-in `ChangeNotifier` and `ListenableBuilder`.

---

## 2. Changes visible to users

### Dashboard
- **Ammonia** is shown as the raw MQ-137 ADC value (0–4095) labelled
  *"ADC · not calibrated"*. The "ppm" alerts and thresholds were removed because the firmware does not
  send ppm yet. Previously the ammonia value was always 0 because the `ammonia` field no longer existed.
- **Online/Offline status** is computed from the age of the device `timestamp`: offline when
  `timestamp == 0` or the data is older than 60 seconds. The status refreshes every 5 seconds even when
  the ESP32 is off. When offline, a *"Device offline"* banner appears and the numbers are dimmed
  as "last data".
- **Sensor error:** when `sensor_ok == false`, temperature, humidity and THI show `--`, with a
  *"Sensor error (DHT22)"* banner and the gauge reading *"SENSOR ERROR"* (previously "0.0 NORMAL").
- **THI status** uses thresholds from `/controls` (firmware default 72/78), not hardcoded numbers.
  The gauge scale is 50–100.
- The **status banner** shows the actual relays and mode, for example
  *"THI ≥ 78 · Fan OFF · Pump OFF · manual mode"*. Previously the banner guessed
  "Cooling Active" from the THI value.
- **Feeding card (new):** last feed with its source (Schedule / Nextion / App) and the active schedule.
- **Last update** uses the device clock in WIB, for example *"Update: 14:05:30 WIB · 12 seconds ago"*,
  not the phone clock.

### Control
- **Single source of truth:** the fan, pump and mode switches follow `/controls` in real time.
  Changes from the Nextion or the ESP32 appear immediately. After an ESP32 restart, automatic mode
  shows **"Manual"** because the firmware writes `auto_mode=false`.
- **Actual relay** state is shown separately under each switch (*"Actual relay: ON/OFF"*). If a command
  has not yet been executed by the device, *"waiting for device…"* is shown.
- **Buttons are locked** and the reason is shown:

  | Button | Locked when |
  |---|---|
  | Fan, pump, presets | device offline · `relays_enabled == false` · automatic mode (*"Controlled automatically"*) · guest |
  | Feed | device offline (*"Device offline"*) · `feeder_enabled == false` · `feed_now == true` (*"Waiting for device…"*) · guest |
  | Automatic mode | device offline · guest |

- **Pending feed:** if `feed_now` is still `true` while the device is offline, the app warns
  that the command will not be executed when the device reconnects.
  The app never writes `feed_now=false` itself.
- **Presets** (All OFF / Fan Only / Full Cool) write fan and pump in a single atomic update.
- All texts are in Indonesian ("Feeding triggered!" replaced by an Indonesian message saying the feed command was sent to the device).

### History
- The ammonia field `a` was replaced by `mq137_raw`. A new *"Ammonia (MQ-137)"* chart shows ADC units.
- Dates and times use **WIB** instead of the phone time zone (previously, phones outside WIB could
  show the wrong day around midnight).
- THI chart colour zones follow the thresholds in `/controls`.
- CSV export uses the columns `date,time,ts,temperature,humidity,thi,mq137_raw,fan,pump`.
- The "1 Hour" and "24 Hours" periods are now filtered by actual time.

### Settings
- **THI thresholds** are read from and written to `controls/thi_normal` + `controls/thi_danger`:
  - range 50–100, step 0.5;
  - validation *normal < danger*;
  - *"Save to Device"*, *"Reset to Default (72/78)"* and *"Cancel"* buttons;
  - no longer stored locally (the old 75/80 local default was removed).
- **Feeding Schedule (new):** three slots with a 24-hour time picker that writes `feed_hour1..3` / `feed_min1..3`.
- **Device card:** hardcoded values ("ESP32-01", "Connected", "2 seconds") were replaced with real data:
  Device ID, Firmware, Device Clock (*"--:-- (NTP not synced)"* when `hour/minute == -1`),
  Uptime, server connection status, and the 5-second interval.
- Online status no longer uses the `online` field, which is always `true`.

### Guest mode (anonymous login)
- Guests **can only view**. Controls, THI thresholds and the feeding schedule are locked, with a
  *"Guest mode — view only"* banner and a *"Sign in with phone number"* button.
- Logout and local settings (notifications, theme, language) still work.

### "Reconnect" button (addition)
- Location: the *"Device offline"* banner on the Dashboard, the connection status row in Control (when
  offline), and the Device card in Settings (always present). Guests may also use it
  because the button does not write anything to Firebase.
- How it works:
  1. The app's Firebase connection is closed and reopened (`goOffline` → `goOnline`).
  2. All realtime subscriptions are re-attached.
  3. The app waits up to 15 seconds for fresh data from the ESP32.
- The result is shown in a snackbar:

  | Result | Message | Meaning |
  |---|---|---|
  | ✅ | *"Connected — device online."* | Everything is normal |
  | ⚠️ | *"Server connected, but the device has not sent data. Check the ESP32 power and Wi-Fi."* | Problem on the ESP32 side |
  | ❌ | *"Failed to connect to the server. Check the phone's internet connection."* | Problem on the phone / network side |

- Server status is taken from Firebase `.info/connected`, so "phone without internet" is not
  misread as "ESP32 offline". The *"Server (Firebase)"* row in Settings uses the same status.
- **Limitation:** this button restores the **app** connection. The app is not connected directly
  to the ESP32, so an ESP32 that is off or has lost Wi-Fi cannot be brought back from this button.

### Help
- THI, ammonia, control and troubleshooting texts were updated to match firmware v8.4 behaviour,
  including instructions for the "Reconnect" button.

---

## 3. New architecture (data layer)

```
lib/
├── models/
│   ├── sensor_data.dart     ← /sensor_data (rewritten for v8.4)
│   ├── controls.dart        ← /controls + FeedTime + threshold & schedule validation   [new]
│   ├── history_point.dart   ← /history + HistoryStats + CSV                             [new]
│   └── json_parse.dart      ← tolerant parsing of RTDB values                           [new]
├── services/
│   ├── pitik_repository.dart ← the ONLY RTDB access; writes only to /controls          [new]
│   ├── device_state.dart     ← one realtime subscription + online status (5 s timer)   [new]
│   └── auth_service.dart
├── utils/
│   └── wib_time.dart         ← WIB time, "x seconds ago" format, durations             [new]
├── widgets/
│   ├── guest_banner.dart     ← guest mode banner                                        [new]
│   └── reconnect_button.dart ← "Reconnect" button                                       [new]
└── screens/ ...              ← only read DeviceState and call the repository
```

Data flow:

```
Firebase RTDB ──► PitikRepository ──► DeviceState (ChangeNotifier) ──► Dashboard / Control / Settings / History
                        ▲
Screen ── command ──────┘  (setFan, setPump, setFanPump, setAutoMode, triggerFeed,
                            setThresholds, setFeedSchedule → only /controls)
```

- Online status uses `.info/serverTimeOffset`, so a wrong phone clock does not make the status wrong.
- All subscriptions and timers are cancelled in `dispose()`, including on logout.

---

## 4. File list

### New files
| File | Contents |
|---|---|
| `lib/models/controls.dart` | `/controls` model, `FeedTime`, `ThiLevel`, validation |
| `lib/models/history_point.dart` | `/history` model, statistics, CSV export |
| `lib/models/json_parse.dart` | RTDB value parsing helpers |
| `lib/services/pitik_repository.dart` | Single RTDB access point |
| `lib/services/device_state.dart` | Realtime state + online status |
| `lib/utils/wib_time.dart` | WIB time utilities |
| `lib/widgets/guest_banner.dart` | Guest mode banner |
| `lib/widgets/reconnect_button.dart` | "Reconnect" button |

### Modified files
| File | Main change |
|---|---|
| `lib/main.dart` | Creates `PitikRepository` + `DeviceState`; passes guest status to the tabs |
| `lib/models/sensor_data.dart` | Rewritten: `sensor_ok`, `mq137_*`, `timestamp`, safety flags, last feed |
| `lib/screens/dashboard_screen.dart` | ADC ammonia, online status, sensor error, thresholds from `/controls`, Feeding card |
| `lib/screens/control_screen.dart` | Rewritten: single source of truth, actual relay, lock rules, guest mode |
| `lib/screens/history_screen.dart` | Uses the repository, WIB, ammonia chart, dynamic THI zones, race-condition guard |
| `lib/screens/settings_screen.dart` | THI thresholds to `/controls`, feeding schedule, real Device card, guest mode |
| `lib/screens/info_screen.dart` | Help texts aligned with firmware v8.4 |
| `lib/widgets/thi_gauge.dart` | Value may be empty (`--`); **fixed animation listener leak** |
| `lib/widgets/kpi_card.dart` | Neutral/custom badge (e.g. "Sensor error", "ADC · not calibrated") |
| `lib/widgets/auth_widgets.dart` | Migrated deprecated keyboard API (unused OTP widget) |
| `lib/services/auth_service.dart` | `print` → `debugPrint` |
| `lib/screens/splash_screen.dart` | `withOpacity` → `withValues` (no visual change) |

### Deleted files
| File | Reason |
|---|---|
| `lib/services/api_service.dart` | Unused; wrote fields outside the contract (`fan_sent_at`, `pump_sent_at`) |
| `lib/services/history_service.dart` | Replaced by `PitikRepository` + `HistoryPoint`; read the old field `a` |
| `test/services/history_service_test.dart` | Deleted together with the code it tested |

---

## 5. Other bugs fixed

1. **Listener leak in the THI gauge.** Every value change added a new animation listener
   that was never removed. After a few hours, one animation frame triggered hundreds of `setState` calls.
2. **Race condition in History.** When the period was changed quickly, an old response could overwrite the new period's data.
3. **Mismatched SharedPreferences key.** The Dashboard read `thiWarning` while Settings wrote
   `thiDanger`. Thresholds now come entirely from `/controls`.
4. **Optimistic automatic-mode switch.** The display could differ from the firmware state. The display
   now follows `/controls` only.
5. **History validation.** A THI value of 0 was previously treated as valid; it is now rejected.

---

## 6. Testing

Run from the project root:

```bash
flutter analyze   # No issues found
flutter test      # 93 tests pass
```

| Test file | What is tested |
|---|---|
| `test/models/*_test.dart` | Parsing of `/sensor_data`, `/controls`, `/history`; validation; old fields ignored |
| `test/utils/wib_time_test.dart` | WIB conversion, day change, `0` / `-1`, duration format |
| `test/services/device_state_test.dart` | Online/offline at 60 s, server clock correction, mode returning to Manual, update and feed texts |
| `test/screens/dashboard_screen_test.dart` | Dynamic thresholds, actual relay banner, sensor error, offline, feeding card |
| `test/screens/control_screen_test.dart` | Manual/automatic, offline, `feed_now`, safety flags, presets, actual relay, guest |
| `test/screens/settings_screen_test.dart` | Saving thresholds, guest mode, time picker, Device card, NTP not synced |
| `test/widgets/sensor_error_widgets_test.dart` | Gauge and KPI when data is unavailable |
| `test/architecture_test.dart` | Only the repository accesses RTDB, only `/controls` is written, no old fields |

> Technical note: in widget tests, `StreamController.close()` is not called because it makes tests
> hang in the FakeAsync environment. Test helpers are in `test/helpers/fakes.dart`.

---

## 7. Open items

| # | Item | Notes |
|---|---|---|
| 1 | **Firebase RTDB Rules** | Guest restrictions exist only in the UI. The database is still in *test mode*, so anyone who knows its URL can still write. Closing it requires authentication on the ESP32, so it needs a joint decision with the firmware side. |
| 2 | Automatic mode while offline | The automatic-mode switch is also locked while offline. Needs confirmation that this behaviour is intended. |
| 3 | Stream reconnection | Available **manually** through the "Reconnect" button. Automatic reconnection (without the button) is not implemented yet. |
| 4 | `docs/archive/APP_PAPER_v1.1_NOTES.md` | This document still describes `api_service.dart`, `history_service.dart` and `fan_sent_at`, which have been removed. |
| 5 | Dummy settings | Notifications, theme, language and "Cage Name" are still dummies (no effect on the device). |
