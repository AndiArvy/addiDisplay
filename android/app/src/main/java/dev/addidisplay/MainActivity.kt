package dev.addidisplay

import android.annotation.SuppressLint
import android.app.Activity
import android.app.AlertDialog
import androidx.core.content.ContextCompat
import android.app.PendingIntent
import android.content.ActivityNotFoundException
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.hardware.usb.UsbManager
import android.net.Uri
import android.os.Handler
import android.os.Looper
import android.os.Bundle
import android.os.Build
import android.content.res.ColorStateList
import android.content.res.Configuration
import android.graphics.Color
import android.graphics.Typeface
import android.graphics.drawable.GradientDrawable
import android.graphics.drawable.InsetDrawable
import android.graphics.drawable.RippleDrawable
import android.view.*
import android.window.OnBackInvokedDispatcher
import android.widget.*
import org.json.JSONObject
import com.google.zxing.integration.android.IntentIntegrator
import java.io.File
import java.util.concurrent.Executors
import java.util.concurrent.atomic.AtomicInteger

class MainActivity : Activity(), SurfaceHolder.Callback {
    private lateinit var surfaceView:SurfaceView
    private lateinit var connectionBackdrop:View
    private lateinit var panel:ScrollView
    private lateinit var status:TextView
    private lateinit var overlay:TextView
    private lateinit var settingsButton:ImageButton
    private lateinit var closeSettingsButton:ImageButton
    private lateinit var settingsSection:LinearLayout
    private lateinit var settingsDisclosure:Button
    private lateinit var connectButton:Button
    private lateinit var resumeButton:Button
    private lateinit var disconnectButton:Button
    private lateinit var resolution:Spinner
    private lateinit var frameRate:Spinner
    private lateinit var profile:StreamProfile
    private var token=""
    private var surfaceReady=false
    private var resumed=false
    private var connected=false
    private var overlayEnabled=false
    private var compactSettings=false
    private var settingsOpacity=85
    private var nativeUsb=false
    private var wifiMode=false
    private var autoWifi=true
    private var searchingWifi=false
    private var methodVersion=0
    private var wifiFailures=0
    private var nextWifiAttempt=0L
    private var wifiPairing:WifiPairing?=null
    private var selectedWifiPc:WifiDiscovery.Pc?=null
    @Volatile private var pendingWifi:java.net.Socket?=null
    private lateinit var connectionMethod:RadioGroup
    private lateinit var wifiPanel:LinearLayout
    private lateinit var wifiAddress:EditText
    private lateinit var wifiSaved:TextView
    private var connecting=false
    private var autoUsb=true
    private var retryNeeded=false
    private var permissionPending=false
    private val usbSelection=UsbProfileSelection()
    private val usbLinkLock=Any()
    @Volatile private var usbLink:UsbAccessoryLink?=null
    private val usbManager by lazy {getSystemService(USB_SERVICE) as UsbManager}
    private val handler=Handler(Looper.getMainLooper())
    private val permissionAction="dev.addidisplay.USB_PERMISSION"
    private val usbReceiver=object:BroadcastReceiver(){
        override fun onReceive(context:Context,intent:Intent){
            if(intent.action==permissionAction){
                permissionPending=false
                if(!nativeUsb||!autoUsb)return
                if(usbManager.accessoryList?.any {UsbAccessoryLink.matches(it)&&usbManager.hasPermission(it)}==true)connect()
                else {autoUsb=false;status.text="USB permission is required. Resume to try again.";updateControls()}
            }
            if(intent.action==UsbManager.ACTION_USB_ACCESSORY_DETACHED&&nativeUsb){
                permissionPending=false
                stopClient();closeUsbLink();connected=false;connecting=false
                if(::status.isInitialized){status.text="USB accessory disconnected. Reconnect the cable.";showPanel()}
            }
        }
    }
    private val usbRetry=object:Runnable {
        override fun run(){
            if(nativeUsb&&autoUsb&&resumed&&surfaceReady&&!connected&&!connecting&&!permissionPending&&usbManager.accessoryList?.any {UsbAccessoryLink.matches(it)}==true)connect()
            if(wifiMode&&autoWifi&&!searchingWifi&&wifiPairing!=null&&resumed&&surfaceReady&&!connected&&!connecting&&android.os.SystemClock.elapsedRealtime()>=nextWifiAttempt)connect()
            if(!nativeUsb&&!wifiMode&&autoUsb&&retryNeeded&&resumed&&surfaceReady&&!connected&&!connecting&&android.os.SystemClock.elapsedRealtime()>=nextWifiAttempt)connect()
            handler.postDelayed(this,1500)
        }
    }
    private val worker=Executors.newSingleThreadExecutor()
    private val generation=AtomicInteger(0)
    @Volatile private var client:VideoClient?=null
    private var previousClient:VideoClient?=null
    private val prefs by lazy {getSharedPreferences("settings",MODE_PRIVATE)}
    private var palette = AppPalette.DARK
    private val themeUpdates = mutableListOf<() -> Unit>()

    // Recolor the existing views so appearance changes leave the video surface in place.
    private fun <T : View> T.themed(update: T.() -> Unit): T {
        update()
        themeUpdates.add { update() }
        return this
    }

    private fun dp(n:Int)=(n*resources.displayMetrics.density).toInt()
    private fun background(color: Int, radius: Int = 14, border: Int = palette.line) = GradientDrawable().apply {
        setColor(color)
        cornerRadius = dp(radius).toFloat()
        setStroke(dp(1), border)
    }
    private fun ripple(surface: Int, content: Int, radius: Int = 12, inset: Int = 0): RippleDrawable {
        val shape = background(surface, radius, if (surface == palette.accent) surface else palette.line)
        val layer = if (inset == 0) shape else InsetDrawable(shape, dp(inset))
        return RippleDrawable(ColorStateList.valueOf((content and 0x00ffffff) or 0x24000000), layer, null)
    }
    private fun text(value:String,size:Float,secondary:Boolean=false,bold:Boolean=false)=TextView(this).apply {
        text=value;textSize=size
        if(bold)typeface=Typeface.create("sans-serif-medium",Typeface.NORMAL)
    }.themed { setTextColor(if (secondary) palette.muted else palette.ink) }

