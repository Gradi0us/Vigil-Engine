<p align="center"><img src="docs/img/banner.svg" alt="Vigil PC" width="100%"></p>

Vigil PC runs Windows games locally on ARM64 Android phones. One desktop holds your library, game files and settings. [Vigil Engine](https://github.com/Gradi0us/Vigil-Engine) handles x86-64 translation, Windows APIs and graphics.

**[Download Vigil PC 1.0.1 for Android](https://github.com/Gradi0us/Vigil-PC/releases/download/v1.0.1/Vigil-PC-1.0.1.apk)** · [Release notes](https://github.com/Gradi0us/Vigil-PC/releases/tag/v1.0.1) · [SHA-256](https://github.com/Gradi0us/Vigil-PC/releases/download/v1.0.1/SHA256SUMS.txt)

## See it run

Elden Ring in Limgrave on a vivo X300 Pro. Both clips show the PC game running on the phone at 1280 × 720 in offline mode. Select either preview for the full 16.5-second recording with the in-game performance overlay.

| Original frames | Vigil FluidMotion 2× |
|:---:|:---:|
| [![Running through Limgrave with frame generation off](docs/img/demo.gif)](https://github.com/Gradi0us/Vigil-PC/releases/download/v1.0.1/vigil-pc-demo.mp4) | [![Moving and turning the camera in Limgrave with FluidMotion](docs/img/fluidmotion.gif)](https://github.com/Gradi0us/Vigil-PC/releases/download/v1.0.1/vigil-pc-fluidmotion.mp4) |
| **29.0** rendered FPS · [MP4](https://github.com/Gradi0us/Vigil-PC/releases/download/v1.0.1/vigil-pc-demo.mp4) | **24.9** rendered → **49.7** submitted FPS · [MP4](https://github.com/Gradi0us/Vigil-PC/releases/download/v1.0.1/vigil-pc-fluidmotion.mp4) |

The **FRAME GEN** tag changes the HUD counter to frames submitted for display. The recorder captured about 39 FPS in the FluidMotion clip. The GIFs use fewer frames for faster loading. The camera paths differ, so these clips illustrate motion and image quality. The benchmark below measures a separate run.

## How it performs

**27.5 FPS** over a 20-second walk with frame generation and recording off. Android's compositor reported 550 distinct presentation timestamps. The slowest second contained 26 frames. The 95th-percentile frame interval was 49.6 ms.

<p align="center"><picture><source media="(prefers-color-scheme: dark)" srcset="docs/img/results-dark.svg"><img src="docs/img/results-light.svg" alt="Elden Ring performance by build, with frame delivery and surface temperature during the 1.0.1 walk" width="960"></picture></p>

| Limgrave · 720p · D3D12 | Before 1.0 | 1.0 | **1.0.1** |
|:---|---:|---:|---:|
| Sample | 2 × 36 s | 2 × 36 s | **1 × 20 s** |
| Average FPS | 25.3 | 27.0 | **27.5** |
| Lowest one-second FPS | 14.3 | 18.6 | **26** |
| Engine memory (PSS) | — | 5.9 GiB | **5.64 GiB** |
| Whole-phone writes per run | — | 574 MB | **420 MB** |
| Surface temperature | — | — | **30.4 → 32.6 °C** |
| Battery temperature | — | — | **22.0 → 22.9 °C** |

**Test conditions.** vivo X300 Pro, Dimensity 9500, 12 GB RAM, Android 17, high performance mode, ASTC texture compression on. The [original 1.0 results](https://github.com/Gradi0us/Vigil-PC/tree/c3d5ed232fa1ee74f87f1db517246685d5da59a1) include a development build with core balancing off. The shorter 1.0.1 run uses presentation timestamps. Sampling differences limit comparisons, especially for the minimum and total writes. A dash means no measurement. [Readings and sources](tools/chart/results.json) · [Test method](docs/benchmark.md)

**Returning from Home.** In a separate 36-second sample after resuming, performance fell to **21.8 FPS**. The seven game workers ran on four CPUs and spent more time waiting. For a fresh run, save and quit to desktop, close Vigil PC in Recents and start it again.

### How it compares with Wine and Box64

| Runtime on Android | CPU and Windows APIs | Elden Ring at 720p | 95th percentile |
|:---|:---|---:|---:|
| Vigil PC 1.0.1 | Vigil Engine ARM64 translator and Windows runtime | 27.5 FPS | 49.6 ms |
| Winlator with Wine and Box64 | Box64 translator and Wine runtime | Unmeasured | Unmeasured |

We have no matching Winlator run on this phone with the same scene, settings and timing method. The earlier 25.3 FPS reading belongs to Vigil PC. A speed ratio against Winlator needs a matched run.

## Before you install

- You need an ARM64 phone with Android 10 or newer and Vulkan. Big games need a lot of memory: we tested with 12 GB of RAM.
- **We have only tested one phone**, the vivo X300 Pro (Dimensity 9500, Android 17). Nothing is written for one phone or one game, but Snapdragon, Exynos and phones with less RAM are untested.
- Many games won't run yet. Vigil PC doesn't bypass anti-cheat, so games that need it may refuse to start.
- Big games write a lot to storage because the app moves unused memory there. You can change the hourly limit, or turn it off, in **Settings > Memory**.
- FluidMotion makes motion look smoother. It doesn't make controls faster, and it can blur edges around fast movement.

## Play a game

1. Bring your own game files. Copy the whole game folder to the phone, or plug in a USB drive.
2. Open **Add game** and choose the folder or its main EXE.
3. Tap the game. Use touch, a gamepad, or a Bluetooth or USB keyboard and mouse.

Cover search is optional. When enabled, it sends the cleaned game title to Steam.

## Diagnostics

**Settings → General → Share diagnostics** is off by default. If enabled in the release build, Vigil PC sends a summary of full-screen sessions to Firebase Analytics. It includes the game name, phone model, chip, configuration, frame times, memory, temperature, pipeline work and errors. File paths, command lines and raw game logs stay on the phone. The app queues at most eight summaries for up to three days. The public source builds with reporting disabled unless you supply your own Firebase configuration.

## Build it yourself

Follow the [build and release checklist](RELEASE-CHECK.md).

Vigil PC and Vigil Engine use the [Apache License 2.0](LICENSE). See [third-party notices](THIRD-PARTY.md).
