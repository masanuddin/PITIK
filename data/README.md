# Experiment data for the paper

| Path | Contents |
|---|---|
| `session1/SmartQuail_Data_Template_pew1.xlsx` | Session 1 (10 July 2026). Sheet `E2_Sensor_Accuracy` holds the 46 paired DHT22 / LEKA HM6010 readings under four conditions (ambient, heated, humidified, cooling). Other sheets hold the Session 1 schedule and earlier records. |
| `session2/Pencatatan_Eksperimen_SmartQuail_Sesi_2.xlsx` | Session 2 (20–27 November 2026). One sheet per experiment (E1, E1b, E3, E4, E5, E6) plus a change log. Sheet and column names are in Indonesian. |
| `firebase_export/` | Raw Firebase Realtime Database logs written by the firmware, exported on 2 December 2026. |

## Firebase logs

| File | Node | Fields | Used for |
|---|---|---|---|
| `control_log.json` | `/control_log` | `event`, `thi`, `fan`, `pump`, `epoch` | E3 transitions (Table 8) |
| `system_log.json` | `/system_log` | `reset_reason`, `last_stage`, `uptime_s`, `boot_epoch`, `fw` | E3/E6 reset reasons and stage codes (Table 11, A2) |
| `heartbeat_log.json` | `/heartbeat_log` | `uptime_s`, `wifi_rssi`, `free_heap`, `min_heap`, `largest`, `epoch` | E6 uptime, heap and RSSI |
| `sync_log2.json` | `/sync_log2` | `dir`, `epoch`, `ms`, `uptime_ms` | E5 command timestamps |
| `history.json` | `/history` | `t`, `h`, `a`, `thi`, `f`, `p`, `ts` | 5-minute sensor history |

Notes:

- `epoch`, `boot_epoch` and `ts` are UTC epoch seconds; local time is WIB (UTC+7).
- `last_stage` codes: 1 sensor send, 2 history, 3 heartbeat, 4 reconnect, 5 setFan/setPump, 6 control_log, 7 sync_log, 0 outside Firebase calls, 99 power-on.
- The logs cover both sessions (July and November 2026) and other periods; filter by `epoch` to select a session.
- `sync_log2` is a ring buffer whose index restarts at every boot, so older entries can be overwritten.
- `history` contains a few malformed date keys (e.g. `2000-00-00`) written by earlier firmware when the clock was not set; they are left as recorded.
- Only these nodes were exported. App account data is not included.
