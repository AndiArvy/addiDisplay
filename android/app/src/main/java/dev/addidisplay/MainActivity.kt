package dev.addidisplay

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
    private var wifiFailures=0
    private var nextWifiAttempt=0L
    private var wifiPairing:WifiPairing?=null
    private var selectedWifiPc:WifiDiscovery.Pc?=null
    @Volatile private var pendingWifi:java.net.Socket?=null
    private lateinit var connectionMethod:Spinner
    private lateinit var wifiPanel:LinearLayout
    private lateinit var wifiAddress:EditText
    private lateinit var wifiSaved:TextView
    private var connecting=false
    private var autoUsb=true
    private var permissionPending=false
    private val usbSelection=UsbProfileSelection()
    @Volatile private var usbLink:UsbAccessoryLink?=null
    private val usbManager by lazy {getSystemService(USB_SERVICE) as UsbManager}
    private val handler=Handler(Looper.getMainLooper())
    private val permissionAction="dev.addidisplay.USB_PERMISSION"
    private val usbReceiver=object:BroadcastReceiver(){
        override fun onReceive(context:Context,intent:Intent){
            if(intent.action==permissionAction){permissionPending=false;if(usbManager.accessoryList?.any {UsbAccessoryLink.matches(it)&&usbManager.hasPermission(it)}==true)connect() else {autoUsb=false;status.text="USB permission was not granted. Tap Start streaming to try again."}}
            if(intent.action==UsbManager.ACTION_USB_ACCESSORY_DETACHED&&nativeUsb){
                stopClient();usbLink?.close();usbLink=null;connected=false;connecting=false
                if(::status.isInitialized){status.text="USB accessory disconnected. Reconnect the cable.";showPanel()}
            }
        }
    }
    private val usbRetry=object:Runnable {
        override fun run(){
            if(nativeUsb&&autoUsb&&resumed&&surfaceReady&&!connected&&!connecting&&!permissionPending&&usbManager.accessoryList?.any {UsbAccessoryLink.matches(it)}==true)connect()
            if(wifiMode&&autoWifi&&wifiPairing!=null&&resumed&&surfaceReady&&!connected&&!connecting&&android.os.SystemClock.elapsedRealtime()>=nextWifiAttempt)connect()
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
        nativeUsb=intent.action==UsbManager.ACTION_USB_ACCESSORY_ATTACHED||(!intent.hasExtra("token")&&prefs.getString("transport","adb")=="usb")
        wifiPairing=WifiCredentials.load(this)
        wifiMode=!intent.hasExtra("token")&&intent.action!=UsbManager.ACTION_USB_ACCESSORY_ATTACHED&&prefs.getString("transport","adb")=="wifi"
        if(intent.action==Intent.ACTION_VIEW&&intent.data?.scheme=="addidisplay"){
            try{wifiPairing=WifiPairing.parse(intent.data.toString());WifiCredentials.save(this,wifiPairing!!);wifiMode=true;nativeUsb=false}catch(_:Exception){}
        }
        overlayEnabled=prefs.getBoolean("fpsOverlay",false)
        compactSettings=prefs.getBoolean("compactSettings",false)
        prefs.edit().putString("resolution",profile.resolution).putInt("fps",profile.fps).putString("token",token).apply()
        File(filesDir,"device.json").writeText(JSONObject().put("model",Build.MODEL).put("nativeWidth",profile.nativeWidth)
            .put("nativeHeight",profile.nativeHeight).put("resolution",profile.resolution).put("fps",profile.fps).toString())
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        window.statusBarColor=Color.rgb(11,19,32);window.navigationBarColor=Color.rgb(11,19,32)
        val root=FrameLayout(this).apply {setBackgroundColor(Color.rgb(11,19,32))}
        surfaceView=SurfaceView(this).also {it.holder.addCallback(this)}
        root.addView(surfaceView,FrameLayout.LayoutParams(-1,-1))
        val content=LinearLayout(this).apply {
            orientation=LinearLayout.VERTICAL;setPadding(dp(24),dp(24),dp(24),dp(24));background=background(Color.rgb(21,34,53),14)
        }
        fun gap(n:Int){content.addView(Space(this),LinearLayout.LayoutParams(1,dp(n)))}
        val brand=LinearLayout(this).apply {orientation=LinearLayout.HORIZONTAL;gravity=Gravity.CENTER_VERTICAL}
        brand.addView(ImageView(this).apply {setImageResource(R.drawable.brand_logo);contentDescription="addiDisplay logo";scaleType=ImageView.ScaleType.FIT_CENTER},LinearLayout.LayoutParams(dp(36),dp(36)))
        brand.addView(text("addiDisplay",22f,ink,true),LinearLayout.LayoutParams(-2,-2).apply {marginStart=dp(12)})
        content.addView(brand);gap(24)
        content.addView(text("Your tablet display",24f,ink,true));gap(8)
        content.addView(text("${Build.MODEL} \u00b7 ${profile.nativeWidth} \u00d7 ${profile.nativeHeight} native",14f,muted));gap(16)
        status=text("Connect this tablet to your PC using USB, then start streaming in the Windows app.",14f,muted).apply {tag="connectionStatus";accessibilityLiveRegion=View.ACCESSIBILITY_LIVE_REGION_POLITE}
        content.addView(status);gap(24)
        createConnectionControls(content);gap(24)
        content.addView(text("Resolution",14f,muted,true));gap(8)
        resolution=spinner(StreamProfile.divisors.map {d->
            val p=profile.copy(divisor=d);"${p.resolution.replaceFirstChar { it.uppercase() }} · ${p.width} × ${p.height}"
        },StreamProfile.divisors.indexOf(profile.divisor))
        resolution.tag="streamResolution";resolution.contentDescription="Display resolution"
        content.addView(resolution,LinearLayout.LayoutParams(-1,dp(54)));gap(18)
        content.addView(text("Target frame rate",14f,muted,true));gap(8)
        frameRate=spinner(StreamProfile.rates.map {"$it fps"},StreamProfile.rates.indexOf(profile.fps))
        frameRate.tag="streamFps";frameRate.contentDescription="Target frame rate"
        content.addView(frameRate,LinearLayout.LayoutParams(-1,dp(54)));gap(10)
        content.addView(text("Native gives the sharpest image. A lower resolution can improve performance.",12f,muted));gap(18)
        val advanced=LinearLayout(this).apply {orientation=LinearLayout.VERTICAL;visibility=View.GONE}
        content.addView(button("More settings").apply {setOnClickListener {advanced.visibility=if(advanced.visibility==View.VISIBLE)View.GONE else View.VISIBLE;text=if(advanced.visibility==View.VISIBLE)"Fewer settings" else "More settings"}},LinearLayout.LayoutParams(-1,dp(48)));gap(12)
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
        content.addView(advanced);gap(12)
        content.addView(text("Changing display settings briefly restarts the stream.",13f,muted));gap(12)
        connectButton=button("Start streaming",true).apply {tag="connectDisplay";setOnClickListener {
            if(wifiMode&&wifiPairing!=null&&(selectedWifiPc==null||selectedWifiPc?.id==wifiPairing?.id)){try{wifiPairing=wifiPairing!!.withHost(wifiAddress.text.toString().trim());WifiCredentials.save(this@MainActivity,wifiPairing!!)}catch(error:Exception){status.text=error.message;return@setOnClickListener}}
            applySelection();autoUsb=true;autoWifi=true;wifiFailures=0;nextWifiAttempt=0;connect()
        }}
        content.addView(connectButton,LinearLayout.LayoutParams(-1,dp(52)));gap(10)
        disconnectButton=button("Disconnect").apply {visibility=View.GONE;setOnClickListener {
            autoUsb=false;autoWifi=false;stopClient();connected=false;connecting=false;showPanel();status.text="Disconnected. Your Windows server is ready to reconnect.";updateControls()
        }}
        content.addView(disconnectButton,LinearLayout.LayoutParams(-1,dp(48)))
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
        settingsButton=button("Settings").apply {alpha=0.85f;contentDescription="Open or close Settings";setOnClickListener {if(panel.visibility==View.VISIBLE&&connected)panel.visibility=View.GONE else showPanel();hideSystemBars()}}
        root.addView(settingsButton,
            FrameLayout.LayoutParams(-2,dp(44),Gravity.BOTTOM or Gravity.END).apply {setMargins(0,0,dp(20),dp(16))})
        updateSettingsShortcut()
        setContentView(root)
        val filter=IntentFilter(permissionAction).apply {addAction(UsbManager.ACTION_USB_ACCESSORY_DETACHED)}
        ContextCompat.registerReceiver(this,usbReceiver,filter,ContextCompat.RECEIVER_NOT_EXPORTED)
        handler.post(usbRetry);root.post {hideSystemBars();applyProfile()}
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
    private fun showPanel(){panel.visibility=View.VISIBLE;updateControls()}
    private fun updateControls(){
        val changed=StreamProfile.divisors.getOrNull(resolution.selectedItemPosition)!=profile.divisor||StreamProfile.rates.getOrNull(frameRate.selectedItemPosition)!=profile.fps
        connectButton.text=if(connecting)"Connecting..." else if(connected)"Apply changes" else "Start streaming"
        connectButton.visibility=if(connected&&!changed)View.GONE else View.VISIBLE
        connectButton.isEnabled=!connecting;connectButton.alpha=if(connecting)0.5f else 1f
        resolution.isEnabled=!connecting;frameRate.isEnabled=!connecting
        disconnectButton.visibility=if(connected)View.VISIBLE else View.GONE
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
    private fun stopClient():VideoClient?{generation.incrementAndGet();pendingWifi?.close();pendingWifi=null;val old=client?:previousClient;client=null;previousClient=old;old?.stop();return old}
    private fun connect(){
        if(wifiMode&&!autoWifi)return
        if((nativeUsb||wifiMode)&&connecting)return
        val old=stopClient();connected=false;updateControls()
        if(!surfaceReady||!resumed)return
        val accessory=if(nativeUsb)usbManager.accessoryList?.firstOrNull {UsbAccessoryLink.matches(it)} else null
        if(nativeUsb&&accessory==null){status.text="Waiting for the Windows USB accessory connection.";showPanel();return}
        if(accessory!=null&&!usbManager.hasPermission(accessory)){
            if(!permissionPending){permissionPending=true;usbManager.requestPermission(accessory,PendingIntent.getBroadcast(this,0,Intent(permissionAction).setPackage(packageName),PendingIntent.FLAG_IMMUTABLE or PendingIntent.FLAG_UPDATE_CURRENT))}
            status.text="Allow addiDisplay to use the USB accessory on this tablet.";showPanel();return
        }
        if(wifiMode&&selectedWifiPc?.let {it.id!=wifiPairing?.id}==true){autoWifi=false;showPanel();requestWifiPairing(selectedWifiPc!!);return}
        if(wifiMode&&wifiPairing==null){status.text="Start the Wi-Fi server on your PC, then scan its pairing QR here.";showPanel();return}
        if(!nativeUsb&&!wifiMode&&token.isEmpty()){status.text="Open addiDisplay on your PC, select this tablet, and click Start streaming.";showPanel();return}
        connecting=true;updateControls()
        val request=generation.get();val selected=profile;val surface=surfaceView.holder.surface
        status.text="Connecting · ${selected.width} × ${selected.height} at ${selected.fps} fps…"
        worker.execute {
            try {
                old?.awaitStop();if(generation.get()!=request)return@execute
                check(surface.isValid){"Display surface changed. Reconnecting..."}
                var chosen=selected;var sessionToken=token;var usb:StreamConnection?=null
                if(wifiMode){
                    var pairing=wifiPairing?:error("Pair this PC first")
                    if(wifiFailures>0&&wifiFailures%3==0){
                        val found=WifiDiscovery.find().firstOrNull {it.id==pairing.id}
                        if(found!=null){pairing=pairing.forDiscoveredPc(found.id,found.host,found.port)!!;wifiPairing=pairing;WifiCredentials.save(this@MainActivity,pairing);runOnUiThread {if(generation.get()==request){wifiAddress.setText(found.host);updateWifiSaved()}}}
                    }
                    if(generation.get()!=request)return@execute
                    val session=WifiConnection.open(this@MainActivity,pairing,Build.MODEL){pending->pendingWifi=pending;if(generation.get()!=request)pending?.close()}
                    val target=usbSelection.negotiate(session.token,session.divisor,session.fps)
                    chosen=selected.copy(divisor=target[0],fps=target[1]);sessionToken=session.token;usb=session.connection
                    runOnUiThread {if(generation.get()==request){profile=chosen;resolution.setSelection(StreamProfile.divisors.indexOf(chosen.divisor));frameRate.setSelection(StreamProfile.rates.indexOf(chosen.fps));applyProfile()}}
                }
                if(accessory!=null){
                    val link=usbLink ?: UsbAccessoryLink(usbManager,accessory).also {usbLink=it}
                    val session=link.begin(selected,usbSelection);chosen=session.profile;sessionToken=session.token;usb=session.connection
                    runOnUiThread {if(generation.get()==request){profile=chosen;resolution.setSelection(StreamProfile.divisors.indexOf(chosen.divisor));frameRate.setSelection(StreamProfile.rates.indexOf(chosen.fps));applyProfile()}}
                }
                if(generation.get()!=request){usb?.close();return@execute}
                prefs.edit().putString("transport",if(wifiMode)"wifi" else if(accessory!=null)"usb" else "adb").putString("resolution",chosen.resolution).putInt("fps",chosen.fps).apply()
                logConnection("Connecting ${chosen.id} via ${if(wifiMode)"wifi-tls" else if(accessory!=null)"usb-accessory" else "adb"}")
                val connection=VideoClient(surface,chosen,sessionToken,filesDir,
                    {message,active->runOnUiThread {if(!isDestroyed&&generation.get()==request){logConnection(message);connecting=false;connected=active;if(wifiMode){if(active)wifiFailures=0 else scheduleWifiRetry()};status.text=message;panel.visibility=if(active)View.GONE else View.VISIBLE;updateControls();hideSystemBars()}}},
                    {fps->runOnUiThread {if(!isDestroyed&&generation.get()==request)overlay.text="%.0f FPS  ·  %d × %d".format(fps,chosen.width,chosen.height)}},usb)
                client=connection;if(generation.get()==request)connection.start() else connection.stop()
            }catch(error:Exception){
                logConnection("Reconnect: ${error.message}")
                runOnUiThread {if(!isDestroyed&&generation.get()==request){connecting=false;connected=false;if(wifiMode)scheduleWifiRetry();status.text=if(wifiMode)"Wi-Fi: ${error.message}. Start the PC server, choose its Wi-Fi or hotspot address, and use Allow Wi-Fi through Firewall on the PC." else error.message;showPanel();updateControls()}}
            }
        }
    }
    private fun scheduleWifiRetry(){
        wifiFailures=(wifiFailures+1).coerceAtMost(1000000)
        val delay=longArrayOf(1000,2000,4000,8000)[(wifiFailures-1).coerceIn(0,3)]
        nextWifiAttempt=android.os.SystemClock.elapsedRealtime()+delay
    }
    private fun createConnectionControls(content:LinearLayout){
        content.addView(text("Connection method",14f,muted,true))
        connectionMethod=spinner(listOf("USB accessory · direct","ADB · developer connection","Wi-Fi · local network"),if(wifiMode)2 else if(nativeUsb)0 else 1)
        connectionMethod.contentDescription="Connection method";content.addView(connectionMethod,LinearLayout.LayoutParams(-1,dp(54)))
        wifiPanel=LinearLayout(this).apply {orientation=LinearLayout.VERTICAL;visibility=if(wifiMode)View.VISIBLE else View.GONE}
        wifiPanel.addView(text("Start the Wi-Fi server in Windows, then scan its pairing QR. Both devices need the same local network.",13f,muted))
        wifiSaved=text("",13f,muted);wifiPanel.addView(wifiSaved)
        wifiAddress=EditText(this).apply {
            hint="PC address, for example 192.168.1.10";contentDescription="Paired PC address";setTextColor(ink);setHintTextColor(muted)
            inputType=android.text.InputType.TYPE_CLASS_TEXT or android.text.InputType.TYPE_TEXT_VARIATION_URI
            setSingleLine();setText(wifiPairing?.host.orEmpty())
        };wifiPanel.addView(wifiAddress,LinearLayout.LayoutParams(-1,dp(54)))
        wifiPanel.addView(button("Scan pairing QR",true).apply {setOnClickListener {scanWifiPairing()}},LinearLayout.LayoutParams(-1,dp(50)))
        wifiPanel.addView(button("Paste pairing code").apply {setOnClickListener {pasteWifiPairing()}},LinearLayout.LayoutParams(-1,dp(50)))
        wifiPanel.addView(button("Find nearby PCs").apply {tag="findWifiPcs";setOnClickListener {findWifiPcs()}},LinearLayout.LayoutParams(-1,dp(50)))
        wifiPanel.addView(button("Forget paired PC").apply {setOnClickListener {
            autoWifi=false;stopClient();wifiPairing=null;selectedWifiPc=null;WifiCredentials.forget(this@MainActivity);connected=false;connecting=false;wifiAddress.setText("");updateWifiSaved();showPanel();status.text="PC forgotten. Scan a pairing QR to connect again."
        }},LinearLayout.LayoutParams(-1,dp(50)))
        content.addView(wifiPanel);updateWifiSaved()
        connectionMethod.onItemSelectedListener=object:AdapterView.OnItemSelectedListener {
            override fun onItemSelected(parent:AdapterView<*>?,view:View?,position:Int,id:Long){
                val previous=if(wifiMode)2 else if(nativeUsb)0 else 1;if(position==previous)return
                stopClient();usbLink?.close();usbLink=null;connected=false;connecting=false;nativeUsb=position==0;wifiMode=position==2
                autoUsb=true;autoWifi=true;wifiFailures=0;nextWifiAttempt=0;wifiPanel.visibility=if(wifiMode)View.VISIBLE else View.GONE
                prefs.edit().putString("transport",if(wifiMode)"wifi" else if(nativeUsb)"usb" else "adb").apply()
                if(::panel.isInitialized){showPanel();connect()}
            }
            override fun onNothingSelected(parent:AdapterView<*>?){}
        }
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
        stopClient();usbLink?.close();usbLink=null;connecting=false;connected=false;autoWifi=false
        wifiMode=true;nativeUsb=false;selectedWifiPc=pc;wifiPanel.visibility=View.VISIBLE;connectionMethod.setSelection(2)
        wifiAddress.setText(pc.host);wifiFailures=0;nextWifiAttempt=0;prefs.edit().putString("transport","wifi").apply();showPanel()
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
            WifiCredentials.save(this,pairing);stopClient();usbLink?.close();usbLink=null
            if(selected?.id!=pairing.id)selectedWifiPc=null
            wifiPairing=pairing;wifiMode=true;nativeUsb=false;autoWifi=true;connected=false;connecting=false;wifiFailures=0;nextWifiAttempt=0
            wifiAddress.setText(pairing.host);wifiPanel.visibility=View.VISIBLE;connectionMethod.setSelection(2);updateWifiSaved()
            prefs.edit().putString("transport","wifi").apply();status.text="PC paired. Connecting over encrypted Wi-Fi…";connect()
        }catch(_:Exception){status.text="Could not save pairing. Scan the addiDisplay QR on your PC or paste its complete pairing code."}
    }
    private fun findWifiPcs(){
        status.text="Looking for nearby PCs…"
        worker.execute {
            val found=try{WifiDiscovery.find()}catch(_:Exception){emptyList()}
            runOnUiThread {if(!isDestroyed&&resumed){
                if(found.isEmpty()){status.text="No PC found. Start its Wi-Fi server and use Allow Wi-Fi through Firewall on the PC. Choose its Wi-Fi or hotspot address when scanning the QR.";return@runOnUiThread}
                AlertDialog.Builder(this).setTitle("Select a PC to connect")
                    .setItems(found.map {"${if(wifiPairing?.id==it.id)"Connect to" else "Pair and connect to"} ${it.name}\n${it.host}:${it.port}"}.toTypedArray()){_,index->selectWifiPc(found[index])}
                    .setNegativeButton("Cancel",null).show()
            }}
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
            stopClient();usbLink?.close();usbLink=null;connecting=false;nativeUsb=true;wifiMode=false;autoUsb=true;wifiPanel.visibility=View.GONE;connectionMethod.setSelection(0);connect()
        }
        if(intent.action==Intent.ACTION_VIEW&&intent.data?.scheme=="addidisplay")acceptPairing(intent.data.toString())
    }
    override fun onResume(){super.onResume();resumed=true;if(surfaceReady)connect()}
    override fun onPause(){resumed=false;stopClient();if(connecting){usbLink?.close();usbLink=null};connecting=false;connected=false;super.onPause()}
    override fun onWindowFocusChanged(hasFocus:Boolean){super.onWindowFocusChanged(hasFocus);if(hasFocus)hideSystemBars()}
    override fun surfaceCreated(holder:SurfaceHolder){surfaceReady=true;applyProfile();connect()}
    override fun surfaceChanged(holder:SurfaceHolder,format:Int,width:Int,height:Int){}
    override fun surfaceDestroyed(holder:SurfaceHolder){surfaceReady=false;stopClient();connecting=false;connected=false}
    override fun onDestroy(){handler.removeCallbacks(usbRetry);unregisterReceiver(usbReceiver);stopClient();usbLink?.close();usbLink=null;worker.shutdown();super.onDestroy()}
}
