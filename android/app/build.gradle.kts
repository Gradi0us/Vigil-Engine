import java.util.zip.ZipFile

plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.android")
}

dependencies { testImplementation("junit:junit:4.13.2") }

android {
    namespace = "com.vigil.engine"
    compileSdk = 35
    ndkVersion = "27.1.12297006"                 // từ r27 trở lên. Máy có bản khác thì đổi số này theo SDK Manager
    defaultConfig {
        applicationId = "com.vigil.engine"        // tên riêng: cài song song, không đụng app Vigil PC
        minSdk = 29                               // dưới Android 10, mỗi biến __thread là một lời gọi hàm có thể cấp bộ nhớ, không dùng được trong signal handler
        targetSdk = (providers.gradleProperty("vigilTarget").orNull ?: "34").toInt() // 34: từ 35 máy ép tràn viền mọi màn hình, chưa cần cho bản cài tay
        versionCode = 501
        versionName = "1.0-rc"
        ndk { abiFilters += "arm64-v8a" }
        externalNativeBuild { cmake { targets += listOf("vigilengine", "vigilrun", "vigil-probe", "vigilnpu"); arguments += "-DANDROID_STL=none" } }
    }
    externalNativeBuild { cmake { path = file("../CMakeLists.txt"); version = "3.22.1" } }
    packaging { jniLibs { useLegacyPackaging = true } } // giải nén ra nativeLibraryDir: Android chỉ cho chạy chương trình nằm ở đó
    androidResources { noCompress += "exe" }
    buildTypes {
        getByName("release") { isMinifyEnabled = false; signingConfig = signingConfigs.getByName("debug") } // bản cài tay
    }
    compileOptions { sourceCompatibility = JavaVersion.VERSION_17; targetCompatibility = JavaVersion.VERSION_17 }
    kotlinOptions { jvmTarget = "17" }
    lint { abortOnError = false; checkReleaseBuilds = false }
}

// Bản dựng cũ thiếu libvigilrun.so thì tự kiểm không chạy được: báo ngay lúc dựng thay vì để tới lúc cài
tasks.matching { it.name == "assembleDebug" || it.name == "assembleRelease" }.configureEach {
    val apks = layout.buildDirectory.dir("outputs/apk")
    doLast {
        apks.get().asFile.walk().filter { it.extension == "apk" }.forEach { apk ->
            ZipFile(apk).use { z ->
                for (n in listOf("libvigilengine.so", "libvigilrun.so", "libvigilprobe.so", "libvigilnpu.so")) if (z.getEntry("lib/arm64-v8a/$n") == null) logger.warn("CẢNH BÁO: ${apk.name} thiếu $n, xem mục Lỗi hay gặp trong docs/CHAY-TREN-DIEN-THOAI.md")
            }
        }
    }
}
