# Add Vigil Engine to your Android app

This guide is for you if you already have an Android app and want it to open Windows EXE files. Vigil PC adds the engine in exactly this way.

The engine uses the Apache 2.0 license, so ship this repo's `LICENSE` and `NOTICE` files with your app.

## What you need

| | |
|---|---|
| Phone | ARM64, Android 10 (API 29) or newer, with Vulkan |
| Build tools | NDK 27.1.12297006, CMake 3.22.1, JDK 17, Android Gradle Plugin 8.4.2, Kotlin 2.0.21 |

These are the versions we build with. Others may work, but we haven't tried them.

## 1. Add the library

Put the two repos next to each other:

```
projects/
  YourApp/
  Vigil-Engine/
```

`settings.gradle`:

```groovy
include ':vigilengine'
project(':vigilengine').projectDir = file('../Vigil-Engine/android/lib')
```

`build.gradle` at the root:

```groovy
classpath 'com.android.tools.build:gradle:8.4.2'
classpath 'org.jetbrains.kotlin:kotlin-gradle-plugin:2.0.21'
```

`app/build.gradle`:

```groovy
android {
    defaultConfig { ndk { abiFilters 'arm64-v8a' } }
    packaging { jniLibs { useLegacyPackaging = true } }   // required
}
dependencies { implementation project(':vigilengine') }
```

Don't skip `useLegacyPackaging`. When a game starts another process, the engine runs `libvigilrun.so` as a program, so Android has to unpack that file when the app is installed.

If your app's `minSdk` is below 29, add this line to `AndroidManifest.xml`. Then check `Build.VERSION.SDK_INT >= 29` yourself before you call the engine:

```xml
<uses-sdk tools:overrideLibrary="com.vigil.engine" />
```

The game screen, the background service and the permissions the engine needs are already declared in the library. You don't have to add them again.

**If your app has its own `Application` class**, it has to extend the engine's class. That's where the engine loads its settings and libraries, before anything else:

```kotlin
class MyApp : com.vigil.engine.App() {
    override fun onCreate() {
        super.onCreate()
        if (getProcessName().endsWith(":engine")) return   // keep heavy work out of the game's process
        // your own setup
    }
}
```

```xml
<application android:name=".MyApp" tools:replace="android:name">
```

If you don't have an `Application` class, there's nothing to do here. The library also sets `allowNativeHeapPointerTagging`, `memtagMode` and `gwpAsanMode`. Please don't override those three.

## 2. Open an EXE

Kotlin:

```kotlin
import com.vigil.engine.Launch

val exe = File(path)
require(exe.isFile && exe.canRead())
startActivity(Launch.intent(this, exe, listOf("-some-argument")))
```

Java:

```java
startActivity(Launch.intent(this, exe, Collections.emptyList()));
```

- `Launch.intent` writes a config file, so call it on a background thread. Call `startActivity` on the UI thread.
- The engine runs in its own process, named `<your package>:engine`. It runs one game at a time, so check for that process before you open another game.
- If the game is outside your app's folder, your app has to ask for permission to read it. The easiest way is to copy the game into your app's own folder.

## 3. Settings for your users

| Function | What it does |
|---|---|
| `Launch.fast(c)`, `Launch.setFast(c, on)` | High performance. Uses more battery, looks the same |
| `Launch.small(c)`, `Launch.setSmall(c, on)` | Saves texture memory (`gpu.astc`). **Textures look slightly worse**, so let people turn it on themselves and tell them about it |

Changes apply the next time a game starts. The full list of switches is in [`engine/toi_uu.h`](../engine/toi_uu.h).

## 4. Save files and drive C:

The engine keeps drive `C:` in `<filesDir>/c`, and the user folder in `<filesDir>/c/Users/vigil`. Uninstalling the app deletes both, so give people a backup button.

If your app already has Wine save files, do what Vigil PC does:

1. Make one backup copy of the old saves before the engine runs for the first time.
2. Link `AppData/Roaming`, `AppData/Local`, `AppData/LocalLow`, `Documents` and `Saved Games` on the engine's drive to the same folders in Wine.
3. If there's already a real folder there, rename it and keep it. Don't delete it.

Don't open the same game in Wine and the engine at the same time. They'll overwrite each other's saves.

## 5. Check that it works

1. Start with a small EXE, like `engine/build/guest/hello.exe`, then `d3d12cube.exe`.
2. On a computer, check which Windows functions a game needs that we don't have yet: `vigil-run --check game.exe`.
3. Open the game and watch the log with `adb logcat`.

| What you see | What it usually means |
|---|---|
| `libvigilrun.so` not found, or child processes won't start | `useLegacyPackaging = true` is missing |
| Duplicate Kotlin class errors when building | Two different `kotlin-stdlib` versions. Exclude the old `kotlin-stdlib-jdk7`, `-jdk8` and `-common` |
| The game disappears while loading | Android closed it because the phone ran out of memory. Try turning on the texture memory setting |
| The first launch takes very long | It's translating code and shaders. The next launch is quicker because the result is saved |

## Not using Kotlin?

If your app is in C or C++, call the functions in [`android/vigil_android.h`](../android/vigil_android.h) directly: `vigil_start` to run a program, `vigil_surface` to hand over the drawing surface, `vigil_touch`, `vigil_key` and `vigil_pad` for input, and `vigil_frames` to count frames.
