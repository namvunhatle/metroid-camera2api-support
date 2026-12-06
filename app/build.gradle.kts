plugins {
    id("com.android.application")
}

android {
    namespace = "com.namvunhatle.camera2probe"
    compileSdk = 37

    defaultConfig {
        applicationId = "com.namvunhatle.camera2probe"
        minSdk = 29
        targetSdk = 37
        versionCode = 1
        versionName = "0.1.0"
    }

    buildTypes {
        release {
            isMinifyEnabled = false
        }
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
    // Built-in Kotlin takes jvmTarget from compileOptions.targetCompatibility (17).
}
