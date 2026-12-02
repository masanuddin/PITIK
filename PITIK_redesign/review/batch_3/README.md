# Review Batch 3 — Control

Status: **visual review pending** (not yet approved).

## Rendering method

- Offscreen rendering through `flutter test` (Flutter engine, Skia) — **not** a browser and
  **not** a real Android device. Cannot be used as evidence of performance.
- The same production widgets (`ControlScreen`, `PitikBottomNav`) with simulated data and commands
  from `lib/preview/preview_device.dart` + `preview_repository.dart` —
  without Firebase; commands only change a fake stream.
- Fonts: Roboto (regular/medium/bold) & Material Icons from the Flutter SDK cache.
- Pixel ratio 2×; simulated system insets of 24 dp at the top and 24 dp at the bottom.
- Simulated clock: 4 Oct 2026 16:20:05 WIB. Firmware default THI thresholds 72 / 78.

## Captures

| File | Viewport (dp) | Text scale | State |
|---|---|---|---|
| b3_01_393x852_t100_manual_atas | 393×852 | 100% | Online, manual — header, connection, Sensor Monitor, Climate Mode |
| b3_02_393x852_t100_manual_kipas-pompa | 393×852 | 100% | Fan & Pump + Quick Presets |
| b3_03_393x852_t100_manual_bawah-preset-pakan | 393×852 | 100% | Bottom part: Feeder above the navigation |
| b3_04_393x852_t100_otomatis_mode | 393×852 | 100% | Automatic mode active |
| b3_05_393x852_t100_otomatis_kipas-pompa | 393×852 | 100% | Fan/pump/presets locked "Controlled automatically" |
| b3_06_393x852_t100_offline_atas | 393×852 | 100% | Offline / stale data — a single offline banner |
| b3_07_393x852_t100_offline_kipas-pompa | 393×852 | 100% | Relay status "Last reported" + time |
| b3_08_393x852_t100_tamu_atas | 393×852 | 100% | Guest (view only) |
| b3_09_393x852_t100_mengirim-kipas | 393×852 | 100% | Write in progress — other controls locked |
| b3_10_393x852_t100_gagal-kirim-kipas | 393×852 | 100% | Write failed (app side) |
| b3_11_393x852_t100_permintaan-beda-status | 393×852 | 100% | Request On, relay reported Off |
| b3_12_393x852_t100_feed-now-aktif | 393×852 | 100% | feed_now = true — "Waiting for device…" |
| b3_13_393x852_t100_sensor-error_atas | 393×852 | 100% | Sensor error (DHT22) |
| b3_14_360x800_t100_manual_atas | 360×800 | 100% | Navigation in one row |
| b3_15_360x800_t200_manual_atas | 360×800 | 200% | 2×2 navigation grid |
| b3_16_360x800_t200_manual_kipas | 360×800 | 200% | Switch moves to its own row (name not squeezed) |
| b3_17_360x800_t200_manual_bawah | 360×800 | 200% | Feed button above the navigation |
| b3_18_393x852_t100_permintaan-disimpan | 393×852 | 100% | Write done ("All off" preset, no mismatch): "Request saved. Waiting for device status." |

The copy corrections made after Batch 3 was approved have been applied and all captures above were
re-rendered: write success "Request saved. Waiting for device status." /
"Feed request saved. Waiting for device.", mismatch "Waiting for device status to change.",
failure "Failed to send command. Check the connection." (The app UI itself shows these texts in Indonesian.)

File names keep the original Indonesian words (`kipas` = fan, `pompa` = pump, `pakan` = feed, `otomatis` = automatic, `tamu` = guest).

## Limitations

- Not yet verified on a real Android device (DPI, OEM fonts, real gesture bar,
  TalkBack).
- The simulated "ESP32" in the preview applies commands after 1.5 s; real timing
  depends on the firmware and network and has not been measured.
- The guest banner uses the older `GuestBanner` component (shared with Settings;
  not changed in this batch).
