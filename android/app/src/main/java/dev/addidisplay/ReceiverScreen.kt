package dev.addidisplay

import android.animation.ValueAnimator
import android.content.Context
import android.content.pm.ActivityInfo
import android.content.res.ColorStateList
import android.graphics.Color
import android.view.Gravity
import android.view.SurfaceView
import android.view.View
import android.view.WindowInsets
import android.view.WindowInsetsController
import android.widget.*
import java.util.Locale

internal enum class Transport(val label: String, val icon: Int, val preference: String) {
    USB("USB", R.drawable.ic_usb, "usb"), WIFI("Wi-Fi", R.drawable.ic_wifi, "wifi"), ADB("ADB", R.drawable.ic_terminal, "adb");
    val optionId get() = ordinal + 1
}

internal enum class ConnectionPhase(val label: String) {
    WAITING("Waiting for connection"), DISCOVERING("Searching for PCs"), CONNECTING("Connecting"),
    INITIALIZING("Preparing display"), APPLYING("Applying display settings"), CONNECTED("Connected"),
    RECONNECTING("Reconnecting"), PAUSED("Connection paused"), FAILED("Connection failed")
}

internal class ReceiverScreen(private val activity: MainActivity, private val surface: SurfaceView,
                              initialProfile: StreamProfile, initialTransport: Transport) {
    private enum class Page { HOME, SETTINGS, DISPLAY, CONTROLS, HELP }
    private enum class Category(val label: String) { DISPLAY("Display"), APPEARANCE("Appearance"), CONNECTION("Connection"), OVERLAY("Overlay"), ABOUT("About") }
    private enum class Overlay(val value: String, val label: String) { OFF("off", "Off"), FPS("fps", "FPS only"), DETAILS("details", "Details") }

    private val prefs = activity.getSharedPreferences("settings", Context.MODE_PRIVATE)
    private var theme = AppTheme.fromPreference(prefs.getString("theme", null))
    private var overlayMode = Overlay.entries.firstOrNull { it.value == prefs.getString("overlayMode", null) }
        ?: if (prefs.getBoolean("fpsOverlay", false)) Overlay.FPS else Overlay.OFF
    var keepScreenAwake = prefs.getBoolean("keepScreenAwake", true)
        private set
    private val ui = DisplayUi(activity, paletteForTheme())
    private val root = FrameLayout(activity).apply { setBackgroundColor(Color.BLACK) }
    private val backdrop = ui.run { View(activity).themed { setBackgroundColor(palette.canvas) } }
    private val layers = FrameLayout(activity)
    var forwardTouch = true
        private set
    private val originalOrientation = activity.requestedOrientation
    private val originalBrightness = activity.window.attributes.screenBrightness
    private lateinit var brightness: View
    private lateinit var lockOrientation: Switch
    private lateinit var touch: Switch
    private lateinit var presets: Button
    private lateinit var touchMethod: RadioGroup
    private var confirmedTouch = 0
    private var syncTouch = false
    private var updatingTouch = false
    private var shared: DisplayControls? = null
    private lateinit var sharedSettings: LinearLayout
    private lateinit var quality: Spinner
    private lateinit var eco: Switch
    private lateinit var capPanel: LinearLayout
    private lateinit var manualPanel: LinearLayout
    private val cap get() = capPanel.findViewWithTag<SeekBar>("qualityCap")
    private val manual get() = manualPanel.findViewWithTag<SeekBar>("manualTarget")
    private var hidden = false

    fun restoreTemporaryControls() {
        if (!::brightness.isInitialized) return
        lockOrientation.isChecked = false
        brightness.findViewWithTag<SeekBar>("appBrightness").progress = 0
        hidden = false
    }

    fun enableControls(mode: Int, synchronized: Boolean, hasPresets: Boolean) {
        if (mode != confirmedTouch) activity.cancelRemoteTouch()
        confirmedTouch = mode
        syncTouch = synchronized
        touch.visibility = if (synchronized || mode == 1) View.VISIBLE else View.GONE
        touchMethod.visibility = if (synchronized && mode and 1 != 0) View.VISIBLE else View.GONE
        presets.visibility = if (hasPresets) View.VISIBLE else View.GONE
        if (synchronized) {
            updatingTouch = true
            forwardTouch = mode and 1 != 0
            touch.isChecked = forwardTouch
            touchMethod.check(if (mode >= 2) 2 else 1)
            updatingTouch = false
        }
    }

    private fun changeTouch(mode: Int) {
        if (updatingTouch) return
        activity.cancelRemoteTouch()
        forwardTouch = mode and 1 != 0
        if (syncTouch && !activity.requestTouch(mode)) {
            enableControls(confirmedTouch, true, presets.visibility == View.VISIBLE)
            Toast.makeText(activity, "Could not update touch. Reconnect and try again.", Toast.LENGTH_SHORT).show()
        }
    }

    fun syncDisplay(controls: DisplayControls?) {
        shared = controls
        sharedSettings.visibility = if (controls == null) View.GONE else View.VISIBLE
        if (controls != null && latencyOverride != null && latencyOverride != controls.timing) {
            prefs.edit().remove(latencyKey).apply()
            latency.setSelection(0)
        }
        controls?.let {
            quality.setSelection(it.quality)
            eco.isChecked = it.eco
            cap.progress = it.cap
            manual.progress = it.manual
        }
        presets.text = if (controls == null) "Quick Preset" else
            "Quick Preset · " + DisplayControls.names[controls.preset]
        updateApply()
    }

    private fun editedControls() = shared?.copy(quality = quality.selectedItemPosition,
        eco = eco.isChecked, cap = cap.progress, manual = manual.progress)

    private val floating = FloatingControl(activity, ui, prefs, layers)
    private var page = Page.HOME
    private var category = Category.DISPLAY
    private var settingsReturn = Page.HOME
    private var helpReturn = Page.HOME
    private var profile = initialProfile
    private var method = initialTransport
    private var phase = ConnectionPhase.WAITING
    private var performance: DisplaySample? = null
    private lateinit var latency: Spinner
    private val latencyKey get() = "latency.${method.preference}"
    val latencyOverride get() = Latency.entries.getOrNull(prefs.getInt(latencyKey, -1))
    private var lastStatus = ""
    private var technicalDetail: String? = null
    private var reconnectingNow = false
    private var decoderAvailability: Boolean? = null
    private var decoderChecked = false

    private lateinit var homePanel: LinearLayout
    private lateinit var homeOptions: LinearLayout
    private lateinit var homeConnection: LinearLayout
    private lateinit var methodHint: TextView
    private lateinit var homeProfile: Button
    private lateinit var homePage: ScrollView
    private lateinit var settingsPage: LinearLayout
    private lateinit var settingsStatus: TextView
    private lateinit var categoryContent: ScrollView
    private lateinit var categories: Map<Category, LinearLayout>
    private lateinit var categoryTabs: RadioGroup
    private lateinit var tabsScroll: HorizontalScrollView
    private lateinit var categoryRail: RadioGroup
    private lateinit var railScroll: ScrollView
    private lateinit var helpPage: ScrollView
    private lateinit var helpPanel: LinearLayout
    private lateinit var helpSteps: List<TextView>
    private lateinit var helpDecoder: TextView
    private lateinit var technical: TextView
    private lateinit var controlsLayer: FrameLayout
    private lateinit var quickPanel: ScrollView
    private lateinit var quickSession: TextView
    private lateinit var quickOverlay: Button
    private lateinit var linkTitle: TextView
    private lateinit var status: TextView
    private lateinit var inProgress: ProgressBar
    private lateinit var methodChoices: RadioGroup
    private lateinit var wifiPanel: LinearLayout
    lateinit var wifiAddress: EditText
        private set
    private lateinit var wifiSaved: TextView
    private lateinit var forgetWifi: Button
    private lateinit var findWifi: Button
    private lateinit var resumeButton: Button
    private lateinit var pauseButton: Button
    private lateinit var resolution: Spinner
    private lateinit var frameRate: Spinner
    private lateinit var applyButton: Button
    private lateinit var discardButton: Button
    private lateinit var displayFeedback: TextView
    private var savedMessage = ""
    private lateinit var fpsOverlay: TextView
    private lateinit var overlayChoices: RadioGroup
    private lateinit var controlPreview: ImageButton
    private var wide = false

    val showingVideoOnly get() = page == Page.DISPLAY

    fun create(): View = with(ui) {
        root.addView(surface, FrameLayout.LayoutParams(-1, -1, Gravity.CENTER))
        root.addView(backdrop, FrameLayout.LayoutParams(-1, -1))
        root.addView(layers, FrameLayout.LayoutParams(-1, -1))
        homePage = makeHome()
        layers.addView(homePage, FrameLayout.LayoutParams(-1, -1))
        settingsPage = makeSettings()
        layers.addView(settingsPage, FrameLayout.LayoutParams(-1, -1, Gravity.CENTER))
        helpPage = makeHelp()
        layers.addView(helpPage, FrameLayout.LayoutParams(-1, -1))
        controlsLayer = makeControls()
        layers.addView(controlsLayer, FrameLayout.LayoutParams(-1, -1))
        fpsOverlay = text("", 13f, bold = true).apply {
            tag = "displayFpsOverlay"
        }.themed {
            background = shape((palette.card and 0xffffff) or 0xf2000000.toInt(), 10, palette.line)
            setTextColor(palette.ink)
            setPadding(dp(12), dp(8), dp(12), dp(8))
        }
        layers.addView(fpsOverlay, FrameLayout.LayoutParams(-2, -2, Gravity.TOP or Gravity.START).apply {
            topMargin = dp(16); marginStart = dp(16)
        })
        floating.button.setOnClickListener { show(Page.CONTROLS) }
        layers.addView(floating.button)
        root.addOnLayoutChangeListener { _, _, _, _, _, _, _, _, _ -> layout() }
        layers.addOnLayoutChangeListener { _, _, _, _, _, _, _, _, _ -> layout() }
        layers.setOnApplyWindowInsetsListener { _, insets ->
            val insetTypes = if (immersive()) WindowInsets.Type.displayCutout() or WindowInsets.Type.mandatorySystemGestures()
                else WindowInsets.Type.systemBars() or WindowInsets.Type.displayCutout() or WindowInsets.Type.ime()
            val safe = insets.getInsets(insetTypes)
            layers.setPadding(safe.left, safe.top, safe.right, safe.bottom)
            layout()
            insets
        }
        setTransport(method)
        show(Page.HOME)
        root.addOnAttachStateChangeListener(object : View.OnAttachStateChangeListener {
            override fun onViewAttachedToWindow(view: View) {
                updateBars()
                layers.requestApplyInsets()
            }
            override fun onViewDetachedFromWindow(view: View) = Unit
        })
        root
    }

    private fun DisplayUi.makeHome(): ScrollView {
        homePanel = card().apply { tag = "connectionCard" }
        val brand = row()
        brand.addView(logo(), LinearLayout.LayoutParams(dp(44), dp(44)))
        brand.addView(heading("addiDisplay", 26f), LinearLayout.LayoutParams(0, -2, 1f).apply { marginStart = dp(12) })
        brand.addView(iconButton(R.drawable.ic_settings, "Open settings").apply {
            setOnClickListener { openSettings(Category.DISPLAY) }
        }, LinearLayout.LayoutParams(dp(48), dp(48)))
        homeOptions = column()
        homePanel.add(homeOptions)
        homeOptions.add(brand)
        homeOptions.add(heading("Connect to your PC", 21f), top = 20, bottom = 10)
        homeConnection = card(16, elevated = true)
        val connectionHeading = row()
        linkTitle = heading(phase.label, 16f).apply { accessibilityLiveRegion = View.ACCESSIBILITY_LIVE_REGION_POLITE }
        linkTitle.themed { paintLinkTitle() }
        connectionHeading.addView(linkTitle, LinearLayout.LayoutParams(0, -2, 1f))
        inProgress = ProgressBar(activity, null, android.R.attr.progressBarStyleSmall).apply {
            importantForAccessibility = View.IMPORTANT_FOR_ACCESSIBILITY_NO
            visibility = View.GONE
        }.themed { indeterminateTintList = ColorStateList.valueOf(palette.accent) }
        connectionHeading.addView(inProgress, LinearLayout.LayoutParams(dp(20), dp(20)))
        homeConnection.add(connectionHeading)
        status = text("", 14f, secondary = true).apply { tag = "connectionStatus" }
        homeConnection.add(status, top = 4)
        homePanel.add(homeConnection, top = 16)
        methodChoices = segments("Connection method", Transport.entries.map { Triple(it.optionId, it.label, it.icon) }).apply {
            tag = "connectionMethods"
            check(method.optionId)
            onSegmentSelected { id ->
                Transport.entries.firstOrNull { it.optionId == id && it != method }?.let(activity::selectTransport)
            }
        }
        homeOptions.add(methodChoices)
        methodHint = text("", 13f, secondary = true).apply { tag = "connectionHint" }
        homeOptions.add(methodHint, top = 8)
        resumeButton = button("Retry connection", DisplayUi.Action.PRIMARY).apply { setOnClickListener { activity.resumeConnection() } }
        pauseButton = button("Cancel connection").apply {
            setOnClickListener {
                if (phase == ConnectionPhase.DISCOVERING) activity.cancelWifiSearch() else activity.pauseConnection()
            }
        }
        homeConnection.add(resumeButton, top = 12)
        homeConnection.add(pauseButton, top = 8)
        homeConnection.add(makeWifi())
        homeConnection.add(button("Connection guide", DisplayUi.Action.QUIET).apply {
            setOnClickListener { openHelp() }
        }, top = 4)
        homeProfile = button(activity.getString(R.string.display_profile, profile.label)).apply {
            setOnClickListener { openSettings(Category.DISPLAY) }
        }
        homePanel.add(homeProfile, top = 12)
        return centeredScroll(homePanel)
    }

    private fun DisplayUi.makeWifi(): LinearLayout {
        wifiPanel = column()
        wifiSaved = text("", 13f, secondary = true)
        wifiPanel.add(wifiSaved, top = 12)
        wifiPanel.add(button("Scan pairing QR", DisplayUi.Action.PRIMARY).apply {
            setOnClickListener { activity.scanWifiPairing() }
        }, top = 8)
        findWifi = button("Find nearby PCs").apply { tag = "findWifiPcs"; setOnClickListener { activity.findWifiPcs() } }
        wifiPanel.add(findWifi, top = 8)
        val network = card(12, elevated = true).apply { visibility = View.GONE }
        wifiPanel.add(button("Wi-Fi options", DisplayUi.Action.QUIET).apply {
            setOnClickListener {
                val show = network.visibility != View.VISIBLE
                network.visibility = if (show) View.VISIBLE else View.GONE
                text = if (show) "Hide Wi-Fi options" else "Wi-Fi options"
            }
        }, top = 4)
        wifiAddress = addressInput("Paired PC address")
        network.add(wifiAddress)
        network.add(button("Connect to this address").apply { setOnClickListener { activity.connectToWifiAddress() } }, top = 8)
        network.add(button("Paste pairing code").apply { setOnClickListener { showPairEntry() } }, top = 8)
        forgetWifi = button("Forget paired PC", DisplayUi.Action.DANGER).apply {
            setOnClickListener {
                confirm("Forget paired PC?", "Scan the PC’s pairing QR to connect again.", "Forget PC", activity::forgetWifi)
            }
        }
        network.add(forgetWifi, top = 8)
        wifiPanel.add(network, top = 4)
        return wifiPanel
    }

    private fun DisplayUi.makeSettings(): LinearLayout {
        val layout = card(16)
        layout.add(toolbar("Settings"))
        settingsStatus = text("", 13f, secondary = true)
        layout.add(settingsStatus, top = 4, bottom = 12)
        val items = Category.entries.map { Triple(it.ordinal + 1, it.label, 0) }
        categoryTabs = segments("Settings categories", items, fullWidth = false).apply {
            tag = "settingsCategories"
            onSegmentSelected(::selectCategory)
        }
        tabsScroll = HorizontalScrollView(activity).apply {
            isFillViewport = true; isHorizontalScrollBarEnabled = false; addView(categoryTabs)
        }
        layout.add(tabsScroll, bottom = 12)
        val body = row().apply { gravity = Gravity.TOP }
        layout.addView(body, LinearLayout.LayoutParams(-1, 0, 1f))
        categoryRail = segments("Settings categories", items, vertical = true).apply {
            tag = "settingsCategoryRail"
            onSegmentSelected(::selectCategory)
        }
        railScroll = ScrollView(activity).apply { addView(categoryRail); visibility = View.GONE }
        body.addView(railScroll, LinearLayout.LayoutParams(dp(176), -1).apply { marginEnd = dp(16) })
        val groupHost = column()
        categoryContent = ScrollView(activity).apply {
            tag = "displaySettingsPanel"; isFillViewport = true; addView(groupHost)
        }
        body.addView(categoryContent, LinearLayout.LayoutParams(0, -1, 1f))
        categories = mapOf(Category.DISPLAY to displaySettings(), Category.APPEARANCE to appearanceSettings(),
            Category.CONNECTION to connectionSettings(), Category.OVERLAY to overlaySettings(), Category.ABOUT to aboutSettings())
        categories.values.forEach(groupHost::addView)
        updateCategory()
        return layout
    }

    private val scales get() = activity.modes.scales
    private var targets = emptyList<Int>()
    private var targetScale = 0
    private fun rateLabels(scale: Int): List<String> {
        targetScale = scale
        targets = listOf(0) + activity.modes.rates(scale)
        return targets.map { if (it == 0) "Auto · ${activity.modes.automatic(scale)} FPS" else "$it FPS" }
    }

    private fun setRates(scale: Int, target: Int) {
        if (scale != targetScale) {
            @Suppress("UNCHECKED_CAST")
            val adapter = frameRate.adapter as ArrayAdapter<String>
            adapter.setNotifyOnChange(false)
            adapter.clear()
            adapter.addAll(rateLabels(scale))
            adapter.notifyDataSetChanged()
        }
        frameRate.setSelection(targets.indexOf(target).coerceAtLeast(0))
    }

    private fun DisplayUi.displaySettings() = section("Display").apply {
        val sizes = scales.map { profile.copy(divisor = it).sizeLabel }
        resolution = spinner(sizes, scales.indexOf(profile.divisor), "Display resolution").apply { tag = "streamResolution" }
        add(settingSelector("Display resolution", "Percentages fit your screen. Standard 16:9 modes may have black bars.", resolution))
        addView(divider())
        frameRate = spinner(rateLabels(profile.divisor), targets.indexOf(profile.target), "Target frame rate")
            .apply { tag = "streamFps" }
        add(settingSelector("Target frame rate", "Auto uses the display and HEVC decoder limits up to 120 FPS. Higher rates need a compatible host.", frameRate))
        addView(divider())
        latency = spinner(listOf("Follow PC") + Latency.entries.map { it.label },
            (latencyOverride?.ordinal ?: -1) + 1, "Latency preset").apply { tag = "latencyPreset" }
        add(settingSelector("Latency preset", "Follow PC uses the Windows timing setting.", latency))
        sharedSettings = column().apply {
            visibility = View.GONE
            addView(divider())
            quality = spinner(DisplayControls.qualities, 0, "Streaming Quality").apply { tag = "streamQuality" }
            add(settingSelector("Streaming Quality", "Adjust compression without changing resolution or FPS.", quality))
            capPanel = controlSlider("Maximum target", "qualityCap", 3..120, 120, " Mbps") { updateApply() }
            manualPanel = controlSlider("Custom target", "manualTarget", 3..120, 40, " Mbps") { updateApply() }
            add(capPanel)
            add(manualPanel)
            eco = settingSwitch("Eco mode", false) { updateApply() }.apply { tag = "streamEco" }
            add(eco)
        }
        add(sharedSettings)
        displayFeedback = text("", 13f, secondary = true).apply { accessibilityLiveRegion = View.ACCESSIBILITY_LIVE_REGION_POLITE }
        add(displayFeedback)
        applyButton = button("Apply changes", DisplayUi.Action.PRIMARY).apply {
            tag = "connectDisplay"
            setOnClickListener {
                val divisor = scales.getOrNull(resolution.selectedItemPosition) ?: return@setOnClickListener
                val fps = targets.getOrNull(frameRate.selectedItemPosition) ?: return@setOnClickListener
                val timingChanged = latency.selectedItemPosition != (latencyOverride?.ordinal ?: -1) + 1
                prefs.edit().putInt(latencyKey, latency.selectedItemPosition - 1).apply()
                activity.applyDisplaySelection(divisor, fps, timingChanged, controls = editedControls())
            }
        }
        add(applyButton, top = 8)
        discardButton = button("Discard changes", DisplayUi.Action.QUIET).apply {
            tag = "discardDisplay"
            setOnClickListener {
                latency.setSelection((latencyOverride?.ordinal ?: -1) + 1)
                syncDisplay(shared)
                updateProfile(profile, follow = true)
                displayFeedback("")
            }
        }
        add(discardButton, top = 4)
        addView(divider())
        add(settingSwitch("Keep screen awake", keepScreenAwake) { checked ->
            keepScreenAwake = checked
            prefs.edit().putBoolean("keepScreenAwake", checked).apply()
            activity.updateWakeLock()
        })
        add(text("Keeps the screen on during a display session.", 13f, secondary = true))
        val selections = object : AdapterView.OnItemSelectedListener {
            override fun onItemSelected(parent: AdapterView<*>?, view: View?, position: Int, id: Long) {
                if (parent === resolution && scales[position] != targetScale)
                    setRates(scales[position], targets.getOrNull(frameRate.selectedItemPosition) ?: 0)
                updateApply(clearFeedback = !followsProfile())
            }
            override fun onNothingSelected(parent: AdapterView<*>?) {}
        }
        resolution.onItemSelectedListener = selections
        frameRate.onItemSelectedListener = selections
        latency.onItemSelectedListener = selections
        quality.onItemSelectedListener = selections
    }

    private fun DisplayUi.appearanceSettings() = section("Appearance").apply {
        add(heading("Theme", 15f))
        add(text("System follows Android. Your choice also changes the floating controls and FPS overlay.", 14f, secondary = true), top = 4)
        add(segments("Theme", AppTheme.entries.map { Triple(it.ordinal + 1, it.label, 0) }).apply {
            tag = "displayTheme"
            check(theme.ordinal + 1)
            onSegmentSelected { id ->
                val chosen = AppTheme.entries.getOrNull(id - 1) ?: return@onSegmentSelected
                if (theme == chosen) return@onSegmentSelected
                theme = chosen
                prefs.edit().putString("theme", theme.value).apply()
                applyPalette(paletteForTheme())
                updateBars()
            }
        }, top = 8)
        val sample = card(16).apply { tag = "themePreview" }
        sample.add(heading("Theme preview", 15f))
        sample.add(text("", 14f, bold = true).themed {
            tag = "themePreviewStatus"
            text = if (palette == AppPalette.LIGHT) "Light theme active" else "Dark theme active"
            setTextColor(palette.accent)
        }, top = 10)
        sample.add(button("Customize floating controls").apply {
            setOnClickListener { selectCategory(Category.OVERLAY.ordinal + 1) }
        }, top = 12)
        add(sample, top = 16)
    }

    private fun DisplayUi.connectionSettings() = section("Connection").apply {
        add(text("addiDisplay remembers your last connection method. A paired Wi-Fi PC reconnects automatically.", 14f, secondary = true))
        add(button("Connection help").apply { setOnClickListener { openHelp() } }, top = 12)
    }

    private fun DisplayUi.overlaySettings() = section("Overlay").apply {
        add(heading("Performance overlay", 15f))
        overlayChoices = segments("Performance overlay", Overlay.entries.map { Triple(it.ordinal + 1, it.label, 0) }).apply {
            tag = "performanceOverlayOptions"
            check(overlayMode.ordinal + 1)
            onSegmentSelected { id -> Overlay.entries.getOrNull(id - 1)?.let(::setOverlay) }
        }
        add(overlayChoices, top = 8)
        add(text("FPS counts frames shown on Android, including repeated images.", 13f, secondary = true), top = 8)
        addView(divider())
        add(heading("Floating controls", 15f))
        add(text("Drag the monitor button to move it. If hidden, use Android Back to open the controls again, even when touch forwarding is off.", 13f, secondary = true), top = 4)
        add(controlSlider("Control button size", "settingsSizeSlider", FloatingControl.sizes, floating.sizeDp, " dp") {
            floating.resize(it)
            updateControlPreview()
        }, top = 8)
        add(controlSlider("Control button opacity", "settingsOpacitySlider", FloatingControl.opacities, floating.opacity, "%") {
            floating.setControlOpacity(it)
            updateControlPreview()
        }, top = 8)

        controlPreview = iconButton(R.drawable.ic_monitor, "Floating control preview").apply {
            tag = "floatingControlPreview"
            isClickable = false; isFocusable = false; importantForAccessibility = View.IMPORTANT_FOR_ACCESSIBILITY_NO
        }
        val preview = FrameLayout(activity).apply {
            addView(controlPreview, FrameLayout.LayoutParams(dp(floating.sizeDp), dp(floating.sizeDp), Gravity.CENTER))
            layoutParams = LinearLayout.LayoutParams(-1, dp(FloatingControl.sizes.last + 12))
        }.themed { background = shape(palette.control, 12, palette.line) }
        controlPreview.themed { styleIcon(this, floating = true); updateControlPreview() }
        add(heading("Preview", 15f), top = 8, bottom = 4)
        addView(preview)

        add(text("Drag the floating button to move it while streaming.", 13f, secondary = true), top = 12)
        add(button("Reset control position", DisplayUi.Action.QUIET).apply {
            tag = "resetFloatingControl"
            setOnClickListener { floating.resetPosition() }
        }, top = 4)
    }

    private fun DisplayUi.controlSlider(label: String, sliderTag: String, range: IntRange, initial: Int,
                                        unit: String, onChanged: (Int) -> Unit) = column().apply {
        val labels = row()
        labels.addView(heading(label, 15f), LinearLayout.LayoutParams(0, -2, 1f))
        val value = text(activity.getString(R.string.slider_value, initial, unit), 14f, secondary = true)
        labels.addView(value)
        add(labels)
        addView(SeekBar(activity).apply {
            tag = sliderTag
            min = range.first; max = range.last; progress = initial
            keyProgressIncrement = if (unit == "%") 5 else 4
            contentDescription = label
            setOnSeekBarChangeListener(object : SeekBar.OnSeekBarChangeListener {
                override fun onProgressChanged(bar: SeekBar, progress: Int, fromUser: Boolean) {
                    value.text = activity.getString(R.string.slider_value, progress, unit)
                    onChanged(progress)
                }
                override fun onStartTrackingTouch(bar: SeekBar) {}
                override fun onStopTrackingTouch(bar: SeekBar) {}
            })
        }.themed {
            progressTintList = ColorStateList.valueOf(palette.accent)
            progressBackgroundTintList = ColorStateList.valueOf(palette.line)
            thumbTintList = ColorStateList.valueOf(palette.accent)
        }, LinearLayout.LayoutParams(-1, dp(48)))
    }

    private fun DisplayUi.aboutSettings() = section("About").apply {
        addView(row().apply {
            addView(logo(), LinearLayout.LayoutParams(dp(64), dp(64)))
            val identity = column()
            identity.add(heading("addiDisplay", 20f))
            val version = activity.packageManager.getPackageInfo(activity.packageName, 0).versionName
            identity.add(text("Version $version", 13f, secondary = true), top = 4)
            identity.add(text(activity.getString(R.string.author_credit), 14f), top = 4)
            addView(identity, LinearLayout.LayoutParams(0, -2, 1f).apply { marginStart = dp(12) })
        })
        add(button(activity.getString(R.string.github_developer)).apply {
            setOnClickListener { activity.openAboutLink("https://github.com/AndiArvy") }
        }, top = 16)
        add(button(activity.getString(R.string.github_support)).apply {
            setOnClickListener { activity.openAboutLink("https://github.com/sponsors/AndiArvy") }
        }, top = 8)
        add(button(activity.getString(R.string.kofi_support)).apply {
            setOnClickListener { activity.openAboutLink("https://ko-fi.com/andiarvy") }
        }, top = 8)
        add(button("Software licenses").apply { setOnClickListener { showLicenses() } }, top = 8)
    }

    private fun DisplayUi.makeHelp(): ScrollView {
        helpPanel = card()
        helpPanel.add(toolbar("Connection help"))
        helpSteps = (1..3).map { index ->
            val step = row().apply { gravity = Gravity.TOP }
            val number = text(index.toString(), 14f, bold = true).apply {
                gravity = Gravity.CENTER
            }.themed {
                background = shape(palette.selected, 16)
                setTextColor(palette.accent)
            }
            step.addView(number, LinearLayout.LayoutParams(dp(32), dp(32)))
            val detail = text("", 15f)
            step.addView(detail, LinearLayout.LayoutParams(0, -2, 1f).apply { marginStart = dp(12) })
            helpPanel.add(step, top = 16)
            detail
        }
        helpPanel.addView(divider())
        helpPanel.add(heading("Device diagnostics", 16f))
        helpDecoder = text("", 14f, secondary = true)
        helpPanel.add(helpDecoder, top = 8)
        technical = text("", 13f, secondary = true).apply { visibility = View.GONE; setTextIsSelectable(true) }
        helpPanel.add(button("Technical details", DisplayUi.Action.QUIET).apply {
            setOnClickListener {
                val show = technical.visibility != View.VISIBLE
                technical.visibility = if (show) View.VISIBLE else View.GONE
                text = if (show) "Hide technical details" else "Technical details"
                if (show) refreshHelp()
            }
        }, top = 8)
        helpPanel.add(technical)
        return centeredScroll(helpPanel)
    }

    private fun DisplayUi.makeControls(): FrameLayout {
        val layer = FrameLayout(activity).apply {
            setBackgroundColor(0x50000000); setOnClickListener { show(Page.DISPLAY) }
        }
        val content = card(16, elevated = true).apply { isClickable = true }
        val header = row()
        header.addView(heading("Display controls", 18f), LinearLayout.LayoutParams(0, -2, 1f))
        header.addView(iconButton(R.drawable.ic_close, "Close display controls").apply { setOnClickListener { show(Page.DISPLAY) } },
            LinearLayout.LayoutParams(dp(48), dp(48)))
        content.add(header)
        quickSession = text("", 14f, secondary = true)
        content.add(quickSession, top = 4)
        val shortcuts = row()
        shortcuts.addView(button("Display settings").apply {
            tag = "quickDisplaySettings"; setOnClickListener { openSettings(Category.DISPLAY) }
        }, LinearLayout.LayoutParams(0, -2, 1f).apply { marginEnd = dp(8) })
        shortcuts.addView(button("Appearance").apply {
            tag = "quickAppearanceSettings"
            setOnClickListener { openSettings(Category.APPEARANCE) }
        }, LinearLayout.LayoutParams(0, -2, 1f))
        content.add(shortcuts, top = 12)
        quickOverlay = button("").apply {
            tag = "quickFpsOverlay"
            setOnClickListener { setOverlay(if (overlayMode == Overlay.OFF) Overlay.FPS else Overlay.OFF) }
        }
        content.add(quickOverlay, top = 8)
        content.addView(divider())
        touch = settingSwitch("Forward touch to Windows", forwardTouch) {
            changeTouch((confirmedTouch and 2) or (if (it) 1 else 0))
        }.apply { tag = "quickTouch" }
        content.add(touch)
        touchMethod = segments("Touch method", listOf(Triple(1, "Windows Touch", 0), Triple(2, "Pointer", 0))).apply {
            tag = "quickTouchMethod"
            onSegmentSelected { changeTouch(if (it == 2) 3 else 1) }
        }
        content.add(touchMethod)
        lockOrientation = settingSwitch("Lock current orientation", false) {
            activity.cancelRemoteTouch()
            updateOrientation()
        }.apply { tag = "quickLock" }
        content.add(lockOrientation)
        brightness = controlSlider("App brightness", "appBrightness", 0..100, 0, "%") { value ->
            activity.window.attributes = activity.window.attributes.apply {
                screenBrightness = if (value == 0) originalBrightness else value / 100f
            }
        }
        content.add(brightness)
        content.add(text("Set to 0 to follow system brightness.", 13f, secondary = true))
        presets = button("Quick Preset").apply {
            tag = "quickPreset"
            setOnClickListener {
                dialog("Quick Preset", "Choosing a preset briefly restarts the display.") { box, popup ->
                    val active = shared
                    if (active != null) box.add(button("Custom · Edit display settings").apply {
                        setOnClickListener { popup.dismiss(); openSettings(Category.DISPLAY) }
                    }, top = 6)
                    val details = listOf("", "Eco on", "Auto quality", "Ultra Low Latency", "High quality", "Maximum quality", "Eco · 30 FPS")
                    for (id in 1..(if (active == null) 4 else 6)) {
                        val divisor = when (id) { 2 -> 85; 3 -> 75; 6 -> 2; else -> 1 }
                        val target = when (id) { 2 -> 0; 3, 5 -> 120; 6 -> 30; else -> 60 }
                        val requested = when (id) {
                            3 -> active?.gamingFps
                            5 -> active?.maxFps
                            else -> null
                        } ?: target
                        val mode = activity.modes.resolve(profile, divisor, requested)
                        val fps = mode.target
                        val fallback = if (fps != target) " (fallback)" else ""
                        val title = DisplayControls.names[id] + " · " + details[id]
                        box.add(button("$title\n" + mode.label + fallback).apply {
                            setOnClickListener {
                                popup.dismiss()
                                prefs.edit().remove(latencyKey).apply()
                                latency.setSelection(0)
                                activity.applyQuickPreset(id, divisor, fps, active)
                            }
                        }, top = 6)
                    }
                }
            }
        }
        content.addView(presets, content.indexOfChild(shortcuts))
        enableControls(0, false, false)
        content.add(button("Hide controls · Back to reveal", DisplayUi.Action.QUIET).apply {
            tag = "quickHide"
            setOnClickListener { hidden = true; show(Page.DISPLAY) }
        }, top = 4)
        content.addView(divider())
        content.add(button("Reconnect").apply {
            tag = "quickReconnect"
            setOnClickListener { activity.resumeConnection() }
        }, top = 4)
        content.add(button("Disconnect", DisplayUi.Action.DANGER).apply {
            setOnClickListener {
                confirm("Disconnect from your PC?", "Your current display session will end.", "Disconnect", activity::pauseConnection)
            }
        }, top = 8)
        content.add(button("Exit addiDisplay", DisplayUi.Action.QUIET).apply {
            setOnClickListener {
                confirm("Exit addiDisplay?", "Your current display session will be disconnected.", "Exit", activity::finish)
            }
        }, top = 4)
        quickPanel = ScrollView(activity).apply { tag = "displayQuickControls"; addView(content) }
        layer.addView(quickPanel, FrameLayout.LayoutParams(dp(344), -2, Gravity.TOP or Gravity.END).apply {
            topMargin = dp(16); bottomMargin = dp(16); marginEnd = dp(16)
        })
        return layer
    }

    private fun DisplayUi.toolbar(title: String) = row().apply {
        addView(iconButton(R.drawable.ic_back, "Back").apply { setOnClickListener { back() } },
            LinearLayout.LayoutParams(dp(48), dp(48)))
        addView(heading(title, 24f), LinearLayout.LayoutParams(0, -2, 1f).apply { marginStart = dp(12) })
    }

    private fun DisplayUi.logo() = ImageView(activity).apply {
        setImageResource(R.drawable.brand_logo)
        importantForAccessibility = View.IMPORTANT_FOR_ACCESSIBILITY_NO
        scaleType = ImageView.ScaleType.FIT_CENTER
        background = shape(Color.WHITE, 10)
        clipToOutline = true
    }

    private fun DisplayUi.section(name: String) = card(16, elevated = true).apply { add(heading(name), bottom = 12) }

    private fun DisplayUi.centeredScroll(content: View) = ScrollView(activity).apply {
        isFillViewport = true
        val frame = FrameLayout(activity).apply {
            setPadding(dp(16), dp(16), dp(16), dp(16))
            addView(content, FrameLayout.LayoutParams(-1, -2, Gravity.CENTER))
        }
        addView(frame, FrameLayout.LayoutParams(-1, -2))
    }

    private fun selectCategory(id: Int) {
        val selected = Category.entries.getOrNull(id - 1) ?: return
        if (selected == category) return
        category = selected
        updateCategory()
    }

    private fun updateCategory() {
        categories.forEach { (value, panel) -> panel.visibility = if (value == category) View.VISIBLE else View.GONE }
        val id = category.ordinal + 1
        if (categoryTabs.checkedRadioButtonId != id) categoryTabs.check(id)
        if (categoryRail.checkedRadioButtonId != id) categoryRail.check(id)
        categoryContent.scrollTo(0, 0)
        val selected = categoryTabs.findViewById<View>(id)
        selected?.post { tabsScroll.scrollTo(selected.left, 0) }
    }

    private fun openSettings(initial: Category) {
        settingsReturn = page
        category = initial
        updateCategory()
        show(Page.SETTINGS)
    }

    private fun openHelp() {
        helpReturn = page
        refreshHelp()
        helpPage.scrollTo(0, 0)
        show(Page.HELP)
    }

    fun back() {
        when (page) {
            Page.SETTINGS -> show(settingsReturn)
            Page.HELP -> show(helpReturn)
            Page.CONTROLS -> show(Page.DISPLAY)
            Page.DISPLAY -> { hidden = false; show(Page.CONTROLS) }
            Page.HOME -> when {
                phase == ConnectionPhase.DISCOVERING -> activity.cancelWifiSearch()
                isBusy() || phase == ConnectionPhase.RECONNECTING -> activity.pauseConnection()
                else -> activity.finish()
            }
        }
    }

    private fun show(next: Page) {
        if (page == Page.DISPLAY && next != Page.DISPLAY) activity.cancelRemoteTouch()
        if (page == Page.DISPLAY && next == Page.CONTROLS) quickPanel.scrollTo(0, 0)
        val viewer = next == Page.DISPLAY || next == Page.CONTROLS
        page = if (viewer && phase != ConnectionPhase.CONNECTED) Page.HOME
            else if (next == Page.HOME && phase == ConnectionPhase.CONNECTED) Page.DISPLAY
            else next
        showOnly(homePage, Page.HOME)
        showOnly(settingsPage, Page.SETTINGS)
        showOnly(helpPage, Page.HELP)
        showOnly(controlsLayer, Page.CONTROLS)
        backdrop.visibility = if (immersive()) View.GONE else View.VISIBLE
        floating.button.visibility = if (page == Page.DISPLAY && !hidden) View.VISIBLE else View.GONE
        updateOverlay()
        updateBars()
        layers.requestApplyInsets()
    }

    private fun showOnly(view: View, target: Page) {
        val visibility = if (page == target) View.VISIBLE else View.GONE
        if (view.visibility == visibility) return
        view.animate().cancel()
        view.visibility = visibility
        if (visibility == View.VISIBLE && view.isLaidOut && ValueAnimator.areAnimatorsEnabled() && !immersive()) {
            view.alpha = 0.88f
            view.animate().alpha(1f).setDuration(160).start()
        } else view.alpha = 1f
    }

    private fun immersive() = page == Page.DISPLAY || page == Page.CONTROLS

    private fun updateOrientation() {
        val target = when {
            phase != ConnectionPhase.CONNECTED -> originalOrientation
            lockOrientation.isChecked -> ActivityInfo.SCREEN_ORIENTATION_LOCKED
            else -> ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE
        }
        if (activity.requestedOrientation != target) activity.requestedOrientation = target
    }

    @Suppress("DEPRECATION")
    fun updateBars() {
        val bars = WindowInsets.Type.systemBars()
        val controller = root.windowInsetsController ?: return
        val light = WindowInsetsController.APPEARANCE_LIGHT_STATUS_BARS or WindowInsetsController.APPEARANCE_LIGHT_NAVIGATION_BARS
        controller.setSystemBarsAppearance(if (!immersive() && ui.palette == AppPalette.LIGHT) light else 0, light)
        if (android.os.Build.VERSION.SDK_INT < 35) {
            activity.window.statusBarColor = ui.palette.canvas
            activity.window.navigationBarColor = ui.palette.canvas
        }
        if (immersive()) {
            controller.systemBarsBehavior = WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
            controller.hide(bars)
        } else {
            controller.systemBarsBehavior = WindowInsetsController.BEHAVIOR_DEFAULT
            controller.show(bars)
        }
    }

    fun configurationChanged() {
        ui.applyPalette(paletteForTheme())
        updateBars()
        layout()
        layers.requestApplyInsets()
    }

    private fun paletteForTheme() = theme.resolve(activity.resources.configuration.uiMode)

    private fun layout() = with(ui) {
        val width = layers.width - layers.paddingLeft - layers.paddingRight
        if (width <= 0) return@with
        val nextWide = width >= dp(840)
        if (wide != nextWide) {
            wide = nextWide
            railScroll.visibility = if (wide) View.VISIBLE else View.GONE
            tabsScroll.visibility = if (wide) View.GONE else View.VISIBLE
        }
        val split = wide && activity.resources.configuration.fontScale <= 1.3f
        val orientation = if (split) LinearLayout.HORIZONTAL else LinearLayout.VERTICAL
        if (homePanel.orientation != orientation) {
            homePanel.orientation = orientation
            homePanel.gravity = if (split) Gravity.CENTER_VERTICAL else Gravity.TOP
            homeOptions.layoutParams = if (split) LinearLayout.LayoutParams(0, -2, 1f) else LinearLayout.LayoutParams(-1, -2)
            homeConnection.layoutParams = if (split) LinearLayout.LayoutParams(0, -2, 1f).apply { marginStart = dp(24) }
                else LinearLayout.LayoutParams(-1, -2).apply { topMargin = dp(16) }
            (homeProfile.parent as LinearLayout).removeView(homeProfile)
            if (split) homeOptions.add(homeProfile, top = 16) else homePanel.add(homeProfile, top = 12)
        }
        setWidth(homePanel, minOf(dp(if (split) 944 else 500), (width - dp(32)).coerceAtLeast(1)))
        setWidth(helpPanel, minOf(dp(640), (width - dp(32)).coerceAtLeast(1)))
        setWidth(settingsPage, minOf(dp(if (wide) 944 else 672), (width - dp(32)).coerceAtLeast(1)))
        val settingsHeight = (layers.height - layers.paddingTop - layers.paddingBottom - dp(32)).coerceAtLeast(1)
        if (settingsPage.layoutParams.height != settingsHeight)
            settingsPage.layoutParams = settingsPage.layoutParams.apply { height = settingsHeight }
        setWidth(quickPanel, minOf(dp(344), (width - dp(32)).coerceAtLeast(1)))
        floating.layout()
        if (root.width > 0 && root.height > 0) {
            val (width, height) = fitVideo(root.width, root.height, profile.width, profile.height)
            val params = surface.layoutParams
            if (params.width != width || params.height != height) surface.layoutParams = params.apply {
                this.width = width; this.height = height
            }
        }
    }

    private fun setWidth(view: View, width: Int) {
        if (view.layoutParams.width != width) view.layoutParams = view.layoutParams.apply { this.width = width }
    }

    private fun paintLinkTitle() {
        val palette = ui.palette
        val color = when (phase) {
            ConnectionPhase.CONNECTED -> palette.success
            ConnectionPhase.RECONNECTING -> palette.warning
            ConnectionPhase.FAILED -> palette.error
            ConnectionPhase.PAUSED -> palette.muted
            else -> palette.accent
        }
        linkTitle.setTextColor(color)
        val indicator = ui.shape(color, 4).apply { setBounds(0, 0, ui.dp(8), ui.dp(8)) }
        linkTitle.setCompoundDrawablesRelative(indicator, null, null, null)
        linkTitle.compoundDrawablePadding = ui.dp(8)
    }

    fun setTransport(transport: Transport) {
        method = transport
        methodHint.text = when (method) {
            Transport.USB -> "Recommended for a second screen. No USB debugging needed."
            Transport.WIFI -> "Experimental · Use a trusted local network."
            Transport.ADB -> "For developers · Requires USB debugging and an authorized PC."
        }
        if (::latency.isInitialized) latency.setSelection((latencyOverride?.ordinal ?: -1) + 1)
        if (methodChoices.checkedRadioButtonId != method.optionId) methodChoices.check(method.optionId)
        wifiPanel.visibility = if (method == Transport.WIFI) View.VISIBLE else View.GONE
        refreshHelp()
    }

    fun render(next: ConnectionPhase, detail: String, canRetry: Boolean, canPause: Boolean,
               searching: Boolean, rawDetail: String?, connecting: Boolean) {
        technicalDetail = rawDetail
        reconnectingNow = connecting && next == ConnectionPhase.RECONNECTING
        val wasActive = phase == ConnectionPhase.CONNECTED
        if (wasActive && next != phase) {
            restoreTemporaryControls()
            syncDisplay(null)
            enableControls(0, false, false)
        }
        if (phase != next) {
            phase = next
            if (wasActive || next == ConnectionPhase.CONNECTED) updateOrientation()
            linkTitle.text = phase.label
            paintLinkTitle()
            if (next == ConnectionPhase.CONNECTED && page == Page.HOME) show(Page.DISPLAY)
            else if (wasActive && immersive()) show(Page.HOME)
        }
        if (lastStatus != detail) {
            lastStatus = detail
            status.text = detail
        }
        val busy = isBusy()
        inProgress.visibility = if (busy || next == ConnectionPhase.DISCOVERING) View.VISIBLE else View.GONE
        resumeButton.text = if (next == ConnectionPhase.PAUSED) "Resume connection" else "Retry connection"
        resumeButton.visibility = if (canRetry) View.VISIBLE else View.GONE
        pauseButton.visibility = if (searching || canPause) View.VISIBLE else View.GONE
        pauseButton.text = when (next) {
            ConnectionPhase.DISCOVERING -> "Cancel search"
            ConnectionPhase.RECONNECTING, ConnectionPhase.FAILED -> "Pause reconnecting"
            else -> "Cancel connection"
        }
        settingsStatus.text = activity.getString(R.string.display_status, phase.label, method.label)
        findWifi.isEnabled = !searching && !busy
        resolution.isEnabled = !busy
        frameRate.isEnabled = !busy
        latency.isEnabled = !busy
        val session = activity.getString(R.string.display_session, method.label, profile.width, profile.height, profile.fps)
        quickSession.text = shared?.let {
            activity.getString(R.string.display_session_controls, session, DisplayControls.qualities[it.quality],
                it.timing.label, if (it.eco) " · Eco" else "")
        } ?: session
        updateApply()
        if (page == Page.HELP) refreshHelp()
    }

    private fun isBusy() = reconnectingNow || phase == ConnectionPhase.CONNECTING ||
        phase == ConnectionPhase.INITIALIZING || phase == ConnectionPhase.APPLYING

    private fun updateApply(clearFeedback: Boolean = false) {
        val custom = quality.selectedItemPosition == DisplayControls.qualities.lastIndex
        capPanel.visibility = if (custom) View.GONE else View.VISIBLE
        manualPanel.visibility = if (custom) View.VISIBLE else View.GONE
        val changed = !followsProfile()
        applyButton.visibility = if (changed) View.VISIBLE else View.GONE
        applyButton.isEnabled = !isBusy()
        if (clearFeedback) savedMessage = ""
        discardButton.visibility = applyButton.visibility
        discardButton.isEnabled = applyButton.isEnabled
        displayFeedback.text = when {
            !changed -> savedMessage
            phase == ConnectionPhase.CONNECTED -> "Applying changes briefly restarts the display."
            else -> "These settings will be used on the next connection."
        }
        displayFeedback.visibility = if (displayFeedback.text.isEmpty()) View.GONE else View.VISIBLE
    }

    fun updateProfile(updated: StreamProfile, follow: Boolean) {
        profile = updated
        homeProfile.text = activity.getString(R.string.display_profile, profile.label)
        if (follow) {
            resolution.setSelection(scales.indexOf(updated.divisor))
            setRates(updated.divisor, updated.target)
        }
        updateApply()
        layout()
    }

    fun followsProfile() = scales.getOrNull(resolution.selectedItemPosition) == profile.divisor &&
        targets.getOrNull(frameRate.selectedItemPosition) == profile.target &&
        latency.selectedItemPosition == (latencyOverride?.ordinal ?: -1) + 1 && editedControls() == shared

    fun displayFeedback(message: String) {
        savedMessage = message
        updateApply()
    }

    fun showApplying() { show(Page.HOME) }

    fun wifiState(address: String?, summary: String, paired: Boolean) {
        if (address != null) wifiAddress.setText(address)
        wifiSaved.text = summary
        forgetWifi.visibility = if (paired) View.VISIBLE else View.GONE
    }

    fun decoderCheck(available: Boolean?) {
        decoderChecked = true; decoderAvailability = available; refreshHelp()
    }

    private fun refreshHelp() {
        val instructions = when (method) {
            Transport.USB -> listOf(
                "Open addiDisplay on the PC and select USB accessory.",
                "Unlock this device and plug in a USB data cable. A charge-only cable won’t work.",
                "Allow the accessory prompt. If it never appears, run Connection checks in Diagnostics on the PC."
            )
            Transport.WIFI -> listOf(
                "Connect both devices to the same trusted network.",
                "On the PC, select Wi-Fi and choose Pair an Android device.",
                "Select Scan pairing QR here. If the camera is unavailable, open Wi-Fi options and paste the pairing code."
            )
            Transport.ADB -> listOf(
                "For everyday use, choose USB accessory and leave debugging off.",
                "For development, use an authorized PC and a USB data cable.",
                "Choose ADB on the PC and select Connect."
            )
        }
        helpSteps.forEachIndexed { index, label -> label.text = instructions[index] }
        helpDecoder.text = when (decoderAvailability) {
            true -> "Hardware HEVC decoder available."
            false -> "Android did not report a hardware HEVC decoder."
            null -> if (decoderChecked) "Android could not check HEVC support." else "Checking HEVC support…"
        }
        technical.text = activity.getString(R.string.display_details, method.label, phase.label, technicalDetail ?: lastStatus)
    }

    fun showPairEntry() = ui.dialog("Pair with your PC", "Paste the pairing code copied from addiDisplay on Windows.") { box, dialog ->
        val entry = addressInput("Pairing code")
        box.add(entry, top = 16)
        dialogActions(box, dialog, "Pair", DisplayUi.Action.PRIMARY) { activity.acceptPairing(entry.text.toString()) }
    }

    fun showPairChoices(name: String) = ui.dialog("Pair with $name", "Scan this PC’s pairing QR or paste its pairing code.") { box, dialog ->
        box.add(button("Scan pairing QR", DisplayUi.Action.PRIMARY).apply { setOnClickListener { dialog.dismiss(); activity.scanWifiPairing() } }, top = 16)
        box.add(button("Paste pairing code").apply { setOnClickListener { dialog.dismiss(); showPairEntry() } }, top = 8)
        box.add(button("Cancel", DisplayUi.Action.QUIET).apply { setOnClickListener { dialog.dismiss() } }, top = 4)
    }

    fun showPcs(pcs: List<WifiDiscovery.Pc>, pairedId: String?) = ui.dialog("Nearby PCs", null) { box, dialog ->
        pcs.forEach { pc ->
            val verb = if (pc.id == pairedId) "Connect to" else "Pair with"
            box.add(button("$verb ${pc.name}\n${pc.host}:${pc.port}").apply {
                setOnClickListener { dialog.dismiss(); activity.selectWifiPc(pc) }
            }, top = 8)
        }
        box.add(button("Cancel", DisplayUi.Action.QUIET).apply { setOnClickListener { dialog.dismiss() } }, top = 4)
    }

    private fun showLicenses() = ui.dialog("Software licenses", null) { box, dialog ->
        val files = listOf("NOTICE", "LICENSE", "third-party/README.md") + activity.assets.list("third-party").orEmpty()
            .filter { it.endsWith("-LICENSE.txt") }.map { "third-party/$it" }
        for (path in files) {
            val name = when (path) {
                "NOTICE" -> "addiDisplay"
                "LICENSE" -> "GNU GPL v3.0 only"
                "third-party/README.md" -> "Third-party notices"
                else -> path.substringAfterLast('/').removeSuffix("-LICENSE.txt")
            }
            box.add(button(name).apply {
                setOnClickListener {
                    dialog.dismiss()
                    val content = runCatching { activity.assets.open(path).bufferedReader().use { it.readText() } }
                        .getOrDefault("The bundled license could not be read.")
                    ui.dialog(name, null) { license, viewer ->
                        license.add(text(content, 13f).apply { setTextIsSelectable(true) }, top = 12)
                        license.add(button("Close").apply { setOnClickListener { viewer.dismiss() } }, top = 16)
                    }
                }
            }, top = 8)
        }
        box.add(button("Close", DisplayUi.Action.QUIET).apply { setOnClickListener { dialog.dismiss() } }, top = 4)
    }

    private fun confirm(title: String, message: String, confirm: String, action: () -> Unit) =
        ui.dialog(title, message) { box, dialog -> dialogActions(box, dialog, confirm, DisplayUi.Action.DANGER, action) }

    private fun DisplayUi.dialogActions(content: LinearLayout, dialog: android.app.Dialog, confirm: String,
                                        style: DisplayUi.Action, action: () -> Unit) {
        val row = row()
        row.addView(button("Cancel", DisplayUi.Action.QUIET).apply { setOnClickListener { dialog.dismiss() } },
            LinearLayout.LayoutParams(0, -2, 1f).apply { marginEnd = dp(8) })
        row.addView(button(confirm, style).apply { setOnClickListener { dialog.dismiss(); action() } }, LinearLayout.LayoutParams(0, -2, 1f))
        content.add(row, top = 16)
    }

    private fun updateControlPreview() {
        val size = ui.dp(floating.sizeDp)
        val params = controlPreview.layoutParams
        if (params.width != size) controlPreview.layoutParams = params.apply { width = size; height = size }
        ui.fitFloatingIcon(controlPreview, size)
        controlPreview.alpha = floating.opacity / 100f
    }

    private fun setOverlay(mode: Overlay) {
        if (overlayMode == mode) return
        overlayMode = mode
        prefs.edit().putString("overlayMode", mode.value).putBoolean("fpsOverlay", mode != Overlay.OFF).apply()
        if (overlayChoices.checkedRadioButtonId != mode.ordinal + 1) overlayChoices.check(mode.ordinal + 1)
        updateOverlay()
    }

    fun sampleFps(sample: DisplaySample?) {
        performance = sample
        if (fpsOverlay.visibility == View.VISIBLE) updateOverlayText()
    }

    private fun updateOverlay() {
        val visible = overlayMode != Overlay.OFF && page == Page.DISPLAY && phase == ConnectionPhase.CONNECTED
        fpsOverlay.visibility = if (visible) View.VISIBLE else View.GONE
        quickOverlay.text = if (overlayMode == Overlay.OFF) "Show FPS" else "Hide performance overlay"
        if (visible) updateOverlayText()
    }

    private fun updateOverlayText() {
        val sample = performance
        val value = sample?.let { String.format(Locale.getDefault(), "%.0f", it.timing.fps) } ?: "—"
        val text = "$value FPS"
        val label = if (overlayMode != Overlay.DETAILS) text else buildString {
            append("$text\n${profile.fps} FPS target · ${profile.width} × ${profile.height} · HEVC · ${method.label}")
            if (sample != null) {
                fun ms(n: Double) = String.format(Locale.getDefault(), "%.1f", n)
                val timing = sample.timing
                append("\n${sample.preset.label} · Lead ${ms(sample.leadMs)} ms")
                if (timing.p99Us > 0) append("\nFrame p95 / p99   ${ms(timing.p95Us/1000.0)} / ${ms(timing.p99Us/1000.0)} ms")
                timing.decodeToRenderMs?.let { append("\nDecode to render   ${ms(it)} ms") }
                append("\nAndroid drops   ${sample.drops}")
                sample.host?.let { h ->
                    append("\n${h.encoder} · ${ms(h.mbps)} Mbps")
                    append("\nCapture / sent   ${ms(h.captured)} / ${ms(h.sent)} FPS")
                    append("\nEncode / send   ${ms(h.encodeMs)} / ${ms(h.sendMs)} ms")
                    append("\nHost drops   ${h.dropped}")
                }
            }
        }
        if (fpsOverlay.text.toString() != label) fpsOverlay.text = label
    }
}

internal fun fitVideo(width: Int, height: Int, videoWidth: Int, videoHeight: Int): Pair<Int, Int> =
    if (width.toLong() * videoHeight <= height.toLong() * videoWidth)
        width to (width.toLong() * videoHeight / videoWidth).toInt().coerceAtLeast(1)
    else (height.toLong() * videoWidth / videoHeight).toInt().coerceAtLeast(1) to height
