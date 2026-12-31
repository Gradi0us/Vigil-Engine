# Release checklist

- [ ] Review the exported tree, LICENSE, NOTICE, generated data provenance, toolchain notices and dependencies. Check the wrapper against a trusted distribution. Exclude credentials, device logs and personal files.
- [ ] Install JDK 17, Android SDK 35, NDK 27.1.12297006, CMake 3.22.1 and Rust with the aarch64-linux-android target. Set ANDROID_HOME or sdk.dir in android/local.properties.
- [ ] Set VIGIL_RUSTUP_HOME and VIGIL_CARGO_HOME to absolute directories in the environment or android/local.properties. Use forward slashes on Windows. Standard RUSTUP_HOME and CARGO_HOME are fallbacks. Use VIGIL_CARGO for a custom executable.
- [ ] From android run `./gradlew :app:assemblePcRelease` (gradlew.bat on Windows). The public tree targets pcRelease and omits debug EXE fixtures.
- [ ] Run `./gradlew :app:testPcDebugUnitTest` and `python -m unittest discover -s tools -p test_vigil_frame_report.py` from the Android directory and repository root respectively.
- [ ] The default checkout uses the offline report delivery implementation. For a distribution with Analytics, supply your own ignored `android/app/src/pc/google-services.json` for `com.vigil.pc`. Use `-PvigilFirebase=false` to force an offline build. Check consent, opt-out, offline delivery and the merged permissions before shipping.
- [ ] Inspect the APK for com.vigil.pc, arm64-v8a, libvigilengine.so, libvigilrun.so and libvigilpc.so. Check that test assets, probe and NPU test libraries are absent. Compare the dependency report with THIRD-PARTY.md.
- [ ] Replace local debug signing before distribution. Verify the final signer with apksigner and check alignment with zipalign.
- [ ] Test fresh install and upgrade on ARM64 phones with 4 KiB and 16 KiB pages. Check both languages, library, USB, offline covers, launch, exit and save backup/restore.
- [ ] Run `python tools/chart/chart.py --self-test` and `python tools/chart/chart.py`. Review both SVGs. Leave unknown readings null and cite the source of every reading. Review release notes and APK checksum before publishing.
