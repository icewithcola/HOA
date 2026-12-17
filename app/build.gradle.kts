import java.time.LocalDateTime
import java.time.format.DateTimeFormatter

plugins {
    alias(libs.plugins.android.application)
    alias(libs.plugins.kotlin.android)
}

android {
    namespace = "app.hackeris.hoa"
    compileSdk = 34

    defaultConfig {
        applicationId = "app.hackeris.hoa"
        minSdk = 30
        targetSdk = 33
        // 版本号编制规则:
        //   release.sh 发布: versionName = YY.M.D.B, versionCode = YYMMDDBBB (B 为当日发布序号)
        //   本地默认构建:    versionName = YY.M.D.HHMM, versionCode = YYMMDDTTT (TTT = 当日秒数 / 87, 000..993)
        val defaultBuildDateTime = LocalDateTime.now()
        val defaultYy = defaultBuildDateTime.year % 100
        val defaultTimeSlot = defaultBuildDateTime.toLocalTime().toSecondOfDay() / 87
        val defaultVersionCode = defaultYy * 10_000_000 +
            defaultBuildDateTime.monthValue * 100_000 +
            defaultBuildDateTime.dayOfMonth * 1_000 +
            defaultTimeSlot
        val defaultTimeLabel = defaultBuildDateTime.format(DateTimeFormatter.ofPattern("HHmm"))
        val defaultVersionName =
            "${defaultYy}.${defaultBuildDateTime.monthValue}.${defaultBuildDateTime.dayOfMonth}.${defaultTimeLabel}"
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