    private fun button(value:String,primary:Boolean=false)=Button(this).apply {
        text=value;isAllCaps=false;textSize=15f
        minHeight=dp(48);minimumHeight=dp(48);minWidth=0;minimumWidth=0
    }.themed {
        val content = if (primary) palette.onAccent else palette.ink
        setTextColor(content)
        background = ripple(if (primary) palette.accent else palette.control, content)
        setPadding(dp(12), dp(8), dp(12), dp(8))
    }

    private fun selectionTint() = ColorStateList(
        arrayOf(intArrayOf(android.R.attr.state_checked), intArrayOf()),
        intArrayOf(palette.accent, palette.muted),
    )

    private fun settingSwitch(label: String, checked: Boolean, onChanged: (Boolean) -> Unit) =
        Switch(this).apply {
            text = label
            textSize = 15f
            minHeight = dp(48)
            isChecked = checked
            setOnCheckedChangeListener { _, value -> onChanged(value) }
        }.themed {
            setTextColor(palette.ink)
            thumbTintList = selectionTint()
            trackTintList = ColorStateList(
                arrayOf(intArrayOf(android.R.attr.state_checked), intArrayOf()),
                intArrayOf(palette.selected, palette.line),
            )
        }

    private fun spinner(values: List<String>, selected: Int) = Spinner(this).apply {
        minimumHeight = dp(48)
        adapter = object : ArrayAdapter<String>(this@MainActivity, android.R.layout.simple_spinner_dropdown_item, values) {
            override fun getView(position: Int, convertView: View?, parent: ViewGroup) =
                row(position, convertView, false)
            override fun getDropDownView(position: Int, convertView: View?, parent: ViewGroup) =
                row(position, convertView, true)

            private fun row(position: Int, recycled: View?, dropdown: Boolean) =
                (recycled as? TextView ?: TextView(this@MainActivity)).apply {
                    text = if (dropdown) values[position] else getString(R.string.dropdown_selection, values[position])
                    textSize = 15f
                    gravity = Gravity.CENTER_VERTICAL
                    minHeight = dp(48)
                    setTextColor(palette.ink)
                    setPadding(dp(14), dp(9), dp(12), dp(9))
                    background = if (dropdown) ripple(palette.control, palette.ink, 8) else null
                }
        }
        setSelection(selected)
    }.themed {
        background = background(palette.control, 12)
        setPopupBackgroundDrawable(background(palette.card, 12))
        (adapter as ArrayAdapter<*>).notifyDataSetChanged()
    }

    private fun iconButton(icon: Int, description: String) = ImageButton(this).apply {
        setImageResource(icon)
        scaleType = ImageView.ScaleType.FIT_CENTER
        contentDescription = description
        tooltipText = description
    }

    private fun styleIconButton(button: ImageButton, compact: Boolean) {
        button.imageTintList = ColorStateList.valueOf(palette.ink)
        button.background = ripple(palette.control, palette.ink, if (compact) 10 else 14, if (compact) 6 else 0)
        button.setPadding(dp(if (compact) 15 else 16), dp(if (compact) 15 else 16),
            dp(if (compact) 15 else 16), dp(if (compact) 15 else 16))
    }

    @Suppress("DEPRECATION")
    private fun updateSystemBarTheme() {
        if (Build.VERSION.SDK_INT < 35) {
            window.statusBarColor = palette.canvas
            window.navigationBarColor = palette.canvas
        }
        val lightBars = WindowInsetsController.APPEARANCE_LIGHT_STATUS_BARS or
            WindowInsetsController.APPEARANCE_LIGHT_NAVIGATION_BARS
        window.insetsController?.setSystemBarsAppearance(if (palette == AppPalette.LIGHT) lightBars else 0, lightBars)
    }

