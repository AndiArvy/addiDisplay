plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.android")
}
val brandingResources = layout.buildDirectory.dir("generated/res/branding")
val generateBrandingResources by tasks.registering(Copy::class) {
    from(rootProject.file("../image")) {
        include("logo.png", "banner.png")
        rename { "brand_$it" }
    }
    into(brandingResources.map { it.dir("drawable-nodpi") })
}
android {
    namespace = "dev.addidisplay"
    compileSdk = 35
    buildToolsVersion = "35.0.0"
    defaultConfig {
        applicationId = "dev.addidisplay"
        minSdk = 31
        targetSdk = 35
        versionCode = 7
        versionName = "0.7.0"
        testInstrumentationRunner = "dev.addidisplay.ProfileChangeInstrumentation"
    }
    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
    kotlinOptions { jvmTarget = "17" }
    sourceSets.getByName("main").res.srcDir(brandingResources)
}
tasks.named("preBuild") { dependsOn(generateBrandingResources) }
dependencies {
    implementation("androidx.core:core:1.15.0")
    implementation("com.journeyapps:zxing-android-embedded:4.3.0")
}
