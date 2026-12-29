/*
 *  Copyright (C) 2026 Qafl contributors
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 2 or (at your option)
 *  version 3 of the License.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

import org.gradle.internal.os.OperatingSystem

plugins {
    alias(libs.plugins.android.application)
    alias(libs.plugins.kotlin.android)
    alias(libs.plugins.kotlin.compose)
    alias(libs.plugins.roborazzi)
}

// The Rust core and its UniFFI bindings live next to this project.
val repoRoot: File = rootDir.resolve("../..").canonicalFile
val ffiDir: File = repoRoot.resolve("mobile/qafl-ffi")
val generatedDir: File = layout.buildDirectory.dir("generated").get().asFile
val rustJniLibs: File = generatedDir.resolve("rustJniLibs")
val uniffiKotlin: File = generatedDir.resolve("uniffi")
val qaflFonts: File = generatedDir.resolve("qaflFonts")
val qaflTestFixtures: File = generatedDir.resolve("qaflTestFixtures")
val hostLibName = when {
    OperatingSystem.current().isWindows -> "qafl_ffi.dll"
    OperatingSystem.current().isMacOsX -> "libqafl_ffi.dylib"
    else -> "libqafl_ffi.so"
}
val hostLibDir: File = ffiDir.resolve("target/release")

// Host build of the Rust library: generates the bindings and runs the
// JVM unit tests (Robolectric loads it through JNA).
val cargoHost by tasks.registering(Exec::class) {
    group = "rust"
    description = "Builds qafl-ffi for this computer (bindings and JVM tests)."
    workingDir = ffiDir
    commandLine("cargo", "build", "--release", "--locked", "--lib")
    inputs.dir(ffiDir.resolve("src"))
    inputs.dir(repoRoot.resolve("mobile/qafl-core/src"))
    inputs.file(ffiDir.resolve("Cargo.toml"))
    outputs.file(hostLibDir.resolve(hostLibName))
}

val uniffiBindings by tasks.registering(Exec::class) {
    group = "rust"
    description = "Generates the Kotlin bindings (package app.qafl.core) with UniFFI."
    dependsOn(cargoHost)
    workingDir = ffiDir
    val out = uniffiKotlin
    doFirst { out.deleteRecursively() }
    commandLine(
        "cargo", "run", "--locked", "--quiet", "--bin", "uniffi-bindgen", "--",
        "generate", "--library", hostLibDir.resolve(hostLibName).absolutePath,
        "--language", "kotlin", "--no-format", "--out-dir", out.absolutePath,
    )
    inputs.file(hostLibDir.resolve(hostLibName))
    inputs.file(ffiDir.resolve("uniffi.toml"))
    outputs.dir(out)
}

// Android builds of the Rust library, 64-bit only (MOBILE.md §2).
val cargoNdk by tasks.registering(Exec::class) {
    group = "rust"
    description = "Builds qafl-ffi for arm64-v8a and x86_64 with cargo-ndk."
    workingDir = ffiDir
    val out = rustJniLibs
    commandLine(
        "cargo", "ndk", "-t", "arm64-v8a", "-t", "x86_64", "--platform", "28",
        "-o", out.absolutePath, "build", "--release", "--locked", "--lib",
    )
    inputs.dir(ffiDir.resolve("src"))
    inputs.dir(repoRoot.resolve("mobile/qafl-core/src"))
    inputs.file(ffiDir.resolve("Cargo.toml"))
    outputs.dir(out)
}

// The same fonts as the desktop (docs/design/build_fonts.py), with their licence.
val copyFonts by tasks.registering(Copy::class) {
    from(repoRoot.resolve("share/fonts/qafl")) {
        include("QaflUI-*.ttf", "QaflArabic-*.ttf", "QaflDisplay-*.ttf", "QaflCode-*.ttf", "LICENSE.OFL.txt")
    }
    into(qaflFonts.resolve("fonts"))
}

// KeePassXC and core fixtures for the instrumented test.
val copyTestFixtures by tasks.registering(Copy::class) {
    from(repoRoot.resolve("tests/data")) {
        include("qafl-core/rust-written.kdbx", "Format400.kdbx", "KeyFileProtected.kdbx")
    }
    into(qaflTestFixtures.resolve("fixtures"))
}

// The 10,000-item vault the speed tests open (MOBILE.md §10), written by a
// qafl-ffi example so no large file sits in the repository.
val makeSpeedFixture by tasks.registering(Exec::class) {
    group = "rust"
    description = "Writes the 10,000-item vault for the speed tests."
    dependsOn(cargoHost)
    workingDir = ffiDir
    val out = qaflTestFixtures.resolve("speed/speed-10000.kdbx")
    commandLine("cargo", "run", "--release", "--locked", "--quiet", "--example", "speed_vault", "--", out.absolutePath)
    inputs.file(ffiDir.resolve("examples/speed_vault.rs"))
    outputs.file(out)
    doFirst { out.parentFile.mkdirs() }
}

// The realistic 640-item vault (about 360 items flagged by Safety, odd titles and
// missing fields) that the Safety and list tests open. Written by a qafl-ffi example
// from made-up data, so no vault sits in the repository.
val largeFixture: File = qaflTestFixtures.resolve("large/large-640.kdbx")
val makeLargeFixture by tasks.registering(Exec::class) {
    group = "rust"
    description = "Writes the 640-item test vault."
    dependsOn(cargoHost)
    workingDir = ffiDir
    commandLine("cargo", "run", "--release", "--locked", "--quiet", "--example", "large_vault", "--", largeFixture.absolutePath)
    inputs.file(ffiDir.resolve("examples/large_vault.rs"))
    outputs.file(largeFixture)
    doFirst { largeFixture.parentFile.mkdirs() }
}

// The same 640 items with a desktop-strength key derivation (Argon2id, 64 MiB,
// 2 lanes, 3 passes), for the unlock speed test on the emulator.
val largePhoneFixture: File = qaflTestFixtures.resolve("large/large-640-phone.kdbx")
val makeLargePhoneFixture by tasks.registering(Exec::class) {
    group = "rust"
    description = "Writes the 640-item test vault with a desktop-strength key derivation."
    dependsOn(cargoHost)
    workingDir = ffiDir
    commandLine("cargo", "run", "--release", "--locked", "--quiet", "--example", "large_vault", "--", largePhoneFixture.absolutePath, "phone")
    inputs.file(ffiDir.resolve("examples/large_vault.rs"))
    outputs.file(largePhoneFixture)
    doFirst { largePhoneFixture.parentFile.mkdirs() }
}

// Robolectric's Android 15 runtime, fetched by Gradle (cached, with retries) rather
// than by Robolectric itself at test time.
val robolectricRuntime: Configuration by configurations.creating
dependencies {
    robolectricRuntime("org.robolectric:android-all-instrumented:${libs.versions.robolectricAndroidAll.get()}")
}
val robolectricJars: File = generatedDir.resolve("robolectric")
val copyRobolectricRuntime by tasks.registering(Copy::class) {
    from(robolectricRuntime)
    into(robolectricJars)
}

android {
    namespace = "app.qafl"
    compileSdk = 35

    defaultConfig {
        applicationId = "app.qafl"
        minSdk = 28
        targetSdk = 35
        // Release builds pass the Qafl version (see qafl-android-release.yml).
        versionCode = (findProperty("qaflVersionCode") as String?)?.toInt() ?: 1
        versionName = (findProperty("qaflVersionName") as String?) ?: "0.1.0"
        testInstrumentationRunner = "androidx.test.runner.AndroidJUnitRunner"
        ndk {
            abiFilters += listOf("arm64-v8a", "x86_64")
        }
    }

    // The release key never enters the repository. The release workflow decodes it from a GitHub
    // secret into a temporary file and passes its path and password through the environment.
    val releaseKeystore = System.getenv("QAFL_ANDROID_KEYSTORE_FILE")
    signingConfigs {
        if (!releaseKeystore.isNullOrBlank()) {
            create("qaflRelease") {
                storeFile = file(releaseKeystore)
                storeType = "PKCS12"
                storePassword = System.getenv("QAFL_ANDROID_KEY_PASSWORD")
                keyAlias = System.getenv("QAFL_ANDROID_KEY_ALIAS") ?: "qafl"
                keyPassword = System.getenv("QAFL_ANDROID_KEY_PASSWORD")
                enableV2Signing = true
                enableV3Signing = true
            }
        }
    }

    buildTypes {
        debug {
            applicationIdSuffix = ".debug"
        }
        release {
            isMinifyEnabled = false
            if (!releaseKeystore.isNullOrBlank()) {
                signingConfig = signingConfigs.getByName("qaflRelease")
            }
        }
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }

    buildFeatures {
        compose = true
        buildConfig = true
    }

    sourceSets {
        getByName("main") {
            java.srcDir(uniffiKotlin)
            jniLibs.srcDir(rustJniLibs)
            assets.srcDir(qaflFonts)
        }
        getByName("androidTest") {
            assets.srcDir(qaflTestFixtures)
        }
    }

    packaging {
        resources.excludes += setOf("META-INF/AL2.0", "META-INF/LGPL2.1")
    }

    testOptions {
        unitTests {
            isIncludeAndroidResources = true
            all {
                it.dependsOn(cargoHost, copyRobolectricRuntime)
                it.systemProperty("robolectric.offline", "true")
                it.systemProperty("robolectric.dependency.dir", robolectricJars.absolutePath)
                it.systemProperty("jna.library.path", hostLibDir.absolutePath)
                it.systemProperty("qafl.repoRoot", repoRoot.absolutePath)
                it.systemProperty("robolectric.pixelCopyRenderMode", "hardware")
                it.maxHeapSize = "3g"
                // UniFFI's generated bindings pick android.system.SystemCleaner on SDK 33+, and
                // Robolectric's copy of it reaches into the JDK's internal cleaner factory.
                it.jvmArgs("--add-exports=java.base/jdk.internal.ref=ALL-UNNAMED")
                // The whole stack trace in the CI log, where the reports can't always be read.
                it.testLogging {
                    // Standard output too, so the timing lines of the speed tests show in the CI log.
                    events("failed", "standardOut")
                    exceptionFormat = org.gradle.api.tasks.testing.logging.TestExceptionFormat.FULL
                }
            }
        }
    }

    lint {
        abortOnError = true
        checkReleaseBuilds = false
    }
}

kotlin {
    compilerOptions {
        jvmTarget.set(org.jetbrains.kotlin.gradle.dsl.JvmTarget.JVM_17)
    }
}

tasks.named("preBuild") {
    dependsOn(uniffiBindings, cargoNdk, copyFonts, copyTestFixtures, makeSpeedFixture, makeLargeFixture, makeLargePhoneFixture)
}

roborazzi {
    outputDir.set(layout.projectDirectory.dir("src/test/screenshots"))
}

dependencies {
    implementation(platform(libs.compose.bom))
    implementation(libs.androidx.core.ktx)
    implementation(libs.androidx.activity.compose)
    implementation(libs.androidx.lifecycle.runtime.compose)
    implementation(libs.androidx.lifecycle.viewmodel.compose)
    implementation(libs.androidx.lifecycle.process)
    implementation(libs.androidx.fragment.ktx)
    implementation(libs.androidx.biometric)
    implementation(libs.androidx.autofill)
    implementation(libs.androidx.datastore.preferences)
    implementation(libs.compose.ui)
    implementation(libs.compose.ui.graphics)
    implementation(libs.compose.foundation)
    implementation(libs.compose.material3)
    implementation(libs.compose.ui.tooling.preview)
    implementation(libs.kotlinx.coroutines.android)
    implementation(libs.zxing.core)
    implementation(libs.camerax.camera2)
    implementation(libs.camerax.lifecycle)
    implementation(libs.camerax.view)
    implementation(libs.androidx.credentials)
    implementation("net.java.dev.jna:jna:${libs.versions.jna.get()}@aar")
    debugImplementation(libs.compose.ui.tooling)
    debugImplementation(libs.compose.ui.test.manifest)

    testImplementation(libs.junit)
    testImplementation(libs.jna)
    testImplementation(libs.robolectric)
    testImplementation(libs.androidx.test.core)
    testImplementation(libs.androidx.test.ext.junit)
    testImplementation(libs.kotlinx.coroutines.test)
    testImplementation(platform(libs.compose.bom))
    testImplementation(libs.compose.ui.test.junit4)
    testImplementation(libs.roborazzi)
    testImplementation(libs.roborazzi.compose)
    testImplementation(libs.roborazzi.junit.rule)

    androidTestImplementation(libs.androidx.test.core)
    androidTestImplementation(libs.androidx.test.ext.junit)
    androidTestImplementation(libs.androidx.test.runner)
    androidTestImplementation(libs.androidx.metrics.performance)
    androidTestImplementation(platform(libs.compose.bom))
    androidTestImplementation(libs.compose.ui.test.junit4)
    androidTestImplementation(libs.kotlinx.coroutines.test)
}
