plugins {
    id("com.android.library")
    id("org.jetbrains.kotlin.android")
}
android {
    namespace = "com.vigil.engine"
    compileSdk = 35
    ndkVersion = "27.1.12297006"
    defaultConfig {
        minSdk = 29
        ndk { abiFilters += "arm64-v8a" }
        externalNativeBuild { cmake { targets += listOf("vigilengine", "vigilrun"); arguments += "-DANDROID_STL=none" } }
        consumerProguardFiles("consumer-rules.pro")
    }
    externalNativeBuild { cmake { path = file("../CMakeLists.txt"); version = "3.22.1" } }
    compileOptions { sourceCompatibility = JavaVersion.VERSION_17; targetCompatibility = JavaVersion.VERSION_17 }
    kotlinOptions { jvmTarget = "17" }
    sourceSets.getByName("main").res.srcDirs("../app/src/main/res")
    sourceSets.getByName("main").assets.srcDir(layout.buildDirectory.dir("runtimeAssets"))
    sourceSets.getByName("main").jniLibs.srcDir(project(":app").layout.buildDirectory.dir("generated/vigilpc"))
}

tasks.matching { it.name.startsWith("merge") && it.name.endsWith("JniLibFolders") }.configureEach {
    dependsOn(":app:packageVigilPc")
}

val runtimeAssets by tasks.registering(Copy::class) {
    from("../app/src/main/assets/moi-truong.json")
    into(layout.buildDirectory.dir("runtimeAssets"))
}
tasks.named("preBuild") { dependsOn(runtimeAssets) }

kotlin.sourceSets.getByName("main").kotlin.srcDirs("../app/src/main/kotlin", "../app/src/offline/kotlin")
tasks.withType<org.jetbrains.kotlin.gradle.tasks.KotlinCompile>().configureEach {
    exclude("**/MainActivity.kt", "**/SelfTest.kt", "**/Tune.kt")
}
