# Review Batch 4 — Settings

Status: visual direction & behaviour **approved**, with final copy corrections (see below).

> **Note:** the captures in this folder were rendered BEFORE the final copy corrections and have
> not been re-rendered. Differences from the current code:
> - Save success: "Changes saved." (about 5 seconds), without a line of value details.
> - Saving: "Saving changes…"; failure: "Failed to save changes. Check the connection."
> - Static helper below the save and schedule-reset buttons: "The device will use these
>   settings when connected."
> - "Update Interval" is no longer shown (b4_09 and b4_10 still show it).
> - Cage Name description: "App display label".
>
> (The app UI itself shows these texts in Indonesian.)

## Rendering method

- Offscreen rendering through `flutter test` (Flutter engine, Skia) — **not** a browser and
  **not** a real Android device. Cannot be used as evidence of performance.
- The same production widgets (`SettingsScreen`, `PitikBottomNav`) with simulated data and writes
  from `lib/preview/` — without Firebase. Saving thresholds/schedule only changes
  a fake `/controls` stream.
- Synthetic data: phone number `+6281200001234` (not a real number), Device ID `SIMULASI-01`,
  firmware `8.4`, uptime 2 hours 17 minutes. SharedPreferences empty (default values).
- Fonts: Roboto (regular/medium/bold) & Material Icons from the Flutter SDK cache.
- Pixel ratio 2×; simulated system insets of 24 dp at the top and 24 dp at the bottom.
- Simulated clock: 4 Oct 2026 16:20:05 WIB.

## Captures

| File | Viewport (dp) | Text scale | State |
|---|---|---|---|
| b4_01_393x852_t100_peternak_atas | 393×852 | 100% | Account (masked number, Verified) + Device |
| b4_02_393x852_t100_koneksi | 393×852 | 100% | Connection + THI thresholds without changes |
| b4_03_393x852_t100_ambang_tanpa-perubahan | 393×852 | 100% | "No changes", save button disabled |
| b4_04_393x852_t100_ambang_draft | 393×852 | 100% | Draft "Not saved" + saved value |
| b4_05_393x852_t100_ambang_menyimpan | 393×852 | 100% | Saving… |
| b4_06_393x852_t100_ambang_disimpan | 393×852 | 100% | "Settings saved. Waiting for the device to apply the changes." |
| b4_07_393x852_t100_ambang_gagal | 393×852 | 100% | Save failed; draft kept |
| b4_08_393x852_t100_jadwal-pakan | 393×852 | 100% | Feeding schedule + last feed + reset |
| b4_09_393x852_t100_preferensi-placeholder | 393×852 | 100% | Disabled "Not available yet" placeholders; Update Interval static info |
| b4_10_393x852_t100_bawah-info-keluar | 393×852 | 100% | Info, Sign Out, version footer |
| b4_11_393x852_t100_tamu_atas | 393×852 | 100% | Guest mode |
| b4_12_393x852_t100_tamu_ambang | 393×852 | 100% | Guest: thresholds & schedule locked, reason readable |
| b4_13_393x852_t100_data-lama_server-terhubung | 393×852 | 100% | Device offline, server connected; "Value from the device's last report" |
| b4_14_360x800_t100_peternak_atas | 360×800 | 100% | Navigation in one row |
| b4_15_360x800_t200_ambang | 360×800 | 200% | Thresholds, 200% text |
| b4_16_360x800_t200_koneksi | 360×800 | 200% | Connection, 200% text |
| b4_17_360x800_t200_bawah | 360×800 | 200% | Sign Out & footer above the navigation |

File names keep the original Indonesian words (`ambang` = threshold, `jadwal-pakan` = feeding schedule, `koneksi` = connection, `peternak` = farmer, `tamu` = guest).

## Limitations

- Not yet verified on a real Android device (DPI, OEM fonts, TalkBack, system
  time picker, keyboard time input).
- The "PITIK v1.0.0" version is still fixed text (same as `pubspec.yaml` 1.0.0+1); it is
  not read automatically because no package-info dependency is included.
- The guest banner uses the older `GuestBanner` component (shared with Control; not changed).
- In the preview, the "Sign Out"/"Sign in with phone number" buttons call the production AuthService;
  without Firebase.initializeApp that call fails — it has no effect on any account.
