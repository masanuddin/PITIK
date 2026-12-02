# PITIK Flutter App — Paper v1.1 notes (archived)

> **Archived document (June 2026).** It describes app changes made for the earlier ICIC Express Letters paper.
> Several files mentioned here (`api_service.dart`, `history_service.dart`, `fan_sent_at`, `esp32_pitik_paper/`) have since been removed.
> For the current app see `docs/DOCUMENTATION.md`; for the firmware evaluated in the current paper see `firmware/paper_v1.6-nx/`.

---

## Changes from the original app (v1.0.0)

### Summary

| # | File | Change | Paper purpose |
|---|------|-----------|-------------|
| A | `api_service.dart` | `sent_at` timestamp on a separate path, new methods | Experiments 1, 3, 5 |
| B | `control_screen.dart` | Auto Mode toggle | Experiments 1, 3 |
| C | `settings_screen.dart` | 2 THI sliders + "Sync to ESP32" button | Experiment 3 |
| D | `dashboard_screen.dart` | Read thresholds from the ESP32 `/controls` | Experiment 3 |
| E | `history_service.dart` + `history_screen.dart` | CSV export via the clipboard | Experiment 2 |

### A. `api_service.dart` — new methods

```dart
// setFan/setPump — NOW write 2 paths at once:
// /controls/fan         ← bool (unchanged)
// /controls/fan_sent_at ← ServerValue.timestamp (NEW, separate path)
Future<void> setFan(bool value)     // + sent_at
Future<void> setPump(bool value)    // + sent_at

// NEW:
Future<void> setAutoMode(bool value)          // /controls/auto_mode
Future<void> syncThresholds(double n, double d) // /controls/thi_normal, /controls/thi_danger
```

**Why `sent_at` is on a separate path:** if `sent_at` were nested inside `/controls/fan`, the node would change from a `bool` to an `object` and the ESP32 `data.boolData()` parser would fail. A separate path keeps backward compatibility.

### B. `control_screen.dart` — Auto Mode toggle

**Auto Mode switch:**
- Reads/writes `/controls/auto_mode`
- ON: the ESP32 controls the fan/pump automatically from THI
- OFF: fan/pump only from Flutter or the Nextion (manual)
- Shows the active thresholds (thiNormal, thiDanger) from the ESP32

### C. `settings_screen.dart` — Option A (2 sliders)

**THI thresholds — from 3 sliders to 2:**
| Slider | Default | Sent to the ESP32 | Meaning |
|--------|---------|-----------------|------|
| Fan ON (Normal → Warning) | 72.0 | `/controls/thi_normal` | THI ≥ this value → fan on |
| Pump ON (Warning → Danger) | 78.0 | `/controls/thi_danger` | THI ≥ this value → fan + pump |

**"Sync to ESP32" button:**
- Enabled only when the ESP32 is online (detected from `/sensor_data/online`)
- Sends `thi_normal` and `thi_danger` to Firebase `/controls`
- The ESP32 receives them through the stream and applies the new thresholds immediately

### D. `dashboard_screen.dart` — thresholds from the ESP32

The Dashboard subscribes to `/controls` to read `thi_normal` and `thi_danger` directly from the ESP32. If the ESP32 has not yet sent thresholds (e.g. just booted), it falls back to SharedPreferences.

### E. History CSV export

A download button in the History screen header copies all displayed data to the clipboard as CSV:

```
time,temperature,humidity,ammonia,thi,fan,pump
14:00,28.5,70,12,74.1,0,0
14:05,28.7,69,12,74.3,1,0
...
```

