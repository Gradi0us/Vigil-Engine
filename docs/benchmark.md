# Measuring Vigil PC 1.0.1

## What the numbers mean

We tested the 64-bit Android release on a vivo X300 Pro with a Dimensity 9500, 12 GB of RAM and Android 17. Elden Ring ran from internal storage at 1280 × 720, D3D12, high performance and ASTC texture compression enabled. We walked in Limgrave facing the castle. Game state, weather, camera angle and heat can all change the result.

| Metric | First foreground | After returning from Home |
|:---|---:|---:|
| Window | 20 s | 36 s |
| Distinct presentation timestamps | 550 | 784 |
| Presented FPS | 27.50 | 21.78 |
| Engine FPS | 27.58 | 21.77 |
| P95 / longest frame interval | 49.62 / 66.16 ms | 49.63 / 132.34 ms |
| Average CPU use in equivalent cores | 4.26 | 3.66 |
| Worker runnable wait | 3.84% | 22.78% |
| CPUs observed running the seven workers | 0–6 | 0–3 |
| Engine GPU timing | 29.74 ms | 30.29 ms |
| Phone surface | 30.4 → 32.6 °C | 28.9 → 31.5 °C |
| Battery | 22.0 → 22.9 °C | 23.1 → 23.9 °C |
| Peak Android thermal status / chip sensor severity | 0 / 5 | 0 / 0 |

Each column covers one observation with frame generation and recording disabled. Treat the second as a diagnostic run. CPU and GPU intervals can overlap. Sensor severity and the system thermal status are separate readings on this phone. These short samples cannot establish sustained performance or isolate every factor behind a change.

The [chart input](../tools/chart/results.json) retains the earlier published measurements and includes the 20 one-second frame counts and five temperature samples from this release. PSS is the proportional resident memory of the engine process. The write estimate uses the change in the whole phone's Linux pgpgout counter in KiB, converted to decimal MB. Other apps contribute. Comparing totals across unequal durations can mislead.

## Recordings

We trimmed both phone captures to about 16.5 seconds, preserving presentation timing. The 1440 × 720 video canvas includes the HUD and side margins around the game. No post-production frame interpolation was applied.

| Clip | Complete engine samples | Rendered FPS | Submitted FPS with generation | Frames encoded |
|:---|---:|---:|---:|---:|
| Original | 14 | 29.02 | — | 486 |
| FluidMotion 2× | 15 | 24.90 | 49.66 | 650 |

The engine rates average full sampling intervals within the movement segment. Android screen recording can miss frames. Neither video file FPS nor the generated frame count measures input responsiveness. The two paths and starting temperatures differ.

## Repeat a capture

1. Install the APK on your test phone. Select the device with the Android SDK's `ANDROID_SERIAL` variable. Compile [vigil_clock.c](../tools/vigil_clock.c) with the Android NDK using the command in its header.
2. Start from a cool device with the previous game closed. Enable the full HUD, disable FluidMotion and load a safe open area. Keep the game in the foreground.
3. From the repository root run `python tools/vigil_frame_capture.py samples/run-a --clock vigil_clock --pc --seconds 20 --walk`. The walk sends alternating W and S keystrokes. Omit `--walk` for a stationary sample. Use a fresh prefix for each run. The capture rejects a lost foreground, changed process or gaps in the presentation history.
4. For the engine counters, save and exit, then copy the matching FPS CSV from the app's results directory to `samples/run-fps-game.csv`. The analyser pairs the run prefix and the monotonic device clock. A mismatched clock or interrupted capture invalidates a comparison.
5. Use [vigil_benchmark.py](../tools/vigil_benchmark.py) with a local manifest to create an offline HTML dashboard and CSV. Keep raw device files private. Regenerate both public SVGs with `python tools/chart/chart.py`.

For a cross-runtime comparison, alternate at least three runs per runtime with identical settings, save location, camera path and duration. Record exact runtime and driver versions, thermal readings and any launch failures. Leave missing values empty.
