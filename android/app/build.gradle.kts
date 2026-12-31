import java.util.Properties
import java.util.zip.ZipFile
import org.jetbrains.kotlin.gradle.tasks.KotlinCompile

buildscript {
    if (file("src/pc/google-services.json").isFile &&
        providers.gradleProperty("vigilFirebase").orNull != "false") {
        repositories { google(); mavenCentral() }
        dependencies { classpath("com.google.gms:google-services:4.4.2") }
    }
}

plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.android")
}

// A clean checkout builds offline. Never bind the test engine to the PC project.
val hasFirebase = file("src/pc/google-services.json").isFile &&
    providers.gradleProperty("vigilFirebase").orNull != "false"
if (hasFirebase) {
    apply(plugin = "com.google.gms.google-services")
    tasks.matching { it.name.startsWith("processEngine") && it.name.endsWith("GoogleServices") }
        .configureEach { enabled = false }
}
val loi = file("../../pc/loi")
val rustTarget = layout.buildDirectory.dir("cargo")
val nativeRoot = layout.buildDirectory.dir("generated/vigilpc")
val windows = System.getProperty("os.name").startsWith("Windows")
val host = when {
    windows -> "windows-x86_64"
    System.getProperty("os.name").startsWith("Mac") -> "darwin-x86_64"
    else -> "linux-x86_64"
}
val localSettings = Properties().apply {
    val config = rootProject.file("local.properties")
    if (config.isFile) config.inputStream().use { load(it) }
}
fun rustSetting(key: String): String? {
    val name = "VIGIL_$key"
    return listOf(System.getenv(name), localSettings.getProperty(name), System.getenv(key))
        .firstOrNull { !it.isNullOrBlank() }
}
val rustEnv = listOf("RUSTUP_HOME", "CARGO_HOME").associateWith { key ->
    val path = rustSetting(key)
    if (path == null || !File(path).isAbsolute || !File(path).isDirectory)
        throw GradleException("Set VIGIL_$key to an existing absolute directory in the environment or android/local.properties")
    path
}
val cargo = rustSetting("CARGO") ?: File(rustEnv.getValue("CARGO_HOME"),
    if (windows) "bin/cargo.exe" else "bin/cargo").absolutePath
fun Exec.cargoBuild(vararg options: String) {
    if (!File(cargo).isFile)
        throw GradleException("Cargo missing. Set VIGIL_CARGO to its executable path in the environment or android/local.properties")
    workingDir(loi)
    inputs.files(fileTree(loi) { include("src/**/*.rs", "Cargo.toml", "Cargo.lock", ".cargo/**", "build.rs") })
    inputs.properties(rustEnv + mapOf("cargo" to cargo, "options" to options.joinToString(" ")))
    environment(rustEnv)
    environment("CARGO_TARGET_DIR", rustTarget.get().asFile)
    commandLine(cargo, "build", "--offline", "--locked", "--lib", *options)
}

android {
    namespace = "com.vigil.engine"
    flavorDimensions += "edition"
    productFlavors {
        create("engine") { dimension = "edition" }
        create("pc") {
            dimension = "edition"
            applicationId = "com.vigil.pc"
            versionCode = 511
            versionName = "1.0.1"
        }
    }
    compileSdk = 35
    ndkVersion = "27.1.12297006"                 // từ r27 trở lên. Máy có bản khác thì đổi số này theo SDK Manager
    defaultConfig {
        applicationId = "com.vigil.engine"        // tên riêng: cài song song, không đụng app Vigil PC
        minSdk = 29                               // dưới Android 10, mỗi biến __thread là một lời gọi hàm có thể cấp bộ nhớ, không dùng được trong signal handler
        targetSdk = (providers.gradleProperty("vigilTarget").orNull ?: "34").toInt() // 34: từ 35 máy ép tràn viền mọi màn hình, chưa cần cho bản cài tay
        versionCode = 675
        versionName = "R31.5.0-preview"
        ndk { abiFilters += "arm64-v8a" }
        externalNativeBuild { cmake { targets += listOf("vigilengine", "vigilrun", "vigil-probe", "vigilnpu"); arguments += "-DANDROID_STL=none" } }
    }
    externalNativeBuild { cmake { path = file("CMakeLists.txt"); version = "3.22.1" } }
    packaging { jniLibs { useLegacyPackaging = true } } // giải nén ra nativeLibraryDir: Android chỉ cho chạy chương trình nằm ở đó
    androidResources { noCompress += "exe"; noCompress += "zip" } // wine-mono.zip (không bắt buộc) đã nén sẵn
    sourceSets.getByName("debug").assets.srcDir(file("build/qa186"))
    sourceSets.getByName("main").jniLibs.srcDir(nativeRoot)
    sourceSets.getByName("engine").java.srcDir("src/offline/kotlin")
    sourceSets.getByName("pc").java.srcDir(if (hasFirebase) "src/telemetry/kotlin" else "src/offline/kotlin")
    for (variant in listOf("engine", "pcDebug")) {
        sourceSets.maybeCreate(variant).apply {
            java.srcDir("src/tools/kotlin")
        }
    }
    buildTypes {
        getByName("release") {
            isMinifyEnabled = true
            isShrinkResources = true
            proguardFiles(getDefaultProguardFile("proguard-android-optimize.txt"), "proguard-rules.pro")
            signingConfig = signingConfigs.getByName("debug")
        } // bản cài tay
    }
    compileOptions { sourceCompatibility = JavaVersion.VERSION_17; targetCompatibility = JavaVersion.VERSION_17 }
    kotlinOptions { jvmTarget = "17" }
    lint { abortOnError = false; checkReleaseBuilds = false }
}

