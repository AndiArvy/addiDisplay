plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.android")
}
val brandingResources = layout.buildDirectory.dir("generated/res/branding")
val licenseAssets = layout.buildDirectory.dir("generated/assets/licenses")
val generateBrandingResources by tasks.registering(Sync::class) {
    val logoName = "brand_logo.jpg"
    inputs.property("logoName", logoName)
    from(rootProject.file("../image")) {
        include("logo.png")
        // The shared logo contains JPEG data. AAPT2 checks the extension in release builds.
        rename { logoName }
    }
    into(brandingResources.map { it.dir("drawable-nodpi") })
}
val generateLicenseAssets by tasks.registering(Sync::class) {
    from(rootProject.file("../LICENSE"))
    from(rootProject.file("../LICENSES")) {
        include("*.txt")
        into("LICENSES")
    }
    from(rootProject.file("../LICENSES/third-party")) {
        into("third-party")
    }
    into(licenseAssets)
}
android {
    buildFeatures { buildConfig = true }
    namespace = "dev.addidisplay"
    compileSdk = 35
    buildToolsVersion = "35.0.0"
    defaultConfig {
        applicationId = "dev.addidisplay"
        minSdk = 31
        targetSdk = 35
        versionCode = 22
        versionName = "0.8.0"
        testInstrumentationRunner = "dev.addidisplay.ProfileChangeInstrumentation"
    }
    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
    kotlinOptions { jvmTarget = "17" }
    sourceSets.getByName("main").res.srcDir(brandingResources)
    sourceSets.getByName("main").assets.srcDir(licenseAssets)
}
tasks.named("preBuild") { dependsOn(generateBrandingResources, generateLicenseAssets) }
dependencies {
    implementation("androidx.core:core:1.15.0")
    implementation("com.journeyapps:zxing-android-embedded:4.3.0")
}
