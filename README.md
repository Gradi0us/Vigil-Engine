<p align="center"><img src="docs/anh/banner.svg" alt="Vigil Engine" width="100%"></p>

Vigil Engine lets you play Windows PC games on an ARM64 phone. Most setups stack several tools for this: Wine, Box64, DXVK, VKD3D. Vigil puts everything a game needs in one engine: memory, CPU translation, the Windows API, Direct3D, sound and gamepads. It already runs inside the Vigil PC app, and you can add it to your own Android app.

<p align="center">
<img src="docs/anh/game.gif" alt="Elden Ring running on a phone" width="480"><br>
<sub>Elden Ring in the Vigil PC app on a vivo X300 Pro, recorded on the phone while warm. The game runs at 18 to 26 FPS here, and the GIF plays at about 12.</sub>
</p>

**[Add it to your app](docs/INTEGRATION.md)** · [Run it on a phone](docs/CHAY-TREN-DIEN-THOAI.md) · [Benchmarks](docs/THONG-KE-TOI-UU.md) · [What's missing](docs/CON-THIEU.md) · [Tiếng Việt](README.vi.md)

The guide to adding it to your app is in English. The other linked docs are still in Vietnamese.

## Where it's at

**Version 1.0-rc** (December 25, 2026), a test version before 1.0. It works, but don't expect every game to run yet.

- You can load into Elden Ring and play it in the Vigil PC app, on a vivo X300 Pro (Dimensity 9500, 12 GB RAM, Android 17).
- **Memory is still the tightest part.** 1.0-rc moves the parts of a game that aren't being used out of RAM and into phone storage. Since then we've opened Elden Ring in the app five times, and Android didn't close it once. All five runs had `gpu.astc` on, a setting that recompresses textures and makes them look slightly worse. The last time we tried without it, before this version, the game didn't make it into the map.
- Opening a big game can write about 2.5 GB to your phone's storage. The hourly limit applies only to virtual RAM writes. It defaults to 32 GB, with options of 16, 32, 64 or 120 GB. Virtual RAM leaves at least 2 GB free. You can turn it off with `mem.odia=0`.
- **We've only tested on one phone.** The engine checks what your phone can do when it starts, and nothing is hard-coded for one phone or one game. But nobody has tried it on Snapdragon, Exynos or phones with less RAM yet.
- It doesn't bypass, fake or turn off anti-cheat. Games that need anti-cheat may not run.

<p align="center">
<img src="docs/anh/desktop.gif" alt="The Vigil PC desktop" width="640"><br>
<sub>The Vigil PC desktop on the same phone.</sub>
</p>

### New since 1.0-rc

- **Runtimes you can install from the app.** The Environment page lists Java, Visual C++, DirectX and others, says what each game asks for, downloads from the publisher's own site, checks the file, and remembers what it installed so you can remove it. Some of them can't run on the engine yet, and the page says so instead of pretending.
- **Java programs run.** Java 17 with a Swing window works on the phone. The engine now notices when a program rewrites its own code, which Java and Unity do all the time.
- **Vigil FluidMotion 2×** (off by default) adds a frame between every two real ones, for any game. In Elden Ring we saw 20 to 24 real frames turn into 30 to 41 shown. It costs a few real frames, adds a little input delay, and can blur edges around fast movement. The counter shows both numbers.
- **Nine resolutions**, from 848x480 to 2560x1440.
- **FPS while moving is less even than the table below.** Running into a new area in Elden Ring dropped to 9 to 16 FPS for about ten seconds, then went back to 25 to 35. We're working on it.

## Compared with Wine + Box64

We compared it with Wine 11, Box64 and VKD3D as set up in Vigil PC R11. Same phone, same spot in Elden Ring, 1280x720. Before every run we waited for the phone's skin temperature to drop below 28 °C.

| | Wine + Box64 | Vigil Engine 1.0-rc | Difference |
|---|---|---|---|
| FPS | 22.6 and 22.5 | 22.3, 23.1 and 22.5 | about the same |
| CPU time per frame | 211 ms | 187 ms | **11% less** |
| RAM and swap in use, whole phone | 13.9 GB | 13.1 GB | **6% less** |
| ARM instructions for the same x86 code (six small tests) | | | **8% to 24% fewer** |

A few things to know about these numbers:

- The memory figure for Vigil Engine comes from two of its three runs. The other one used 16.3 GB because it had hit the hourly storage limit, which was 8 GB at the time. We raised the limit to 16 GB after that.
- Vigil Engine ran in high performance mode with `gpu.astc` on, so its textures looked slightly worse than on the Wine side.
- For about the first minute Vigil Engine gets 25 to 26 FPS. Once the phone heats up, it settles around 22.
- We counted instructions on a PC, not on the phone. Fewer instructions doesn't mean it's faster by the same amount.
- We haven't compared the graphics part with DXVK and VKD3D on its own, so there's no number for that yet.

The full numbers and how we measured them are in the [benchmarks](docs/THONG-KE-TOI-UU.md).

## What's inside

| Part | What it does |
|---|---|
| Memory | Windows programs use real memory addresses on your phone. Unused parts move to storage, and freed memory goes back to the phone before it runs out |
| CPU | Turns x86-64 code into ARM64 code, keeps x86 memory ordering, and saves the result so the next launch is quicker |
| Graphics | Direct3D 8 to 12, OpenGL and Vulkan. Game shaders (DXBC and DXIL) are turned into SPIR-V |

Every speed-up has its own named switch in [`engine/toi_uu.h`](engine/toi_uu.h), so you can turn it on or off and see what it really does.

## Add it to an Android app

```groovy
// settings.gradle
include ':vigilengine'
project(':vigilengine').projectDir = file('../Vigil-Engine/android/lib')

// app/build.gradle
dependencies { implementation project(':vigilengine') }
```

```kotlin
startActivity(Launch.intent(context, File("/path/to/game.exe"), emptyList()))
```

There are a few more lines you have to set, plus file access and keeping save files safe. The [guide](docs/INTEGRATION.md) walks you through it.

## Try it on a computer

You need Ubuntu 24.04 with `gcc gcc-aarch64-linux-gnu qemu-user mingw-w64`.

```sh
cd engine
make all arm64 guest vkguest w32
./build/vigil-run build/guest/hello.exe a "b c"
./build/vigil-run --check game.exe   # lists the Windows functions the game needs that we don't have yet
make test
```

![A 3D demo from a Windows EXE, running on the ARM64 build](docs/anh/khoi-arm64.png)

## What's in this repo

| Folder | What's there |
|---|---|
| `engine/` | The engine, in C11. `vg.h` starts with a map of the files, and `CONTRACT.md` has the coding rules |
| `engine/guest/`, `engine/tests/` | Small Windows programs to test with, and the test suite |
| `android/lib/` | The Android library you add to your app |
| `android/app/` | A standalone Vigil Engine app that runs checks, benchmarks and EXE files |
| `docs/` | Guides, benchmarks and plans |

## Found a bug? Want to help?

Open an [issue](https://github.com/Gradi0us/Vigil-Engine/issues) and tell us your phone, chip and Android version, and attach the log. Please don't send game files, save files or account details.

Before you change any code, read `engine/CONTRACT.md`. We can't take code copied from Wine, ReactOS, DXVK, VKD3D, Box64, FEX or Mesa.

## License

[Apache License 2.0](LICENSE). You can use it, change it and share it, even in something you sell. Just keep the copyright notice and the [NOTICE](NOTICE) file, and say which files you changed. The Vulkan and SPIR-V headers in `android/khronos/` belong to the Khronos Group and follow the license written in each file. The Gradle Wrapper is also Apache 2.0.

This is an independent project. It has no connection to Microsoft, Valve or any game company.
