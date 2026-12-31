# Third-party components

## PC release

- XML processing uses [Expat 2.8.2](engine/vendor/expat/README.vigil). The MIT [copyright and permission notice](engine/vendor/expat/COPYING) accompanies the sources.
- The distributed APK includes Firebase Analytics 22.5.0 (Firebase BoM 33.16.0), Google Play services measurement components and AndroidX dependencies. Collection starts disabled. See the [Firebase Android SDK](https://github.com/firebase/firebase-android-sdk) and [Google Play services terms](https://developers.google.com/android/guides/terms). Builds without Firebase configuration omit these analytics dependencies.

- The Android build uses Kotlin standard library 2.0.21 and JetBrains annotations 13.0 (Apache-2.0). R8 can remove unused code.
- The Rust library links Rust standard library code (MIT or Apache-2.0). Cargo.lock lists no external crates.
- The engine includes generated Windows API layout data derived from MinGW-w64 headers and locale tables generated from Windows APIs. The generated tables are in engine/nt_wow_tab.c and engine/nt_nls_tab.c. Keep their provenance comments.
- Android supplies platform APIs and drivers. The runtime catalog contains links and checksums. Downloaded runtimes, Steam artwork and game files are separate from the app and remain subject to their owners' terms.

## Source and build tools

- Khronos Vulkan and video headers in android/khronos use Apache-2.0. The SPIR-V headers carry their own permissive copyright and permission notices in [spirv.h](android/khronos/spirv/unified1/spirv.h) and [GLSL.std.450.h](android/khronos/spirv/unified1/GLSL.std.450.h). Preserve both notices.
- The Gradle wrapper in android/gradlew, android/gradlew.bat and android/gradle/wrapper uses Apache-2.0.

See [LICENSE](LICENSE) and [NOTICE](NOTICE).