androidComponents.onVariants(androidComponents.selector().withName("pcRelease")) {
    it.androidResources.ignoreAssetsPatterns.add("tu-kiem")
    it.packaging.jniLibs.excludes.add("**/libvigilprobe.so")
}

val abi = "aarch64-linux-android"
val so = rustTarget.map { it.file("$abi/release/libvigilpc.so") }
val buildVigilPc = tasks.register<Exec>("buildVigilPc") {
    val version = android.ndkVersion
    val ndk = androidComponents.sdkComponents.sdkDirectory.map { it.dir("ndk/$version") }
    val linker = ndk.map { it.file("toolchains/llvm/prebuilt/$host/bin/${abi}29-clang" + if (windows) ".cmd" else "") }
    val flags = "-C link-arg=-Wl,-z,max-page-size=16384"
    cargoBuild("--target", abi, "--release")
    inputs.file(linker)
    inputs.file(ndk.map { it.file("source.properties") })
    inputs.property("flags", flags)
    outputs.file(so)
    environment("RUSTFLAGS", flags)
    doFirst { environment("CARGO_TARGET_AARCH64_LINUX_ANDROID_LINKER", linker.get().asFile.absolutePath) }
}
val packageVigilPc = tasks.register<Sync>("packageVigilPc") {
    dependsOn(buildVigilPc)
    from(so)
    into(nativeRoot.map { it.dir("arm64-v8a") })
}
tasks.matching { it.name.startsWith("merge") && it.name.endsWith("JniLibFolders") }.configureEach {
    dependsOn(packageVigilPc)
}

val hostLib = rustTarget.map { it.dir("debug") }
val buildHost = tasks.register<Exec>("buildVigilPcHost") {
    cargoBuild()
    outputs.file(hostLib.map { it.file(System.mapLibraryName("vigilpc")) })
}
tasks.register<JavaExec>("coreCheck") {
    group = "verification"
    val classes = tasks.named<KotlinCompile>("compilePcDebugKotlin")
    dependsOn(buildHost, classes)
    classpath(classes.flatMap { it.destinationDirectory }, File(Unit::class.java.protectionDomain.codeSource.location.toURI()))
    jvmArgs("-Xcheck:jni")
    systemProperty("java.library.path", hostLib.get().asFile.absolutePath)
    mainClass.set(file("src/test/CoreCheck.java").absolutePath)
}

// Bản dựng cũ thiếu libvigilrun.so thì tự kiểm không chạy được: báo ngay lúc dựng thay vì để tới lúc cài
tasks.matching { it.name.matches(Regex("assemble(Engine|Pc)(Debug|Release)")) }.configureEach {
    val apks = layout.buildDirectory.dir("outputs/apk")
    doLast {
        apks.get().asFile.walk().filter { it.extension == "apk" }.forEach { apk ->
            ZipFile(apk).use { z ->
                for (n in listOf("libvigilpc.so", "libvigilengine.so", "libvigilrun.so", "libvigilprobe.so", "libvigilnpu.so")) if (!(apk.name.startsWith("app-pc-release") && n == "libvigilprobe.so") && z.getEntry("lib/arm64-v8a/$n") == null) logger.warn("CẢNH BÁO: ${apk.name} thiếu $n, xem mục Lỗi hay gặp trong docs/CHAY-TREN-DIEN-THOAI.md")
            }
        }
    }
}

dependencies {
    testImplementation("junit:junit:4.13.2")
    if (hasFirebase) {
        add("pcImplementation", platform("com.google.firebase:firebase-bom:33.16.0"))
        add("pcImplementation", "com.google.firebase:firebase-analytics")
    }
}