    private fun setPalette(value: AppPalette) {
        if (value == palette) return
        palette = value
        themeUpdates.forEach { it() }
        updateSystemBarTheme()
        prefs.edit().putString("theme", value.key).apply()
    }
    override fun onCreate(savedInstanceState:Bundle?){
        super.onCreate(savedInstanceState)
        val legacy=intent.getStringExtra("profile")
        val selectedResolution=intent.getStringExtra("resolution") ?: legacy?.takeWhile { !it.isDigit() } ?: prefs.getString("resolution","native")
        val selectedFps=intent.getIntExtra("fps",legacy?.filter { it.isDigit() }?.toIntOrNull() ?: prefs.getInt("fps",60))
        profile=StreamProfile.create(this,selectedResolution,selectedFps)
        token=intent.getStringExtra("token") ?: prefs.getString("token","").orEmpty()
        nativeUsb=intent.action==UsbManager.ACTION_USB_ACCESSORY_ATTACHED||(!intent.hasExtra("token")&&prefs.getString("transport","usb")=="usb")
        wifiPairing=WifiCredentials.load(this)
        wifiMode=!intent.hasExtra("token")&&intent.action!=UsbManager.ACTION_USB_ACCESSORY_ATTACHED&&prefs.getString("transport","usb")=="wifi"
        if(intent.action==Intent.ACTION_VIEW&&intent.data?.scheme=="addidisplay"){
            try{wifiPairing=WifiPairing.parse(intent.data.toString());WifiCredentials.save(this,wifiPairing!!);wifiMode=true;nativeUsb=false}catch(_:Exception){}
        }
        overlayEnabled=prefs.getBoolean("fpsOverlay",false)
        compactSettings=prefs.getBoolean("compactSettings",false)
        settingsOpacity = prefs.getInt("settingsOpacity", 85).coerceIn(25, 100)
        palette = if (prefs.getString("theme", "dark") == "light") AppPalette.LIGHT else AppPalette.DARK
        prefs.edit().putString("resolution",profile.resolution).putInt("fps",profile.fps).putString("token",token)
            .putString("transport",transportKey()).apply()
        File(filesDir,"device.json").writeText(JSONObject().put("model",Build.MODEL).put("nativeWidth",profile.nativeWidth)
            .put("nativeHeight",profile.nativeHeight).put("resolution",profile.resolution).put("fps",profile.fps).toString())
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        val root=FrameLayout(this)
        surfaceView=createDisplaySurface()
        root.addView(surfaceView,FrameLayout.LayoutParams(-1,-1))
        // Cover the idle surface while keeping its holder ready for the next connection.
        connectionBackdrop = View(this).themed { setBackgroundColor(palette.canvas) }
        root.addView(connectionBackdrop, FrameLayout.LayoutParams(-1, -1))
        val content=LinearLayout(this).apply {
            orientation=LinearLayout.VERTICAL;setPadding(dp(20),dp(16),dp(20),dp(20))
        }.themed {background=background(palette.card, 20)}
        fun gap(n:Int){content.addView(Space(this),LinearLayout.LayoutParams(1,dp(n)))}
        val brand=LinearLayout(this).apply {orientation=LinearLayout.HORIZONTAL;gravity=Gravity.CENTER_VERTICAL}
        brand.addView(ImageView(this).apply {
            setImageResource(R.drawable.brand_logo)
            importantForAccessibility=View.IMPORTANT_FOR_ACCESSIBILITY_NO
            scaleType=ImageView.ScaleType.FIT_CENTER
            background=background(Color.WHITE, 9, Color.WHITE)
            clipToOutline=true
        },LinearLayout.LayoutParams(dp(38),dp(38)))
        brand.addView(text("addiDisplay",24f,bold=true).apply {isAccessibilityHeading=true},
            LinearLayout.LayoutParams(0,-2,1f).apply {marginStart=dp(12)})
        closeSettingsButton = iconButton(R.drawable.ic_close, "Close settings").apply {
            visibility = View.GONE
            setOnClickListener { hidePanel() }
        }.themed { styleIconButton(this, compact = false) }
        brand.addView(closeSettingsButton, LinearLayout.LayoutParams(dp(48), dp(48)))
        content.addView(brand);gap(16)
        status=text("",14f,secondary=true).apply {
            tag="connectionStatus"
            accessibilityLiveRegion=View.ACCESSIBILITY_LIVE_REGION_POLITE
            setPadding(dp(12),dp(10),dp(12),dp(10))
        }.themed {background=background(palette.control, 10)}
        createConnectionControls(content);gap(12)
        resumeButton=button("Resume connection",true).apply {setOnClickListener {
            autoUsb=true;autoWifi=true;retryNeeded=false;wifiFailures=0;nextWifiAttempt=0;connect()
        }}
        content.addView(resumeButton,LinearLayout.LayoutParams(-1,-2))
        disconnectButton=button("Pause connection").apply {visibility=View.GONE;setOnClickListener {
            autoUsb=false;autoWifi=false;stopClient();closeUsbLink();connected=false;connecting=false
            status.text="Connection paused.";showPanel()
        }}
        content.addView(disconnectButton,LinearLayout.LayoutParams(-1,-2).apply {bottomMargin=dp(8)})
        val advanced=LinearLayout(this).apply {orientation=LinearLayout.VERTICAL;visibility=View.GONE}
        settingsSection = advanced
        settingsDisclosure = button("Settings").apply {setOnClickListener {
            val expand = advanced.visibility != View.VISIBLE
            setSettingsExpanded(expand)
            if (expand) advanced.post {
                advanced.requestRectangleOnScreen(android.graphics.Rect(0, 0, advanced.width, dp(140)))
            }
        }}
        content.addView(settingsDisclosure,LinearLayout.LayoutParams(-1,-2))
        addAppearanceSettings(advanced)
        advanced.addView(text("Resolution",14f,secondary=true,bold=true))
        resolution=spinner(StreamProfile.divisors.map {d->
            val p=profile.copy(divisor=d);"${p.resolution.replaceFirstChar { it.uppercase() }} · ${p.width} × ${p.height}"
        },StreamProfile.divisors.indexOf(profile.divisor))
        resolution.tag="streamResolution";resolution.contentDescription="Display resolution"
        advanced.addView(resolution,LinearLayout.LayoutParams(-1,-2).apply {topMargin=dp(4);bottomMargin=dp(10)})
        advanced.addView(text("Target frame rate",14f,secondary=true,bold=true))
        frameRate=spinner(StreamProfile.rates.map {"$it fps"},StreamProfile.rates.indexOf(profile.fps))
        frameRate.tag="streamFps";frameRate.contentDescription="Target frame rate"
        advanced.addView(frameRate,LinearLayout.LayoutParams(-1,-2).apply {topMargin=dp(4);bottomMargin=dp(6)})
        advanced.addView(text("Changing resolution or frame rate briefly restarts the display.",12f,secondary=true))
        connectButton=button("Apply changes",true).apply {tag="connectDisplay";setOnClickListener {applySelection();connect()}}
        advanced.addView(connectButton,LinearLayout.LayoutParams(-1,-2))
        advanced.addView(settingSwitch("Show rendered FPS", overlayEnabled) { value ->
            overlayEnabled = value
            prefs.edit().putBoolean("fpsOverlay", value).apply()
            updateOverlayVisibility()
        },LinearLayout.LayoutParams(-1,-2).apply {topMargin=dp(6)})
        advanced.addView(text("Counts decoded frames, including repeats.",12f,secondary=true))
        addAboutSettings(advanced)
        content.addView(advanced)
        val selectionListener=object:AdapterView.OnItemSelectedListener {
            override fun onItemSelected(parent:AdapterView<*>?,view:View?,position:Int,id:Long){if(::connectButton.isInitialized)updateControls()}
            override fun onNothingSelected(parent:AdapterView<*>?){}
        }
        resolution.onItemSelectedListener=selectionListener;frameRate.onItemSelectedListener=selectionListener
        panel=ScrollView(this).apply {tag="displaySettingsPanel";addView(content)}
        root.addView(panel, FrameLayout.LayoutParams(-1, -1, Gravity.CENTER).apply {
            setMargins(dp(16), dp(16), dp(16), dp(16))
        })
        root.addOnLayoutChangeListener { _, left, _, right, _, _, _, _, _ ->
            val width = minOf(dp(600), (right - left - dp(32)).coerceAtLeast(0))
            if (panel.layoutParams.width != width)
                panel.layoutParams = panel.layoutParams.apply { this.width = width }
        }
        overlay=TextView(this).apply {
            setText(R.string.fps_unavailable);textSize=13f;setTextColor(Color.WHITE);visibility=View.GONE
            background=background(0xe6101f33.toInt(),10,0xff2b415e.toInt())
            setPadding(dp(12),dp(8),dp(12),dp(8))
        }
        root.addView(overlay,FrameLayout.LayoutParams(-2,-2,Gravity.TOP or Gravity.START).apply {setMargins(dp(20),dp(16),0,0)})
        settingsButton=iconButton(R.drawable.ic_settings, "Open settings").apply {
            tag="displaySettingsShortcut"
            setOnClickListener { showPanel();hideSystemBars() }
        }
        root.addView(settingsButton, FrameLayout.LayoutParams(dp(56), dp(56), Gravity.BOTTOM or Gravity.END))
        settingsButton.themed { updateSettingsShortcut() }
        setContentView(root)
        updateSystemBarTheme()
        if (Build.VERSION.SDK_INT >= 33) {
            onBackInvokedDispatcher.registerOnBackInvokedCallback(OnBackInvokedDispatcher.PRIORITY_DEFAULT) {
                handleBack()
            }
        }
        val filter=IntentFilter(permissionAction).apply {addAction(UsbManager.ACTION_USB_ACCESSORY_DETACHED)}
        ContextCompat.registerReceiver(this,usbReceiver,filter,ContextCompat.RECEIVER_NOT_EXPORTED)
        updateControls()
        handler.post(usbRetry);root.post {hideSystemBars();applyProfile()}
    }
    // The video surface forwards raw contact frames to Windows. Local controls are separate views.
    @SuppressLint("ClickableViewAccessibility")
    private fun createDisplaySurface()=SurfaceView(this).apply {
        holder.addCallback(this@MainActivity)
        setOnTouchListener {view,event->
            connected && resumed && hasWindowFocus() && panel.visibility!=View.VISIBLE &&
                client?.touch(event,view.width,view.height)==true
        }
        addOnLayoutChangeListener {_,left,top,right,bottom,oldLeft,oldTop,oldRight,oldBottom->
            if(left!=oldLeft||top!=oldTop||right!=oldRight||bottom!=oldBottom)client?.cancelTouch()
        }
    }
    private fun addAppearanceSettings(content: LinearLayout) {
        content.addView(text("Appearance", 17f, bold = true).apply { isAccessibilityHeading = true },
            LinearLayout.LayoutParams(-1, -2).apply { topMargin = dp(16); bottomMargin = dp(6) })
        content.addView(text("Theme", 14f, secondary = true, bold = true))
        content.addView(spinner(listOf("Light", "Dark"), palette.ordinal).apply {
            tag = "displayTheme"
            contentDescription = "Theme"
            onItemSelectedListener = object : AdapterView.OnItemSelectedListener {
                override fun onItemSelected(parent: AdapterView<*>, view: View?, position: Int, id: Long) {
                    setPalette(AppPalette.entries[position])
                }
                override fun onNothingSelected(parent: AdapterView<*>) {}
            }
        }, LinearLayout.LayoutParams(-1, -2).apply { topMargin = dp(4); bottomMargin = dp(4) })

        val opacity = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            visibility = if (compactSettings) View.VISIBLE else View.GONE
            tag = "compactSettingsOpacity"
        }
        val label = text("Settings button opacity", 14f, secondary = true)
        val value = text(getString(R.string.opacity_percentage, settingsOpacity), 14f, secondary = true)
        val labels = LinearLayout(this).apply {
            addView(label, LinearLayout.LayoutParams(0, -2, 1f))
            addView(value)
        }
        opacity.addView(labels)
        val preview = iconButton(R.drawable.ic_settings, "").apply {
            isClickable = false
            isFocusable = false
            importantForAccessibility = View.IMPORTANT_FOR_ACCESSIBILITY_NO
            alpha = settingsOpacity / 100f
        }.themed { styleIconButton(this, compact = true) }
        val slider = SeekBar(this).apply {
            tag = "settingsOpacitySlider"
            min = 25
            max = 100
            progress = settingsOpacity
            keyProgressIncrement = 5
            contentDescription = "Settings button opacity"
            setOnSeekBarChangeListener(object : SeekBar.OnSeekBarChangeListener {
                override fun onProgressChanged(bar: SeekBar, progress: Int, fromUser: Boolean) {
                    settingsOpacity = progress
                    value.text = getString(R.string.opacity_percentage, progress)
                    preview.alpha = progress / 100f
                    if (compactSettings) settingsButton.alpha = preview.alpha
                    prefs.edit().putInt("settingsOpacity", progress).apply()
                }
                override fun onStartTrackingTouch(bar: SeekBar) {}
                override fun onStopTrackingTouch(bar: SeekBar) {}
            })
        }.themed {
            progressTintList = ColorStateList.valueOf(palette.accent)
            progressBackgroundTintList = ColorStateList.valueOf(palette.line)
            thumbTintList = ColorStateList.valueOf(palette.accent)
        }
        opacity.addView(LinearLayout(this).apply {
            gravity = Gravity.CENTER_VERTICAL
            addView(slider, LinearLayout.LayoutParams(0, dp(48), 1f))
            addView(preview, LinearLayout.LayoutParams(dp(48), dp(48)))
        })
        content.addView(settingSwitch("Minimize Settings button", compactSettings) { checked ->
            compactSettings = checked
            opacity.visibility = if (checked) View.VISIBLE else View.GONE
            prefs.edit().putBoolean("compactSettings", checked).apply()
            updateSettingsShortcut()
        }.apply { tag = "minimizeSettingsShortcut" })
        content.addView(opacity)
        content.addView(text("Display", 17f, bold = true).apply { isAccessibilityHeading = true },
            LinearLayout.LayoutParams(-1, -2).apply { topMargin = dp(16); bottomMargin = dp(8) })
    }

    private fun addAboutSettings(content: LinearLayout) {
        content.addView(text(getString(R.string.about_addidisplay), 17f, bold = true).apply {
            isAccessibilityHeading = true
        }, LinearLayout.LayoutParams(-1, -2).apply { topMargin = dp(16); bottomMargin = dp(8) })
        content.addView(button(getString(R.string.github_developer)).apply {
            setOnClickListener { openAboutLink("https://github.com/AndiArvy") }
        }, LinearLayout.LayoutParams(-1, -2).apply { bottomMargin = dp(8) })
        content.addView(button(getString(R.string.github_support), primary = true).apply {
            setOnClickListener { openAboutLink("https://github.com/sponsors/AndiArvy") }
        }, LinearLayout.LayoutParams(-1, -2))
    }

    private fun openAboutLink(address: String) {
        try {
            startActivity(Intent(Intent.ACTION_VIEW, Uri.parse(address)))
        } catch (_: ActivityNotFoundException) {
            Toast.makeText(this, getString(R.string.no_browser, address), Toast.LENGTH_LONG).show()
        }
    }

    private fun updateSettingsShortcut() {
        if (!::settingsButton.isInitialized) return
        val size = dp(if (compactSettings) 48 else 56)
        val margin = dp(if (compactSettings) 4 else 16)
        styleIconButton(settingsButton, compactSettings)
        settingsButton.alpha = if (compactSettings) settingsOpacity / 100f else 1f
        settingsButton.layoutParams = (settingsButton.layoutParams as FrameLayout.LayoutParams).apply {
            width = size
            height = size
            marginEnd = margin
            bottomMargin = margin
        }
    }

    private fun handleBack() {
        when {
            connected && panel.visibility == View.VISIBLE -> hidePanel()
            connected -> showPanel()
            else -> AlertDialog.Builder(this, palette.dialogTheme)
                .setTitle("Exit addiDisplay?")
                .setNegativeButton("Stay", null)
                .setPositiveButton("Exit") { _, _ -> finish() }
                .show()
        }
    }

    @Deprecated("Used for system Back on Android 12")
    override fun onBackPressed() {
        handleBack()
    }

    private fun hideSystemBars(){window.insetsController?.apply {systemBarsBehavior=WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE;hide(WindowInsets.Type.systemBars())}}
    private fun setSettingsExpanded(expanded: Boolean) {
        settingsSection.visibility = if (expanded) View.VISIBLE else View.GONE
        settingsDisclosure.text = if (expanded) "Hide settings" else "Settings"
    }

    private fun showPanel(){
        client?.cancelTouch()
        if (panel.visibility != View.VISIBLE) panel.scrollTo(0, 0)
        if (connected) setSettingsExpanded(true)
        panel.visibility=View.VISIBLE
        updateControls()
    }
    private fun hidePanel() {
        panel.visibility = View.GONE
        updateControls()
    }
    private fun updateControls(){
        val changed=StreamProfile.divisors.getOrNull(resolution.selectedItemPosition)!=profile.divisor||StreamProfile.rates.getOrNull(frameRate.selectedItemPosition)!=profile.fps
        val canConnect=if(wifiMode)wifiPairing!=null&&selectedWifiPc?.let {it.id!=wifiPairing?.id}!=true else nativeUsb||token.isNotEmpty()
        val automatic=if(wifiMode)autoWifi else autoUsb
        resumeButton.text=if(automatic)"Retry connection" else "Resume connection"
        resumeButton.visibility=if(!connecting&&!connected&&canConnect&&(!automatic||retryNeeded))View.VISIBLE else View.GONE
        connectButton.visibility=if(connected&&changed)View.VISIBLE else View.GONE
        resolution.isEnabled=!connecting;frameRate.isEnabled=!connecting
        disconnectButton.visibility=if(canConnect&&automatic&&(connected||connecting))View.VISIBLE else View.GONE
        connectionBackdrop.visibility=if(connected)View.GONE else View.VISIBLE
        settingsButton.visibility=if(connected&&panel.visibility!=View.VISIBLE)View.VISIBLE else View.GONE
        closeSettingsButton.visibility=if(connected)View.VISIBLE else View.GONE
        updateOverlayVisibility()
    }
    private fun updateOverlayVisibility(){overlay.visibility=if(overlayEnabled&&connected&&panel.visibility!=View.VISIBLE)View.VISIBLE else View.GONE}
    private fun applySelection(){
        profile=profile.copy(divisor=StreamProfile.divisors[resolution.selectedItemPosition],fps=StreamProfile.rates[frameRate.selectedItemPosition])
        if(nativeUsb||wifiMode)usbSelection.selectLocal(profile.divisor,profile.fps)
        prefs.edit().putString("resolution",profile.resolution).putInt("fps",profile.fps).apply()
        logConnection("Android requested ${profile.id}")
    }
    private fun applyProfile(){
        val mode=display?.supportedModes?.filter {maxOf(it.physicalWidth,it.physicalHeight)==profile.nativeWidth&&minOf(it.physicalWidth,it.physicalHeight)==profile.nativeHeight}
            ?.minByOrNull {kotlin.math.abs(it.refreshRate-profile.fps)}
        if(mode!=null)window.attributes=window.attributes.apply {preferredDisplayModeId=mode.modeId}
        // Keep the output surface stable while MediaCodec scales each stream.
        // Resizing it during reconnect can invalidate the connection generation.
        if(surfaceReady){surfaceView.holder.setFixedSize(profile.nativeWidth,profile.nativeHeight)
            surfaceView.holder.surface.setFrameRate(profile.fps.toFloat(),Surface.FRAME_RATE_COMPATIBILITY_FIXED_SOURCE,Surface.CHANGE_FRAME_RATE_ALWAYS)}
    }
    private fun logConnection(message:String){
        synchronized(filesDir){val log=File(filesDir,"connection-events.log");if(log.length()>65536)log.writeText(log.readText().takeLast(32768));log.appendText("${System.currentTimeMillis()} $message\n")}
    }
    private fun closeUsbLink()=synchronized(usbLinkLock){usbLink?.close();usbLink=null}
    private fun transportKey()=if(wifiMode)"wifi" else if(nativeUsb)"usb" else "adb"
    private fun stopClient():VideoClient?{generation.incrementAndGet();pendingWifi?.close();pendingWifi=null;val old=client?:previousClient;client=null;previousClient=old;old?.stop();return old}
    private fun connect(){
        if(connecting||!surfaceReady||!resumed||!(if(wifiMode)autoWifi else autoUsb))return
        val old=stopClient();connected=false;updateControls()
        val accessory=if(nativeUsb)usbManager.accessoryList?.firstOrNull {UsbAccessoryLink.matches(it)} else null
        if(nativeUsb&&accessory==null){status.text="Select USB accessory on your PC and plug in the cable.";showPanel();return}
        if(accessory!=null&&!usbManager.hasPermission(accessory)){
            if(!permissionPending){permissionPending=true;usbManager.requestPermission(accessory,PendingIntent.getBroadcast(this,0,Intent(permissionAction).setPackage(packageName),PendingIntent.FLAG_IMMUTABLE or PendingIntent.FLAG_UPDATE_CURRENT))}
            status.text="Allow addiDisplay to use the USB accessory.";showPanel();return
        }
        if(wifiMode&&selectedWifiPc?.let {it.id!=wifiPairing?.id}==true){
            autoWifi=false;status.text="Scan the QR for ${selectedWifiPc?.name} to connect.";showPanel();return
        }
        val pairing=if(wifiMode)wifiPairing else null
        if(wifiMode&&pairing==null){status.text="Select Wi-Fi on your PC and scan its pairing QR here.";showPanel();return}
        if(!nativeUsb&&!wifiMode&&token.isEmpty()){status.text="Select ADB on your PC and allow USB debugging.";showPanel();return}
        connecting=true;retryNeeded=false;updateControls()
        val request=generation.get();val selected=profile;val surface=surfaceView.holder.surface
        val reconnectCount=wifiFailures
        val requestedToken=token
        status.text="Connecting · ${selected.width} × ${selected.height} at ${selected.fps} fps…"
        worker.execute {
            try {
                old?.awaitStop();if(generation.get()!=request)return@execute
                check(surface.isValid){"Display surface changed. Reconnecting..."}
                var chosen=selected;var sessionToken=requestedToken;var usb:StreamConnection?=null
                if(pairing!=null){
                    var endpoint=pairing
                    if(reconnectCount>0&&reconnectCount%3==0){
                        val found=WifiDiscovery.find().firstOrNull {it.id==pairing.id}
                        val updated=found?.let { pairing.forDiscoveredPc(it.id,it.host,it.port) }
                        if(updated!=null){
                            endpoint=updated
                            runOnUiThread {if(generation.get()==request){
                                wifiPairing=updated
                                try{WifiCredentials.save(this@MainActivity,updated)}catch(error:Exception){logConnection("Saving updated PC address: ${error.message}")}
                                wifiAddress.setText(updated.host);updateWifiSaved()
                            }}
                        }
                    }
                    if(generation.get()!=request)return@execute
                    val session=WifiConnection.open(this@MainActivity,endpoint,Build.MODEL){pending->pendingWifi=pending;if(generation.get()!=request)pending?.close()}
                    val target=usbSelection.negotiate(session.token,session.divisor,session.fps)
                    chosen=selected.copy(divisor=target[0],fps=target[1]);sessionToken=session.token;usb=session.connection
                    runOnUiThread {if(generation.get()==request){profile=chosen;resolution.setSelection(StreamProfile.divisors.indexOf(chosen.divisor));frameRate.setSelection(StreamProfile.rates.indexOf(chosen.fps));applyProfile()}}
                }
                if(accessory!=null){
                    val link=synchronized(usbLinkLock){
                        if(generation.get()!=request)return@execute
                        usbLink?.takeIf {it.isOpen} ?: UsbAccessoryLink(usbManager,accessory).also {usbLink=it}
                    }
                    val session=link.begin(selected,usbSelection);chosen=session.profile;sessionToken=session.token;usb=session.connection
                    runOnUiThread {if(generation.get()==request){profile=chosen;resolution.setSelection(StreamProfile.divisors.indexOf(chosen.divisor));frameRate.setSelection(StreamProfile.rates.indexOf(chosen.fps));applyProfile()}}
                }
                if(generation.get()!=request){usb?.close();return@execute}
                logConnection("Connecting ${chosen.id} via ${if(pairing!=null)"wifi-tls" else if(accessory!=null)"usb-accessory" else "adb"}")
                val connection=VideoClient(surface,chosen,sessionToken,filesDir,
                    {message,active->runOnUiThread {if(!isDestroyed&&generation.get()==request){logConnection(message);connecting=false;connected=active;retryNeeded=!active;if(!nativeUsb){if(active)wifiFailures=0 else scheduleNetworkRetry()};status.text=message;panel.visibility=if(active)View.GONE else View.VISIBLE;updateControls();hideSystemBars()}}},
                    {fps->runOnUiThread {if(!isDestroyed&&generation.get()==request)overlay.text="%.0f rendered FPS  ·  %d × %d".format(fps,chosen.width,chosen.height)}},usb)
                runOnUiThread {
                    if(!isDestroyed&&generation.get()==request){
                        prefs.edit().putString("resolution",chosen.resolution).putInt("fps",chosen.fps).apply()
                        client=connection
                        connection.start()
                    } else connection.stop()
                }
            }catch(error:Exception){
                logConnection("Reconnect: ${error.message}")
                runOnUiThread {if(!isDestroyed&&generation.get()==request){connecting=false;connected=false;retryNeeded=true;if(!nativeUsb)scheduleNetworkRetry();status.text=if(wifiMode)"Waiting for the PC. Check that Wi-Fi is selected in both apps and both devices are on the same network." else error.message;showPanel()}}
            }
        }
    }
    private fun scheduleNetworkRetry(){
        wifiFailures=(wifiFailures+1).coerceAtMost(1000000)
        val delay=longArrayOf(1000,2000,4000,8000)[(wifiFailures-1).coerceIn(0,3)]
        nextWifiAttempt=android.os.SystemClock.elapsedRealtime()+delay
    }
    private fun methodId()=if(wifiMode)3 else if(nativeUsb)1 else 2

    private fun setMethod(id:Int){
        if(id!=methodId())methodVersion++
        nativeUsb=id==1;wifiMode=id==3
        if(connectionMethod.checkedRadioButtonId!=id)connectionMethod.check(id)
        wifiPanel.visibility=if(wifiMode)View.VISIBLE else View.GONE
        prefs.edit().putString("transport",transportKey()).apply()
    }

    private fun createConnectionControls(content:LinearLayout){
        content.addView(text("Connection method",17f,bold=true).apply {isAccessibilityHeading=true})
        connectionMethod=RadioGroup(this).apply {
            orientation=RadioGroup.HORIZONTAL
            contentDescription="Connection method"
            listOf("USB accessory","ADB","Wi-Fi").forEachIndexed {index,label->
                addView(RadioButton(this@MainActivity).apply {
                    id=index+1;text=label;textSize=14f
                    minHeight=dp(48);setPadding(dp(2),0,dp(4),0)
                }.themed {
                    setTextColor(palette.ink)
                    buttonTintList=selectionTint()
                },RadioGroup.LayoutParams(0,-2,if(index==0)1.55f else 1f))
            }
            check(methodId())
        }
        content.addView(connectionMethod,LinearLayout.LayoutParams(-1,-2))
        content.addView(status)
        val decoderCheck=text("",13f,secondary=true).apply {visibility=View.GONE}
        content.addView(decoderCheck)
        worker.execute {
            val compatible=runCatching {CapabilityProbe.hevcDecoders.isNotEmpty()}.getOrNull()
            if(compatible!=true)runOnUiThread {
                if(!isDestroyed){
                    decoderCheck.text=if(compatible==false) "Streaming requires a hardware HEVC decoder. Android did not report one."
                        else "Android could not check HEVC decoder availability."
                    decoderCheck.visibility=View.VISIBLE
                }
            }
        }
        wifiPanel=LinearLayout(this).apply {orientation=LinearLayout.VERTICAL;visibility=if(wifiMode)View.VISIBLE else View.GONE}
        wifiSaved=text("",13f,secondary=true)
        wifiPanel.addView(wifiSaved, LinearLayout.LayoutParams(-1,-2).apply {topMargin=dp(10);bottomMargin=dp(8)})
        val actions=LinearLayout(this).apply {orientation=LinearLayout.HORIZONTAL}
        actions.addView(button("Scan QR",true).apply {setOnClickListener {scanWifiPairing()}},LinearLayout.LayoutParams(0,-2,1f).apply {marginEnd=dp(8)})
        actions.addView(button("Find nearby PCs").apply {tag="findWifiPcs";setOnClickListener {findWifiPcs()}},LinearLayout.LayoutParams(0,-2,1f))
        wifiPanel.addView(actions, LinearLayout.LayoutParams(-1,-2).apply {bottomMargin=dp(8)})
        val network=LinearLayout(this).apply {orientation=LinearLayout.VERTICAL;visibility=View.GONE}
        wifiPanel.addView(button("Wi-Fi options").apply {setOnClickListener {
            network.visibility=if(network.visibility==View.VISIBLE)View.GONE else View.VISIBLE
            text=if(network.visibility==View.VISIBLE)"Hide Wi-Fi options" else "Wi-Fi options"
        }},LinearLayout.LayoutParams(-1,-2))
        wifiAddress=EditText(this).apply {
            hint="PC address";contentDescription="Paired PC address"
            inputType=android.text.InputType.TYPE_CLASS_TEXT or android.text.InputType.TYPE_TEXT_VARIATION_URI
            setSingleLine();setText(wifiPairing?.host.orEmpty())
        }.themed {
            setTextColor(palette.ink)
            setHintTextColor(palette.muted)
            backgroundTintList=ColorStateList.valueOf(palette.accent)
        }
        network.addView(wifiAddress,LinearLayout.LayoutParams(-1,dp(50)))
        network.addView(button("Connect to this address").apply {setOnClickListener {connectToWifiAddress()}},LinearLayout.LayoutParams(-1,-2))
        network.addView(button("Paste pairing code").apply {setOnClickListener {pasteWifiPairing()}},LinearLayout.LayoutParams(-1,-2))
        network.addView(button("Forget paired PC").apply {setOnClickListener {
            autoWifi=false;stopClient();wifiPairing=null;selectedWifiPc=null;WifiCredentials.forget(this@MainActivity)
            connected=false;connecting=false;wifiAddress.setText("");updateWifiSaved()
            status.text="PC forgotten. Scan a pairing QR to connect again.";showPanel()
        }},LinearLayout.LayoutParams(-1,-2))
        wifiPanel.addView(network)
        content.addView(wifiPanel);updateWifiSaved()
        connectionMethod.setOnCheckedChangeListener {_,id->
            if(id!=methodId()){
                stopClient();closeUsbLink();connected=false;connecting=false;retryNeeded=false
                autoUsb=true;autoWifi=true;wifiFailures=0;nextWifiAttempt=0
                setMethod(id);status.text=when(id){
                    1->"Select USB accessory on your PC and plug in the cable."
                    2->"Select ADB on your PC and allow USB debugging."
                    else->"Select Wi-Fi on your PC."
                }
                showPanel();connect()
            }
        }
    }

    private fun connectToWifiAddress(){
        val paired=wifiPairing
        if(paired==null||selectedWifiPc?.let {it.id!=paired.id}==true){
            status.text="Pair this PC before connecting to its address."
            return
        }
        try{
            val updated=paired.withHost(wifiAddress.text.toString().trim())
            WifiCredentials.save(this,updated);wifiPairing=updated;updateWifiSaved()
            stopClient();connected=false;connecting=false;autoWifi=true;wifiFailures=0;nextWifiAttempt=0;connect()
        }catch(error:Exception){status.text=error.message}
    }

    private fun scanWifiPairing(){
        IntentIntegrator(this).setDesiredBarcodeFormats(IntentIntegrator.QR_CODE).setPrompt("Scan the addiDisplay pairing QR on your PC")
            .setBeepEnabled(false).setOrientationLocked(false).initiateScan()
    }
    private fun pasteWifiPairing(){
        val dialog=AlertDialog.Builder(this,palette.dialogTheme)
        val entry=EditText(dialog.context).apply {hint="addidisplay://pair?...";setSingleLine();inputType=android.text.InputType.TYPE_CLASS_TEXT or android.text.InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS}
        dialog.setTitle("Pair with your PC").setMessage("Copy the pairing code from Windows and paste it here.").setView(entry)
            .setPositiveButton("Pair"){_,_->acceptPairing(entry.text.toString())}.setNegativeButton("Cancel",null).show()
    }
    private fun requestWifiPairing(pc:WifiDiscovery.Pc){
        status.text="${pc.name} selected. Pair once to connect automatically."
        AlertDialog.Builder(this,palette.dialogTheme).setTitle("Pair with ${pc.name}")
            .setMessage("The address is filled in. Scan this PC's pairing QR or paste its pairing code to connect.")
            .setPositiveButton("Scan QR"){_,_->scanWifiPairing()}.setNeutralButton("Paste code"){_,_->pasteWifiPairing()}
            .setNegativeButton("Cancel",null).show()
    }
    private fun updateWifiSaved(){if(::wifiSaved.isInitialized)wifiSaved.text=selectedWifiPc?.takeIf {it.id!=wifiPairing?.id}?.let {"Selected PC · ${it.name} · pairing needed"}?:wifiPairing?.let {"Paired PC · ${it.host}:${it.port}"}?:"No paired PC yet"}
    private fun selectWifiPc(pc:WifiDiscovery.Pc){
        stopClient();closeUsbLink();connecting=false;connected=false;autoWifi=false
        selectedWifiPc=pc;setMethod(3)
        wifiAddress.setText(pc.host);wifiFailures=0;nextWifiAttempt=0;showPanel()
        try{
            val paired=wifiPairing?.forDiscoveredPc(pc.id,pc.host,pc.port)
            if(paired==null){updateWifiSaved();requestWifiPairing(pc);return}
            WifiCredentials.save(this,paired);wifiPairing=paired;autoWifi=true;updateWifiSaved()
            logConnection("Selected nearby PC ${pc.name} at ${pc.host}:${pc.port}")
            status.text="Connecting to ${pc.name}…";connect()
        }catch(_:Exception){status.text="Could not save the selected PC. Try selecting it again.";updateWifiSaved();updateControls()}
    }
    private fun acceptPairing(code:String){
        try{
            val scanned=WifiPairing.parse(code);val selected=selectedWifiPc
            val pairing=if(selected!=null&&selected.id==scanned.id)scanned.withEndpoint(selected.host,selected.port) else scanned
            WifiCredentials.save(this,pairing);stopClient();closeUsbLink()
            if(selected?.id!=pairing.id)selectedWifiPc=null
            wifiPairing=pairing;autoWifi=true;connected=false;connecting=false;wifiFailures=0;nextWifiAttempt=0
            wifiAddress.setText(pairing.host);setMethod(3);updateWifiSaved()
            status.text="PC paired. Connecting over encrypted Wi-Fi…";connect()
        }catch(_:Exception){status.text="Could not save pairing. Scan the addiDisplay QR on your PC or paste its complete pairing code."}
    }
    private fun findWifiPcs(){
        if(searchingWifi)return
        searchingWifi=true
        status.text="Looking for nearby PCs…"
        val method=methodVersion
        worker.execute {
            val found=try{WifiDiscovery.find()}catch(_:Exception){emptyList()}
            runOnUiThread {
                searchingWifi=false
                if(isDestroyed||!resumed||!wifiMode||methodVersion!=method)return@runOnUiThread
                if(found.isEmpty()){status.text="No PC found. Select Wi-Fi in addiDisplay on the PC, or scan its pairing QR.";return@runOnUiThread}
                AlertDialog.Builder(this,palette.dialogTheme).setTitle("Select a PC to connect")
                    .setItems(found.map {"${if(wifiPairing?.id==it.id)"Connect to" else "Pair and connect to"} ${it.name}\n${it.host}:${it.port}"}.toTypedArray()){_,index->selectWifiPc(found[index])}
                    .setNegativeButton("Cancel",null).show()
            }
        }
    }
    @Deprecated("Legacy scanner callback")
    override fun onActivityResult(requestCode:Int,resultCode:Int,data:Intent?){
        val scan=IntentIntegrator.parseActivityResult(requestCode,resultCode,data)
        if(scan!=null){scan.contents?.let {acceptPairing(it)};return}
        super.onActivityResult(requestCode,resultCode,data)
    }
    override fun onNewIntent(intent:Intent){
        super.onNewIntent(intent);setIntent(intent)
        if(intent.action==UsbManager.ACTION_USB_ACCESSORY_ATTACHED){
            stopClient();closeUsbLink();connected=false;connecting=false;autoUsb=true;retryNeeded=false;setMethod(1);showPanel();connect()
        }
        if(intent.action==Intent.ACTION_VIEW&&intent.data?.scheme=="addidisplay")acceptPairing(intent.data.toString())
    }
    override fun onResume(){super.onResume();resumed=true;if(surfaceReady)connect()}
    override fun onPause(){resumed=false;stopClient();if(connecting)closeUsbLink();connecting=false;connected=false;super.onPause()}
    override fun onConfigurationChanged(configuration:Configuration){super.onConfigurationChanged(configuration);client?.cancelTouch()}
    override fun onWindowFocusChanged(hasFocus:Boolean){super.onWindowFocusChanged(hasFocus);if(hasFocus)hideSystemBars() else client?.cancelTouch()}
    override fun surfaceCreated(holder:SurfaceHolder){surfaceReady=true;applyProfile();connect()}
    override fun surfaceChanged(holder:SurfaceHolder,format:Int,width:Int,height:Int){}
    override fun surfaceDestroyed(holder:SurfaceHolder){surfaceReady=false;stopClient();connecting=false;connected=false}
    override fun onDestroy(){handler.removeCallbacks(usbRetry);unregisterReceiver(usbReceiver);stopClient();closeUsbLink();worker.shutdown();super.onDestroy()}
}