Paste into Excel or Notepad → save as `.csv`. No new dependencies (uses Flutter's `Clipboard`).

---

## Firebase nodes — Flutter side

### Written by Flutter:

```
/controls/fan               = bool          (fan command)
/controls/pump              = bool          (pump command)
/controls/feed_now          = bool          (feeder trigger)
/controls/auto_mode         = bool          (automatic climate toggle)
/controls/thi_normal        = double        (fan threshold — from settings)
/controls/thi_danger        = double        (pump threshold — from settings)
/controls/fan_sent_at       = timestamp     (when Flutter sent the fan command)
/controls/pump_sent_at      = timestamp     (when Flutter sent the pump command)
```

### Read by Flutter:

```
/sensor_data/*              = real-time KPIs (temperature, humidity, THI, ammonia, relay status)
/controls/*                 = real-time control sync (fan, pump, auto_mode, thresholds)
/history/YYYY-MM-DD/HH:MM   = history data (charts + statistics + CSV export)
```

---

## The 6 experiments — Flutter side (as planned at the time)

### Experiment 1 — Functional validation

> Note: the **Test Mode** toggle was removed from the app. If `/test_log` logging is still needed,
> set `/controls/test_mode = true` manually in the Firebase Console.

1. Set `/controls/test_mode = true` in the Firebase Console
2. Exercise each feature repeatedly:
   - Toggle the fan ON/OFF from Flutter
   - Toggle the pump ON/OFF from Flutter
   - Press the Feed button
   - Check the dashboard sensor readings
3. The ESP32 logs pass/fail to `/test_log` automatically
4. When finished, set `/controls/test_mode = false` to save quota
5. Success rate = pass / total × 100%

### Experiment 2 — Sensor accuracy

1. Let the system run normally and note the start time (WIB)
2. Read the reference thermometer manually every 5 minutes
3. DHT22 data is stored automatically in `/history`
4. **Export CSV:** open the History screen → choose a period → press the download button
5. Paste the CSV into Excel → merge with the manual reference data → compute MAE/MAPE/RMSE

### Experiment 3 — Automatic climate control

1. Open the **Control screen** → make sure **Auto Mode** = ON
2. Open the **Settings screen** → set the thresholds → press **Sync to ESP32**
3. Raise the temperature artificially (heat lamp near the DHT22)
4. Observe:
   - Dashboard: the status banner changes Normal → Warning → Danger
   - Control screen: relayFan/relayPump change according to the thresholds
   - ESP32 Serial Monitor: log `[AUTO] THI=... → Fan ON`
5. Transitions are logged automatically in `/control_log`
6. Decision accuracy = correct transitions / total transitions × 100%

### Experiment 4 — Communication reliability

1. Let the system run normally
2. No special Flutter interaction is needed
3. The ESP32 logs disconnects/reconnects automatically in `/connection_status`
4. Check `/heartbeat` for uptime gaps
5. Check the `seq` field in `/sensor_data` for data continuity

### Experiment 5 — Dual-interface synchronisation

1. Send commands from the **Control screen** (toggle fan/pump)
2. Flutter records `sent_at` in `/controls/fan_sent_at`
3. The ESP32 records receipt in `/sync_log/{n}`
4. The ESP32 records execution in `/sensor_data/relay_fan`
5. Delay = epoch difference between nodes
6. Bidirectional consistency = whether all interfaces show the same state at the same time

### Experiment 6 — Long-term stability

1. No special Flutter interaction is needed
2. Let the system run for 3–7 days
3. The ESP32 records:
   - `/system_log` — every boot + reset reason
   - `/heartbeat` — uptime, RSSI, free heap every minute
   - `/connection_status` — total disconnect count
4. The Dashboard and History screens can still be opened for monitoring

---

## Methodology notes (at the time)

1. **Separate `sent_at` path:** the Flutter command timestamp is recorded in `/controls/{key}_sent_at` (server-side timestamp via `ServerValue.timestamp`), not inside the control node, so the ESP32 `boolData()` parsing keeps working.

2. **Threshold sync:** THI thresholds are set from the Flutter Settings screen, sent to the ESP32 via the Firebase stream, and applied in real time by `autoClimateControl()`. The same thresholds are shown on the Dashboard and Control screens.

3. **CSV export:** history data is exported by copying to the clipboard; users paste it into Excel for MAE/MAPE/RMSE analysis. The data is not modified; the CSV contains time, temperature, humidity, ammonia, THI, fan, pump.

4. **Test mode:** pass/fail logging is gated by the `testMode` flag (default `false`). Since the app toggle was removed, the flag is set manually in the Firebase Console. When inactive, the ESP32 does not write to `/test_log` (saves Firebase quota).

5. **Auto mode:** with `autoMode=OFF` the ESP32 does not touch the relays — all control is manual from Flutter/Nextion. With `autoMode=ON`, automatic climate control is active, but manual commands from Flutter/Nextion are still processed (the automatic controller overrides them within ≤ 5 seconds if THI is below the threshold).
