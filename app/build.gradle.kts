import java.io.File
import java.util.Properties

plugins {
    alias(libs.plugins.android.application)
    alias(libs.plugins.kotlin.android)
}

android {
    namespace = "com.conanizer.pockettracker"
    compileSdk {
        version = release(36)
    }
    // Must match `ndk:` in the F-Droid recipe — its offline builder provisions exactly this version.
    ndkVersion = "27.0.12077973"

    // Release signing reads the gitignored keystore.properties; without it (a fresh clone, CI) the
    // release build falls back to the debug key.
    val keystorePropertiesFile = rootProject.file("keystore.properties")
    val keystoreProperties = Properties().apply {
        if (keystorePropertiesFile.exists()) keystorePropertiesFile.inputStream().use { load(it) }
    }

    // The performance log's server (docs/perf-log.md), from the environment. Empty: the app asks for no
    // network permission and sends nothing.
    val perfUrl = providers.environmentVariable("TT_PERF_URL").orNull.orEmpty()
    if (perfUrl.isNotEmpty()) {
        sourceSets.getByName("debug").manifest.srcFile("src/perf/AndroidManifest.xml")
        sourceSets.getByName("release").manifest.srcFile("src/perf/AndroidManifest.xml")
    }

    defaultConfig {
        // Plain HTTP only for an http:// server, such as one on a private network.
        manifestPlaceholders["ptCleartext"] = perfUrl.startsWith("http://").toString()
        // `-PptTabletop` builds the TABLETOP app: the same code under its own ID, name and icon.
        applicationId = "com.conanizer.pockettracker" +
            if (providers.gradleProperty("ptTabletop").isPresent) ".tabletop" else ""
        minSdk = 26
        // Phone test builds target 35: Android 17 then lets Obtainium install an update without a tap.
        targetSdk = if (providers.gradleProperty("ptTestBuild").isPresent) 35 else 34
        // Hand-bumped per release: 990 = 0.9.9, 994 = 0.9.9.4, 1000 = 1.0.0 next. F-Droid's update check and
        // the changelog file name (changelogs/<versionCode>.txt) need a literal value.
        versionCode = 995
        versionName = "0.9.9.5"

        ndk {
            // `-PptAbi=arm64-v8a` builds one ABI. Not `android.injected.build.abi`: that one is Android
            // Studio's, and it marks the APK testOnly, which a phone's installer refuses.
            abiFilters += providers.gradleProperty("ptAbi").orNull?.split(",") ?: listOf("arm64-v8a", "x86_64")
        }

        externalNativeBuild {
            cmake {
                // Shared STL, as Oboe requires.
                // ⚠️ Android 15+ devices with 16 KB pages refuse a library aligned to 4 KB — the app
                // would not start. The NDK option expands to `-Wl,-z,max-page-size=16384`. Only what
                // CMake builds here needs it; `libc++_shared.so` and `liboboe.so` arrive aligned.
                arguments += listOf(
                    "-DANDROID_STL=c++_shared",
                    "-DANDROID_SUPPORT_FLEXIBLE_PAGE_SIZES=ON",
                    "-DTT_PERF_URL=$perfUrl",
                )
                // CI passes `-PptWerror`; never on by default — F-Droid builds with its own NDK.
                if (project.hasProperty("ptWerror")) arguments += "-DPT_WERROR=ON"
            }
        }
    }

    externalNativeBuild {
        cmake {
            // The shared C++ core. file() is relative to app/.
            path = file("../native/CMakeLists.txt")
            version = "3.22.1"
        }
    }

    // SDL2's Java half, compiled from the vendored tree. ⚠️ Not copied: SDLActivity refuses a
    // libSDL2.so of another version, and one directory keeps the Java and C halves the same release
    // (native/CMakeLists.txt checks it too — SDL_VERSION_LOCK).
    // The TABLETOP app's name and icons. A build type's resources win over main's, and its folder
    // takes the place of src/debug/res, which names TranceTracker.
    if (providers.gradleProperty("ptTabletop").isPresent) {
        sourceSets.getByName("debug").res.setSrcDirs(listOf("src/tabletop/res"))
        sourceSets.getByName("release").res.setSrcDirs(listOf("src/tabletop/res"))
    }

    sourceSets {
        getByName("main") {
            java.srcDir("../native/vendor/SDL2/android/java")
        }
    }

    // F-Droid's scanner rejects AGP's extra "dependency metadata" signing block.
    dependenciesInfo {
        includeInApk = false
        includeInBundle = false
    }

    signingConfigs {
        // Only when keystore.properties exists.
        if (keystorePropertiesFile.exists()) {
            create("release") {
                storeFile = rootProject.file(keystoreProperties.getProperty("storeFile"))
                storePassword = keystoreProperties.getProperty("storePassword")
                keyAlias = keystoreProperties.getProperty("keyAlias")
                keyPassword = keystoreProperties.getProperty("keyPassword")
            }
        }
    }

    buildTypes {
        debug {
            // A separate package (`.debug`) so a dev build installs beside a real one instead of
            // replacing it (different signing keys). Each has its own preferences and folder grant.
            applicationIdSuffix = ".debug"
            // The number of a phone test build, for SETTINGS > BUILD (native/cmake/pt_version.cmake).
            providers.gradleProperty("ptTestBuild").orNull?.let {
                externalNativeBuild { cmake { arguments += "-DPT_TEST_BUILD=$it" } }
            }
        }
        release {
            // R8 and resource shrinking. The JNI keep rules are in proguard-rules.pro. Overlay PNGs
            // are in assets/, which resource shrinking leaves alone.
            isMinifyEnabled = true
            isShrinkResources = true
            proguardFiles(
                getDefaultProguardFile("proguard-android-optimize.txt"),
                "proguard-rules.pro"
            )
            // The release key when keystore.properties is present, else the debug key.
            signingConfig = if (keystorePropertiesFile.exists())
                signingConfigs.getByName("release")
            else
                signingConfigs.getByName("debug")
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
        prefab = true          // Oboe arrives as a Prefab package
    }
}

// Oboe (via Prefab), core-ktx (WindowCompat) and the splash-screen compat library — all the Kotlin
// side uses.
dependencies {
    implementation(libs.oboe)
    implementation(libs.androidx.core.ktx)
    implementation(libs.androidx.core.splashscreen)
}

// ─── The licence payload that ships INSIDE the APK ───────────────────────────────────────────────
//
// GPL-3.0 and BSD-3-Clause tie the notices to the artifact, not the source tree. The desktop
// packages stage this set into `licenses/` beside the executable; the APK carries it in
// `assets/licenses/`. Copied at build time, so `docs/licenses/THIRD-PARTY-NOTICES.md` stays the one
// source. `addGeneratedSourceDirectory` makes the asset merge consume this output, so no task order
// can skip it.
// ⚠️ Nothing reads these files, so a missing one breaks nothing and ships silently — a green build is
// no evidence. The release check reads every one back out of the finished APK.
abstract class StageLicenseAssets : DefaultTask() {
    // Name in the artifact → repo-relative source. ⚠️ Declared, not taken from the source: two
    // sources are both called `COPYING` (ogg, opus).
    @get:Input abstract val payload: MapProperty<String, String>

    // The sources again, so a change to a licence's content re-runs the task.
    @get:InputFiles abstract val sources: ConfigurableFileCollection

    @get:Internal abstract val repoRoot: DirectoryProperty

    // Becomes `assets/` in the APK.
    @get:OutputDirectory abstract val outputDir: DirectoryProperty

    @TaskAction
    fun stage() {
        val dir = outputDir.get().asFile.resolve("licenses")
        // Wiped first, so an entry dropped from `payload` leaves the APK too.
        dir.deleteRecursively()
        dir.mkdirs()
        val root = repoRoot.get().asFile
        payload.get().forEach { (name, rel) -> root.resolve(rel).copyTo(dir.resolve(name), overwrite = true) }
    }
}

// The set every artifact ships, from the list the desktop packaging scripts read too: its `file`
// lines, as name in the artifact → repo-relative source.
val licensePayload = rootProject.file("shell/licenses.txt").readLines()
    .map { it.trim().split(Regex("\\s+")) }
    .filter { it.size >= 3 && it[0] == "file" }
    .associate { it[2] to it[1] }

val stageLicenseAssets = tasks.register<StageLicenseAssets>("stageLicenseAssets") {
    payload.set(licensePayload)
    sources.from(licensePayload.values.map { rootProject.file(it) })
    repoRoot.set(rootProject.layout.projectDirectory)
    outputDir.set(layout.buildDirectory.dir("generated/licenseAssets"))
}

// The demo song (shell/demo-song.h), beside the factory sounds in every build. Copied at build time, so
// shell/web/demo.ptp stays the one source.
abstract class StageDemoAsset : DefaultTask() {
    @get:InputFile abstract val demo: RegularFileProperty

    // Becomes `assets/` in the APK.
    @get:OutputDirectory abstract val outputDir: DirectoryProperty

    @TaskAction
    fun stage() {
        demo.get().asFile.copyTo(outputDir.get().asFile.resolve("factory-sounds/demo.ptp"), overwrite = true)
    }
}

val stageDemoAsset = tasks.register<StageDemoAsset>("stageDemoAsset") {
    demo.set(rootProject.layout.projectDirectory.file("shell/web/demo.ptp"))
    outputDir.set(layout.buildDirectory.dir("generated/demoAsset"))
}

// The factory sounds (shell/factory-sounds.h), in every build.
abstract class StageSoundAssets : DefaultTask() {
    @get:InputDirectory abstract val sounds: DirectoryProperty

    // Becomes `assets/` in the APK.
    @get:OutputDirectory abstract val outputDir: DirectoryProperty

    @TaskAction
    fun stage() {
        val dir = outputDir.get().asFile.resolve("factory-sounds")
        dir.deleteRecursively()
        sounds.get().asFile.copyRecursively(dir)
    }
}

val stageSoundAssets = tasks.register<StageSoundAssets>("stageSoundAssets") {
    sounds.set(rootProject.layout.projectDirectory.dir("sounds"))
    outputDir.set(layout.buildDirectory.dir("generated/soundAssets"))
}

androidComponents {
    // Phone test builds (mobile-test.yml): a new number for each build, so that an updater sees it.
    // The literal versionCode above stays; `-PptTestBuild=N` overrides it in the debug build.
    onVariants(selector().withBuildType("debug")) { variant ->
        val n = providers.gradleProperty("ptTestBuild").orNull ?: return@onVariants
        variant.outputs.forEach {
            it.versionCode.set(100000 + n.toInt())
            it.versionName.set("mobile-test-$n")
        }
    }
    onVariants { variant ->
        variant.sources.assets?.addGeneratedSourceDirectory(stageDemoAsset, StageDemoAsset::outputDir)
        variant.sources.assets?.addGeneratedSourceDirectory(stageSoundAssets, StageSoundAssets::outputDir)
        variant.sources.assets?.addGeneratedSourceDirectory(
            stageLicenseAssets, StageLicenseAssets::outputDir
        )
    }
}
