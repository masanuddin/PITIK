# Review Batch 2 — History

Status: **visual review pending** (not yet approved).

## Rendering method

- Offscreen rendering through `flutter test` (Flutter engine, Skia) — **not** Chrome/Edge
  and **not** a real Android device. Cannot be used as evidence of performance.
- The same production widgets (`HistoryScreen`, `HistoryChartCard`, `PitikBottomNav`)
  with synthetic history from `lib/preview/preview_history.dart` — without Firebase.
- Deterministic synthetic data (daily cycle, THI from the firmware formula, 5-minute resolution;
  30 Days takes every 6th point as in `PitikRepository.selectPeriod`). **Not** prototype
  data and not real cage data.
- THI thresholds = firmware defaults 72 / 78 (from the simulated `/controls`).
- Fonts: Roboto (regular/medium/bold) & Material Icons from the Flutter SDK cache.
- Pixel ratio 2×; simulated system insets of 24 dp at the top and 24 dp at the bottom.
- Simulated clock: 4 Oct 2026 16:20:05 WIB.

## Captures

| File | Viewport (dp) | Text scale | State |
|---|---|---|---|
| b2_01_393x852_t100_24jam_atas | 393×852 | 100% | 24 Hours loaded, top part |
| b2_02_393x852_t100_24jam_thi-mq | 393×852 | 100% | THI chart (zones from thresholds) + MQ-137 (ADC) |
| b2_03_393x852_t100_24jam_bawah-statistik | 393×852 | 100% | Bottom part: calibration note + Statistics |
| b2_04_393x852_t100_readout-titik | 393×852 | 100% | After tapping the Temperature chart — readout of an actual point |
| b2_05_360x800_t100_24jam_atas | 360×800 | 100% | Navigation in one row |
| b2_06_360x800_t200_24jam_atas | 360×800 | 200% | 2×2 navigation grid; period buttons on 2 lines (break at a space) |
| b2_07_360x800_t200_24jam_bawah | 360×800 | 200% | Last content above the navigation |
| b2_08_393x852_t100_memuat-awal | 393×852 | 100% | Initial loading (static skeleton) |
| b2_09_393x852_t100_ganti-ke-7hari_data-lama-24jam | 393×852 | 100% | Loading 7 Days; chart still shown and labelled 24 Hours; CSV disabled |
| b2_10_393x852_t100_gagal-7hari_data-lama-24jam | 393×852 | 100% | 7 Days failed; 24 Hours data kept + Try Again |
| b2_11_393x852_t100_7hari_atas | 393×852 | 100% | 7 Days loaded |
| b2_12_393x852_t100_30hari_atas | 393×852 | 100% | 30 Days loaded |
| b2_13_393x852_t100_kosong | 393×852 | 100% | Empty (no zeros) |
| b2_14_393x852_t100_error-awal | 393×852 | 100% | Initial load failed + Try Again |

File names keep the original Indonesian words (`atas` = top, `bawah` = bottom, `jam` = hours, `hari` = days, `memuat` = loading, `gagal` = failed, `kosong` = empty).

## Limitations

- Not yet verified on a real Android device (DPI, OEM fonts, real gesture bar).
- Chart axis labels are capped at 1.3× scale so they fit in the chart area; the important values
  are available as full-scale text (readout and statistics).
- The shape of the 7/30 Days charts depends on real data; the synthetic data is very periodic.
