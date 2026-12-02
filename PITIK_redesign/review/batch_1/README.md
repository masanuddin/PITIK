# Review Batch 1 — Dashboard & Bottom Navigation

Status: **visual review pending** (not yet approved).

## Rendering method

- Offscreen rendering through `flutter test` (Flutter engine, Skia) — **not** Chrome/Edge
  and **not** a real Android device. Cannot be used as evidence of performance.
- The same production widgets (`DashboardScreen`, `PitikBottomNav`) with simulated data
  from `lib/preview/preview_device.dart` — without Firebase.
- Fonts: Roboto (regular/medium/bold) & Material Icons from the Flutter SDK cache.
- Pixel ratio 2×; simulated system insets of 24 dp at the top and 24 dp at the bottom.
- Simulated clock: 4 Oct 2026 16:20:05 WIB.

## Captures

| File | Viewport (dp) | Text scale | State | Notes |
|---|---|---|---|---|
| b1_01_360x800_t100_online_atas_nav-normal | 360×800 | 100% | Online | Navigation in one row |
| b1_02_360x800_t110_online_atas_nav-fallback | 360×800 | 110% | Online | Fallback 2×2 grid (the "Pengaturan" label does not fit in one row) |
| b1_03_360x800_t150_online_atas_nav-fallback | 360×800 | 150% | Online | Fallback 2×2 grid |
| b1_04_360x800_t200_online_bawah_nav-fallback | 360×800 | 200% | Online | Bottom part; last content above the navigation |
| b1_05_393x852_t100_online_atas | 393×852 | 100% | Online | |
| b1_06_393x852_t100_online_bawah | 393×852 | 100% | Online | Bottom part (THI Monitor) |
| b1_07_393x852_t100_serverError-dataFresh_atas | 393×852 | 100% | Server error, data still fresh | After tapping "Sambungkan Ulang" (Reconnect) |
| b1_08_393x852_t100_stale_atas | 393×852 | 100% | Stale data (offline) | |

File names keep the original Indonesian words (`atas` = top, `bawah` = bottom).

## Limitations

- The test renderer does not use system fallback fonts; therefore "NH₃" is rendered as "NH3".
- Not yet verified on a real Android device (DPI, OEM fonts, real gesture bar).
