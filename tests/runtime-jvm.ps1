# Chạy từ kho, dùng Kotlin đi kèm Gradle của dự án.
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$cache = if ($env:GRADLE_USER_HOME) { $env:GRADLE_USER_HOME } else { Join-Path $HOME ".gradle" }
$lib = (Get-ChildItem "$cache/wrapper/dists/gradle-8.14.3-bin" -Filter 'kotlin-compiler*.jar' -Recurse | Select-Object -First 1).DirectoryName
$std = (Get-ChildItem $lib -Filter 'kotlin-stdlib-2*.jar' | Select-Object -First 1).FullName
$out = "$root/android/build/runtime-tests"
$source = "$root/android/app/src/main/kotlin/com/vigil/engine/RuntimeFiles.kt"
java -cp "$lib/*" org.jetbrains.kotlin.cli.jvm.K2JVMCompiler -no-stdlib -no-reflect -classpath "$std" -d $out $source "$PSScriptRoot/RuntimeTest.kt"
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
java -cp "$out;$std" com.vigil.engine.RuntimeTestKt
exit $LASTEXITCODE
