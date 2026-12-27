<p align="center"><img src="docs/img/banner.svg" alt="Vigil PC" width="100%"></p>

Vigil PC plays Windows games on ARM64 Android phones. It has a small desktop, a game library and one engine underneath, [Vigil Engine](https://github.com/Gradi0us/Vigil-Engine), written for this app. There is no Wine, Box64 or DXVK inside. The download is about 6 MB.

**[Download Vigil PC 1.0](https://github.com/Gradi0us/Vigil-PC/releases/latest)**

## See it run

Both clips are Elden Ring, recorded on a vivo X300 Pro at 1280x720.

**Normal**

<a href="https://github.com/Gradi0us/Vigil-PC/releases/download/v1.0/vigil-pc-demo.mp4"><img src="docs/img/demo.webp" alt="Elden Ring in Vigil PC" width="640"></a>

**With Vigil FluidMotion 2×**, which adds a frame between every two real ones

<a href="https://github.com/Gradi0us/Vigil-PC/releases/download/v1.0/vigil-pc-fluidmotion.mp4"><img src="docs/img/fluidmotion.webp" alt="Elden Ring with FluidMotion on" width="640"></a>

Click a clip for the full video.

## How it performs

<p align="center"><picture><source media="(prefers-color-scheme: dark)" srcset="docs/img/results-dark.svg"><img src="docs/img/results-light.svg" alt="FPS, memory and storage writes for Vigil PC 1.0 and the build before it. The numbers are in the table below." width="400"></picture></p>

| Elden Ring, character moving | Before 1.0 | Vigil PC 1.0 |
|---|---|---|
| Average FPS | 25.3 | **27.0** |
| Lowest one-second FPS | 14.3 | **18.6** |
| Game memory | not measured | 5.9 GiB |
| Storage writes per run, whole phone | not measured | 574 MB |
| Wine + Box64, same conditions | not measured | |

- This is the first public version, so "Before 1.0" is our own test build with the new core balancing turned off.
- Each number comes from two 36-second runs in high performance mode, starting from a phone that had cooled down. The two 1.0 runs averaged 27.8 and 26.3 FPS.
- `gpu.astc` was on. It recompresses textures to save memory and makes them look slightly worse. It's off by default, and Elden Ring may run out of memory without it on a 12 GB phone.
- The phone slows itself down as it heats up. Straight after recording a video, the same scene ran at about 24 FPS.
- With FluidMotion on, the clip shows about 22 real frames a second turned into about 44. The counter at the top reads "real → shown".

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

Cover search sends the game's title to Steam. You can turn it off in settings.

## Build it yourself

Follow the [build and release checklist](RELEASE-CHECK.md).

Vigil PC and Vigil Engine use the [Apache License 2.0](LICENSE). See [third-party notices](THIRD-PARTY.md).
