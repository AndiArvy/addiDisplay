package dev.addidisplay

import android.app.Activity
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
    private val worker=Executors.newSingleThreadExecutor()
    private val generation=AtomicInteger(0)
    @Volatile private var client:VideoClient?=null
    private val prefs by lazy {getSharedPreferences("settings",MODE_PRIVATE)}
    private val ink=Color.rgb(238,244,250)
    private val muted=Color.rgb(153,170,189)
    private val accent=Color.rgb(87,226,190)
    private fun dp(n:Int)=(n*resources.displayMetrics.density).toInt()
    private fun background(color:Int,radius:Int=16)=GradientDrawable().apply {setColor(color);cornerRadius=dp(radius).toFloat()}
    private fun text(value:String,size:Float,color:Int=ink,bold:Boolean=false)=TextView(this).apply {
        text=value;textSize=size;setTextColor(color);if(bold)typeface=Typeface.create("sans-serif-medium",Typeface.NORMAL)
    }
    private fun button(value:String,primary:Boolean=false)=Button(this).apply {
        text=value;isAllCaps=false;textSize=15f;setTextColor(if(primary)Color.rgb(12,32,29) else ink)
        background=RippleDrawable(ColorStateList.valueOf(0x22ffffff),background(if(primary)accent else Color.rgb(36,51,69)),null)
        minHeight=dp(52);setPadding(dp(20),0,dp(20),0)
    }
    private fun spinner(values:List<String>,selected:Int)=Spinner(this).apply {
        background=background(Color.rgb(31,45,63),12)
        adapter=object:ArrayAdapter<String>(this@MainActivity,android.R.layout.simple_spinner_dropdown_item,values){
            private fun row(position:Int,dropdown:Boolean)=text(values[position]+if(dropdown)"" else "  \u25be",15f).apply {
                setPadding(dp(16),dp(16),dp(12),dp(16));setBackgroundColor(Color.rgb(31,45,63));minHeight=dp(54)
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
        overlayEnabled=prefs.getBoolean("fpsOverlay",false)
        compactSettings=prefs.getBoolean("compactSettings",false)
        prefs.edit().putString("resolution",profile.resolution).putInt("fps",profile.fps).putString("token",token).apply()
        File(filesDir,"device.json").writeText(JSONObject().put("model",Build.MODEL).put("nativeWidth",profile.nativeWidth)
            .put("nativeHeight",profile.nativeHeight).put("resolution",profile.resolution).put("fps",profile.fps).toString())
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        window.statusBarColor=Color.rgb(12,19,30);window.navigationBarColor=Color.rgb(12,19,30)
        val root=FrameLayout(this).apply {setBackgroundColor(Color.rgb(12,19,30))}
        surfaceView=SurfaceView(this).also {it.holder.addCallback(this)}
        root.addView(surfaceView,FrameLayout.LayoutParams(-1,-1))
        val content=LinearLayout(this).apply {
            orientation=LinearLayout.VERTICAL;setPadding(dp(28),dp(24),dp(28),dp(24));background=background(Color.rgb(18,29,44),24)
        }
        fun gap(n:Int){content.addView(Space(this),LinearLayout.LayoutParams(1,dp(n)))}
        content.addView(text("addiDisplay",19f,accent,true));gap(20)
        content.addView(text("Your extra screen.",32f,ink,true));gap(8)
        content.addView(text("${Build.MODEL} · ${profile.nativeWidth} × ${profile.nativeHeight} native",14f,muted));gap(20)
        status=text("Ready for a USB connection. Start the Windows app to connect.",15f,muted)
        content.addView(status);gap(24)
        content.addView(text("RESOLUTION",11f,muted,true));gap(8)
        resolution=spinner(StreamProfile.divisors.map {d->
            val p=profile.copy(divisor=d);"${p.resolution.replaceFirstChar { it.uppercase() }} · ${p.width} × ${p.height}"
        },StreamProfile.divisors.indexOf(profile.divisor))
        content.addView(resolution,LinearLayout.LayoutParams(-1,dp(54)));gap(18)
        content.addView(text("FRAME RATE",11f,muted,true));gap(8)
        frameRate=spinner(StreamProfile.rates.map {"$it fps"},StreamProfile.rates.indexOf(profile.fps))
        content.addView(frameRate,LinearLayout.LayoutParams(-1,dp(54)));gap(10)
        content.addView(text("All targets are unlocked. Actual speed depends on your PC and tablet.",12f,muted));gap(18)
        val toggle=Switch(this).apply {
            text="Show FPS counter";textSize=15f;setTextColor(ink);isChecked=overlayEnabled
            thumbTintList=ColorStateList.valueOf(accent)
            setOnCheckedChangeListener {_,value->overlayEnabled=value;prefs.edit().putBoolean("fpsOverlay",value).apply();updateOverlayVisibility()}
        }
        content.addView(toggle);gap(8)
        content.addView(text("Counts decoded frames, including repeats. It does not measure unique images or panel refresh.",12f,muted));gap(20)
        content.addView(Switch(this).apply {
            text="Minimize Settings button";textSize=15f;setTextColor(ink);isChecked=compactSettings
            thumbTintList=ColorStateList.valueOf(accent)
            setOnCheckedChangeListener {_,value->compactSettings=value;prefs.edit().putBoolean("compactSettings",value).apply();updateSettingsShortcut()}
        });gap(8)
        content.addView(text("Keep a small gear button in the corner. Tap it to reopen Settings.",12f,muted));gap(20)
        connectButton=button("Connect display",true).apply {setOnClickListener {applySelection();connect()}}
        content.addView(connectButton,LinearLayout.LayoutParams(-1,dp(52)));gap(10)
        disconnectButton=button("Disconnect").apply {visibility=View.GONE;setOnClickListener {
            stopClient();connected=false;showPanel();status.text="Disconnected. Your Windows server is ready to reconnect.";updateControls()
        }}
        content.addView(disconnectButton,LinearLayout.LayoutParams(-1,dp(48)))
        panel=ScrollView(this).apply {isFillViewport=false;addView(content);isVerticalScrollBarEnabled=false}
        val panelParams=FrameLayout.LayoutParams(minOf(dp(560),resources.displayMetrics.widthPixels-dp(48)),-1,Gravity.CENTER)
        panelParams.setMargins(dp(24),dp(24),dp(24),dp(24));root.addView(panel,panelParams)
        overlay=text("— FPS",13f).apply {setPadding(dp(14),dp(10),dp(14),dp(10));background=background(0xcc0c131e.toInt(),12);visibility=View.GONE}
        root.addView(overlay,FrameLayout.LayoutParams(-2,-2,Gravity.TOP or Gravity.START).apply {setMargins(dp(20),dp(16),0,0)})
        settingsButton=button("Settings").apply {alpha=0.85f;contentDescription="Open or close Settings";setOnClickListener {if(panel.visibility==View.VISIBLE&&connected)panel.visibility=View.GONE else showPanel();hideSystemBars()}}
        root.addView(settingsButton,
            FrameLayout.LayoutParams(-2,dp(44),Gravity.BOTTOM or Gravity.END).apply {setMargins(0,0,dp(20),dp(16))})
        updateSettingsShortcut()
        setContentView(root);root.post {hideSystemBars();applyProfile()}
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
    private fun updateControls(){connectButton.text=if(connected)"Apply & reconnect" else "Connect display";disconnectButton.visibility=if(connected)View.VISIBLE else View.GONE;updateOverlayVisibility()}
    private fun updateOverlayVisibility(){if(::overlay.isInitialized)overlay.visibility=if(overlayEnabled&&connected)View.VISIBLE else View.GONE}
    private fun applySelection(){
        profile=profile.copy(divisor=StreamProfile.divisors[resolution.selectedItemPosition],fps=StreamProfile.rates[frameRate.selectedItemPosition])
        prefs.edit().putString("resolution",profile.resolution).putInt("fps",profile.fps).apply()
        applyProfile()
    }
    private fun applyProfile(){
        val mode=display?.supportedModes?.filter {maxOf(it.physicalWidth,it.physicalHeight)==profile.nativeWidth&&minOf(it.physicalWidth,it.physicalHeight)==profile.nativeHeight}
            ?.minByOrNull {kotlin.math.abs(it.refreshRate-profile.fps)}
        if(mode!=null)window.attributes=window.attributes.apply {preferredDisplayModeId=mode.modeId}
        if(surfaceReady){surfaceView.holder.setFixedSize(profile.width,profile.height)
            surfaceView.holder.surface.setFrameRate(profile.fps.toFloat(),Surface.FRAME_RATE_COMPATIBILITY_FIXED_SOURCE,Surface.CHANGE_FRAME_RATE_ALWAYS)}
    }
    private fun stopClient():VideoClient?{generation.incrementAndGet();val old=client;client=null;old?.stop();return old}
    private fun connect(){
        val old=stopClient();connected=false;updateControls()
        if(!surfaceReady||!resumed)return
        if(token.isEmpty()){status.text="Open addiDisplay on your PC, select this tablet, and click Start display.";showPanel();return}
        val request=generation.get();val selected=profile;val surface=surfaceView.holder.surface
        status.text="Connecting · ${selected.width} × ${selected.height} at ${selected.fps} fps…"
        worker.execute {
            old?.awaitStop();if(generation.get()!=request||!surface.isValid)return@execute
            val connection=VideoClient(surface,selected,token,filesDir,
                {message,active->runOnUiThread {if(!isDestroyed&&generation.get()==request){connected=active;status.text=message;panel.visibility=if(active)View.GONE else View.VISIBLE;updateControls();hideSystemBars()}}},
                {fps->runOnUiThread {if(!isDestroyed&&generation.get()==request)overlay.text="%.0f FPS  ·  %d × %d".format(fps,selected.width,selected.height)}})
            client=connection;if(generation.get()==request)connection.start() else connection.stop()
        }
    }
    override fun onResume(){super.onResume();resumed=true;if(surfaceReady)connect()}
    override fun onPause(){resumed=false;stopClient();super.onPause()}
    override fun onWindowFocusChanged(hasFocus:Boolean){super.onWindowFocusChanged(hasFocus);if(hasFocus)hideSystemBars()}
    override fun surfaceCreated(holder:SurfaceHolder){surfaceReady=true;applyProfile();connect()}
    override fun surfaceChanged(holder:SurfaceHolder,format:Int,width:Int,height:Int){}
    override fun surfaceDestroyed(holder:SurfaceHolder){surfaceReady=false;stopClient()}
    override fun onDestroy(){stopClient();worker.shutdown();super.onDestroy()}
}
