package dev.addidisplay

import android.annotation.SuppressLint
import android.app.Activity
import android.app.AlertDialog
import androidx.core.content.ContextCompat
import android.app.PendingIntent
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.hardware.usb.UsbManager
import android.os.Handler
import android.os.Looper
import android.os.Bundle
import android.os.Build
import android.content.res.ColorStateList
import android.content.res.Configuration
import android.graphics.Color
import android.graphics.Typeface
import android.graphics.drawable.GradientDrawable
import android.graphics.drawable.RippleDrawable
import android.view.*
import android.widget.*
import org.json.JSONObject
import com.google.zxing.integration.android.IntentIntegrator
import java.io.File
import java.util.concurrent.Executors
import java.util.concurrent.atomic.AtomicInteger

class MainActivity : Activity(), SurfaceHolder.Callback {
    private lateinit var surfaceView:SurfaceView
    private lateinit var panel:ScrollView
    private lateinit var status:TextView
    private lateinit var overlay:TextView
    private lateinit var settingsButton:Button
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
    private val ink=Color.rgb(244,247,251)
    private val muted=Color.rgb(169,185,205)
    private val accent=Color.rgb(85,221,192)
    private fun dp(n:Int)=(n*resources.displayMetrics.density).toInt()
    private fun background(color:Int,radius:Int=14)=GradientDrawable().apply {setColor(color);cornerRadius=dp(radius).toFloat();setStroke(dp(1),Color.rgb(42,58,80))}
    private fun text(value:String,size:Float,color:Int=ink,bold:Boolean=false)=TextView(this).apply {
        text=value;textSize=size;setTextColor(color);if(bold)typeface=Typeface.create("sans-serif-medium",Typeface.NORMAL)
    }
    private fun button(value:String,primary:Boolean=false)=Button(this).apply {
        text=value;isAllCaps=false;textSize=15f;setTextColor(if(primary)Color.rgb(12,32,29) else ink)
        background=RippleDrawable(ColorStateList.valueOf(0x22ffffff),background(if(primary)accent else Color.rgb(29,46,67),8),null)
        minHeight=dp(52);setPadding(dp(20),0,dp(20),0)
    }
    private fun spinner(values:List<String>,selected:Int)=Spinner(this).apply {
        background=background(Color.rgb(29,46,67),12)
        adapter=object:ArrayAdapter<String>(this@MainActivity,android.R.layout.simple_spinner_dropdown_item,values){
            private fun row(position:Int,dropdown:Boolean)=text(values[position]+if(dropdown)"" else "  \u25be",15f).apply {
                setPadding(dp(16),dp(16),dp(12),dp(16));setBackgroundColor(Color.rgb(29,46,67));minHeight=dp(54)
            }
            override fun getView(position:Int,convertView:View?,parent:ViewGroup)=row(position,false)
            override fun getDropDownView(position:Int,convertView:View?,parent:ViewGroup)=row(position,true)
        }
        setSelection(selected)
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
        prefs.edit().putString("resolution",profile.resolution).putInt("fps",profile.fps).putString("token",token)
            .putString("transport",transportKey()).apply()
        File(filesDir,"device.json").writeText(JSONObject().put("model",Build.MODEL).put("nativeWidth",profile.nativeWidth)
            .put("nativeHeight",profile.nativeHeight).put("resolution",profile.resolution).put("fps",profile.fps).toString())
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        window.statusBarColor=Color.rgb(11,19,32);window.navigationBarColor=Color.rgb(11,19,32)
        val root=FrameLayout(this).apply {setBackgroundColor(Color.rgb(11,19,32))}
        surfaceView=createDisplaySurface()
        root.addView(surfaceView,FrameLayout.LayoutParams(-1,-1))
        val content=LinearLayout(this).apply {
            orientation=LinearLayout.VERTICAL;setPadding(dp(24),dp(24),dp(24),dp(24));background=background(Color.rgb(21,34,53),14)
        }
        fun gap(n:Int){content.addView(Space(this),LinearLayout.LayoutParams(1,dp(n)))}
        val brand=LinearLayout(this).apply {orientation=LinearLayout.HORIZONTAL;gravity=Gravity.CENTER_VERTICAL}
        brand.addView(ImageView(this).apply {setImageResource(R.drawable.brand_logo);contentDescription="addiDisplay logo";scaleType=ImageView.ScaleType.FIT_CENTER},LinearLayout.LayoutParams(dp(36),dp(36)))
        brand.addView(text("addiDisplay",22f,ink,true),LinearLayout.LayoutParams(-2,-2).apply {marginStart=dp(12)})
        content.addView(brand);gap(12)
        status=text("",14f,muted).apply {tag="connectionStatus";accessibilityLiveRegion=View.ACCESSIBILITY_LIVE_REGION_POLITE}
        createConnectionControls(content);gap(10)
        resumeButton=button("Resume connection",true).apply {setOnClickListener {
            autoUsb=true;autoWifi=true;retryNeeded=false;wifiFailures=0;nextWifiAttempt=0;connect()
        }}
        content.addView(resumeButton,LinearLayout.LayoutParams(-1,-2))
        disconnectButton=button("Pause connection").apply {visibility=View.GONE;setOnClickListener {
            autoUsb=false;autoWifi=false;stopClient();closeUsbLink();connected=false;connecting=false
            status.text="Connection paused.";showPanel()
        }}
        content.addView(disconnectButton,LinearLayout.LayoutParams(-1,-2));gap(8)
        val advanced=LinearLayout(this).apply {orientation=LinearLayout.VERTICAL;visibility=View.GONE}
        content.addView(button("Display settings").apply {setOnClickListener {
            advanced.visibility=if(advanced.visibility==View.VISIBLE)View.GONE else View.VISIBLE
            text=if(advanced.visibility==View.VISIBLE)"Hide display settings" else "Display settings"
            if(advanced.visibility==View.VISIBLE)advanced.post {advanced.requestRectangleOnScreen(android.graphics.Rect(0,0,advanced.width,dp(140)))}
        }},LinearLayout.LayoutParams(-1,-2));gap(8)
        advanced.addView(text("Resolution",14f,muted,true))
        resolution=spinner(StreamProfile.divisors.map {d->
            val p=profile.copy(divisor=d);"${p.resolution.replaceFirstChar { it.uppercase() }} · ${p.width} × ${p.height}"
        },StreamProfile.divisors.indexOf(profile.divisor))
        resolution.tag="streamResolution";resolution.contentDescription="Display resolution"
        advanced.addView(resolution,LinearLayout.LayoutParams(-1,dp(54)))
        advanced.addView(text("Target frame rate",14f,muted,true))
        frameRate=spinner(StreamProfile.rates.map {"$it fps"},StreamProfile.rates.indexOf(profile.fps))
        frameRate.tag="streamFps";frameRate.contentDescription="Target frame rate"
        advanced.addView(frameRate,LinearLayout.LayoutParams(-1,dp(54)))
        advanced.addView(text("Changing resolution or refresh rate briefly restarts the display.",12f,muted))
        connectButton=button("Apply changes",true).apply {tag="connectDisplay";setOnClickListener {applySelection();connect()}}
        advanced.addView(connectButton,LinearLayout.LayoutParams(-1,-2))
        val toggle=Switch(this).apply {
            text="Show FPS counter";textSize=15f;setTextColor(ink);isChecked=overlayEnabled
            thumbTintList=ColorStateList.valueOf(accent)
            setOnCheckedChangeListener {_,value->overlayEnabled=value;prefs.edit().putBoolean("fpsOverlay",value).apply();updateOverlayVisibility()}
        }
        advanced.addView(toggle);advanced.addView(Space(this),LinearLayout.LayoutParams(1,dp(8)))
        advanced.addView(text("Counts decoded frames, including repeats. It does not measure unique images or panel refresh.",12f,muted));advanced.addView(Space(this),LinearLayout.LayoutParams(1,dp(16)))
        advanced.addView(Switch(this).apply {
            text="Minimize Settings button";textSize=15f;setTextColor(ink);isChecked=compactSettings
            thumbTintList=ColorStateList.valueOf(accent)
            setOnCheckedChangeListener {_,value->compactSettings=value;prefs.edit().putBoolean("compactSettings",value).apply();updateSettingsShortcut()}
        });advanced.addView(Space(this),LinearLayout.LayoutParams(1,dp(8)))
        advanced.addView(text("Keep a small gear button in the corner. Tap it to reopen Settings.",12f,muted));advanced.addView(Space(this),LinearLayout.LayoutParams(1,dp(16)))
        content.addView(advanced)
        val selectionListener=object:AdapterView.OnItemSelectedListener {
            override fun onItemSelected(parent:AdapterView<*>?,view:View?,position:Int,id:Long){if(::connectButton.isInitialized)updateControls()}
            override fun onNothingSelected(parent:AdapterView<*>?){}
        }
        resolution.onItemSelectedListener=selectionListener;frameRate.onItemSelectedListener=selectionListener
        panel=ScrollView(this).apply {isFillViewport=false;addView(content);isVerticalScrollBarEnabled=false}
        val panelParams=FrameLayout.LayoutParams(minOf(dp(560),resources.displayMetrics.widthPixels-dp(48)),-1,Gravity.CENTER)
        panelParams.setMargins(dp(24),dp(24),dp(24),dp(24));root.addView(panel,panelParams)
        overlay=text("— FPS",13f).apply {setPadding(dp(14),dp(10),dp(14),dp(10));background=background(0xcc0c131e.toInt(),12);visibility=View.GONE}
        root.addView(overlay,FrameLayout.LayoutParams(-2,-2,Gravity.TOP or Gravity.START).apply {setMargins(dp(20),dp(16),0,0)})
        settingsButton=button("Settings").apply {tag="displaySettingsShortcut";alpha=0.85f;contentDescription="Open or close Settings";setOnClickListener {if(panel.visibility==View.VISIBLE&&connected)panel.visibility=View.GONE else showPanel();hideSystemBars()}}
        root.addView(settingsButton,
            FrameLayout.LayoutParams(-2,dp(44),Gravity.BOTTOM or Gravity.END).apply {setMargins(0,0,dp(20),dp(16))})
        updateSettingsShortcut()
        setContentView(root)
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
    private fun updateSettingsShortcut(){
        if(!::settingsButton.isInitialized)return
        settingsButton.text=if(compactSettings)"\u2699" else "Settings"
        settingsButton.textSize=if(compactSettings)22f else 15f
        settingsButton.minWidth=0;settingsButton.minimumWidth=0
        settingsButton.setPadding(dp(if(compactSettings)8 else 20),0,dp(if(compactSettings)8 else 20),0)
        settingsButton.layoutParams=settingsButton.layoutParams.apply {width=if(compactSettings)dp(48) else -2}
    }
    private fun hideSystemBars(){window.insetsController?.apply {systemBarsBehavior=WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE;hide(WindowInsets.Type.systemBars())}}
    private fun showPanel(){client?.cancelTouch();panel.visibility=View.VISIBLE;updateControls()}
    private fun updateControls(){
        val changed=StreamProfile.divisors.getOrNull(resolution.selectedItemPosition)!=profile.divisor||StreamProfile.rates.getOrNull(frameRate.selectedItemPosition)!=profile.fps
        val canConnect=if(wifiMode)wifiPairing!=null&&selectedWifiPc?.let {it.id!=wifiPairing?.id}!=true else nativeUsb||token.isNotEmpty()
        val automatic=if(wifiMode)autoWifi else autoUsb
        resumeButton.text=if(automatic)"Retry connection" else "Resume connection"
        resumeButton.visibility=if(!connecting&&!connected&&canConnect&&(!automatic||retryNeeded))View.VISIBLE else View.GONE
        connectButton.visibility=if(connected&&changed)View.VISIBLE else View.GONE
        resolution.isEnabled=!connecting;frameRate.isEnabled=!connecting
        disconnectButton.visibility=if(canConnect&&automatic&&(connected||connecting))View.VISIBLE else View.GONE
        settingsButton.visibility=if(connected)View.VISIBLE else View.GONE
        updateOverlayVisibility()
    }
    private fun updateOverlayVisibility(){if(::overlay.isInitialized)overlay.visibility=if(overlayEnabled&&connected)View.VISIBLE else View.GONE}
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
                    {fps->runOnUiThread {if(!isDestroyed&&generation.get()==request)overlay.text="%.0f FPS  ·  %d × %d".format(fps,chosen.width,chosen.height)}},usb)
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
        connectionMethod=RadioGroup(this).apply {
            orientation=RadioGroup.HORIZONTAL
            contentDescription="Connection method"
            listOf("USB accessory","ADB","Wi-Fi").forEachIndexed {index,label->
                addView(RadioButton(this@MainActivity).apply {
                    id=index+1;text=label;textSize=14f;setTextColor(ink)
                    buttonTintList=ColorStateList.valueOf(accent)
                    minHeight=dp(48);setPadding(dp(2),0,dp(4),0)
                },RadioGroup.LayoutParams(0,-2,if(index==0)1.55f else 1f))
            }
            check(methodId())
        }
        content.addView(connectionMethod,LinearLayout.LayoutParams(-1,-2))
        content.addView(status)
        wifiPanel=LinearLayout(this).apply {orientation=LinearLayout.VERTICAL;visibility=if(wifiMode)View.VISIBLE else View.GONE}
        wifiSaved=text("",13f,muted);wifiPanel.addView(wifiSaved)
        val actions=LinearLayout(this).apply {orientation=LinearLayout.HORIZONTAL}
        actions.addView(button("Scan QR",true).apply {setOnClickListener {scanWifiPairing()}},LinearLayout.LayoutParams(0,-2,1f))
        actions.addView(button("Find nearby PCs").apply {tag="findWifiPcs";setOnClickListener {findWifiPcs()}},LinearLayout.LayoutParams(0,-2,1f))
        wifiPanel.addView(actions)
        val network=LinearLayout(this).apply {orientation=LinearLayout.VERTICAL;visibility=View.GONE}
        wifiPanel.addView(button("Wi-Fi options").apply {setOnClickListener {
            network.visibility=if(network.visibility==View.VISIBLE)View.GONE else View.VISIBLE
            text=if(network.visibility==View.VISIBLE)"Hide Wi-Fi options" else "Wi-Fi options"
        }},LinearLayout.LayoutParams(-1,-2))
        wifiAddress=EditText(this).apply {
            hint="PC address";contentDescription="Paired PC address";setTextColor(ink);setHintTextColor(muted)
            inputType=android.text.InputType.TYPE_CLASS_TEXT or android.text.InputType.TYPE_TEXT_VARIATION_URI
            setSingleLine();setText(wifiPairing?.host.orEmpty())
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
        val entry=EditText(this).apply {hint="addidisplay://pair?...";setSingleLine();inputType=android.text.InputType.TYPE_CLASS_TEXT or android.text.InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS}
        AlertDialog.Builder(this).setTitle("Pair with your PC").setMessage("Copy the pairing code from Windows and paste it here.").setView(entry)
            .setPositiveButton("Pair"){_,_->acceptPairing(entry.text.toString())}.setNegativeButton("Cancel",null).show()
    }
    private fun requestWifiPairing(pc:WifiDiscovery.Pc){
        status.text="${pc.name} selected. Pair once to connect automatically."
        AlertDialog.Builder(this).setTitle("Pair with ${pc.name}")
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
                AlertDialog.Builder(this).setTitle("Select a PC to connect")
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
