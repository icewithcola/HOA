import java.time.Instant
import java.time.ZoneOffset
import java.time.temporal.ChronoUnit
import org.gradle.api.provider.ValueSource
import org.gradle.api.provider.ValueSourceParameters

plugins {
    alias(libs.plugins.android.application)
    alias(libs.plugins.kotlin.android)
    alias(libs.plugins.kotlin.serialization)
}

// Reading a ValueSource during configuration invalidates a stale configuration cache.
abstract class BuildInstantSource : ValueSource<String, ValueSourceParameters.None> {
    override fun obtain(): String = Instant.now().truncatedTo(ChronoUnit.SECONDS).toString()
}

android {
    namespace = "app.hackeris.hoa"
    compileSdk = 34

    defaultConfig {
        applicationId = "app.hackeris.hoa"
        minSdk = 30
        targetSdk = 33
        // 本地与 release.sh 统一使用 UTC+8、秒级时间戳，兼容旧版 APK 升级。
        val buildInstant = Instant.parse(providers.of(BuildInstantSource::class.java) {}.get())
        val buildTime = buildInstant.atOffset(ZoneOffset.ofHours(8))
        val versionEpoch = Instant.parse("2020-01-01T00:00:00Z")
        val defaultVersionCode = Math.toIntExact(
            1_000_000_000L + buildInstant.epochSecond - versionEpoch.epochSecond
        )
        val secondsOfDay = buildTime.toLocalTime().toSecondOfDay()
        val defaultVersionName =
            "${buildTime.year % 100}.${buildTime.monthValue}.${buildTime.dayOfMonth}.${secondsOfDay.toString().padStart(5, '0')}"
        val hoaVersionCode = providers.gradleProperty("hoaVersionCode").orNull?.toIntOrNull()
            ?: System.getenv("HOA_VERSION_CODE")?.toIntOrNull()
            ?: defaultVersionCode
        val hoaVersionName = providers.gradleProperty("hoaVersionName").orNull
            ?: System.getenv("HOA_VERSION_NAME")
            ?: defaultVersionName
        versionCode = hoaVersionCode
        versionName = hoaVersionName

        testInstrumentationRunner = "androidx.test.runner.AndroidJUnitRunner"

        ndk {
            abiFilters += listOf("arm64-v8a")
        }

        externalNativeBuild {
            cmake {
                arguments += listOf("-DANDROID_STL=c++_static")
                providers.gradleProperty("hoaCompilerLauncher").orNull?.let { launcher ->
                    arguments += listOf(
                        "-DCMAKE_C_COMPILER_LAUNCHER=$launcher",
                        "-DCMAKE_CXX_COMPILER_LAUNCHER=$launcher"
                    )
                }
                if (providers.gradleProperty("hoaPortableNativeCache").orNull == "true") {
                    arguments += "-DHOA_PORTABLE_CCACHE=ON"
                }
            }
        }
    }

    externalNativeBuild {
        cmake {
            path = file("CMakeLists.txt")
            version = "3.22.1"
        }
    }

    signingConfigs {
        create("shared") {
            val ksPath = providers.gradleProperty("hoaKeystorePath").orNull
                ?: System.getenv("HOA_KEYSTORE_PATH")
            storeFile = if (!ksPath.isNullOrBlank()) rootProject.file(ksPath) else file("hoa.jks")
            storePassword = providers.gradleProperty("hoaKeystorePassword").orNull
                ?: System.getenv("HOA_KEYSTORE_PASSWORD")
                ?: "hoa123456"
            keyAlias = providers.gradleProperty("hoaKeyAlias").orNull
                ?: System.getenv("HOA_KEY_ALIAS")
                ?: "hoa"
            keyPassword = providers.gradleProperty("hoaKeyPassword").orNull
                ?: System.getenv("HOA_KEY_PASSWORD")
                ?: "hoa123456"
        }
    }

    buildTypes {
        debug {
            signingConfig = signingConfigs.getByName("shared")
        }
        release {
            isMinifyEnabled = false
            proguardFiles(
                getDefaultProguardFile("proguard-android-optimize.txt"),
                "proguard-rules.pro"
            )
            signingConfig = signingConfigs.getByName("shared")
        }
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_11
        targetCompatibility = JavaVersion.VERSION_11
    }

    kotlinOptions {
        jvmTarget = "11"
    }

    buildFeatures {
        viewBinding = true
    }

    packaging {
        jniLibs {
            useLegacyPackaging = true
            keepDebugSymbols += listOf("**/*.so")
        }
    }

    sourceSets {
        getByName("main") {
            jniLibs.srcDirs("src/main/jniLibs")
        }
    }
}

dependencies {
    implementation("io.ktor:ktor-server-cio-jvm:2.3.13")
    implementation("io.ktor:ktor-server-content-negotiation-jvm:2.3.13")
    implementation("io.ktor:ktor-serialization-kotlinx-json-jvm:2.3.13")
    implementation("org.jetbrains.kotlinx:kotlinx-serialization-json:1.6.3")
    implementation(
        fileTree(
            mapOf(
                "dir" to "libs",
                "include" to listOf("*.jar"),
                "exclude" to listOf("ace_vibrator_plugin_android.jar")
            )
        )
    )
    implementation(libs.androidx.appcompat)
    implementation(libs.androidx.constraintlayout)
    implementation(libs.androidx.core.ktx)
    implementation(libs.material)
    testImplementation(libs.junit)
    testImplementation("org.json:json:20231013")
    androidTestImplementation(libs.androidx.espresso.core)
    androidTestImplementation(libs.androidx.junit)
}
