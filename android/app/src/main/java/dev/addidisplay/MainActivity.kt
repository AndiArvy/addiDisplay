package dev.addidisplay

import android.app.Activity
import android.os.Bundle
import android.view.*
import android.widget.*
import java.io.File
import java.util.concurrent.Executors
import java.util.concurrent.atomic.AtomicInteger

class MainActivity : Activity(), SurfaceHolder.Callback {
    private lateinit var surfaceView: SurfaceView
    private lateinit var status: TextView
    private lateinit var controls: LinearLayout
    private var profile = StreamProfile.presets.first()
    private var token = ""
    private var surfaceReady = false
    private var resumed = false
    private val worker = Executors.newSingleThreadExecutor()
    private val generation = AtomicInteger(0)
    @Volatile private var client: VideoClient? = null

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        val preferences = getSharedPreferences("settings",MODE_PRIVATE)
        profile = StreamProfile.find(intent.getStringExtra("profile") ?: preferences.getString("profile",null))
        token = intent.getStringExtra("token") ?: ""
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        surfaceView = SurfaceView(this).also { it.holder.addCallback(this) }
        status = TextView(this).apply { textSize=18f;setTextColor(0xffeeeeee.toInt());setPadding(24,16,24,16)
            text="Connect the tablet by USB and start addiDisplay on Windows." }
        val selector = Spinner(this).apply {
            adapter=ArrayAdapter(this@MainActivity,android.R.layout.simple_spinner_dropdown_item,StreamProfile.presets)
            setSelection(StreamProfile.presets.indexOf(profile))
        }
        selector.onItemSelectedListener=object:AdapterView.OnItemSelectedListener {
            override fun onItemSelected(parent:AdapterView<*>?,view:View?,position:Int,id:Long){
                val next=StreamProfile.presets[position]
                if(next==profile)return
                profile=next;preferences.edit().putString("profile",next.id).apply();applyProfile();connect()
            }
            override fun onNothingSelected(parent:AdapterView<*>?){}
        }
        controls=LinearLayout(this).apply {
            orientation=LinearLayout.VERTICAL;setBackgroundColor(0xee111827.toInt())
            addView(selector)
            addView(Button(this@MainActivity).apply { text="Connect / reconnect";setOnClickListener { connect() } })
            addView(Button(this@MainActivity).apply { text="Check decoder support";setOnClickListener { probe() } })
            addView(status)
        }
        val layout=FrameLayout(this)
        layout.addView(surfaceView,FrameLayout.LayoutParams(-1,-1))
        layout.addView(controls,FrameLayout.LayoutParams(-1,ViewGroup.LayoutParams.WRAP_CONTENT))
        layout.addView(Button(this).apply { text="Settings";setOnClickListener {
            controls.visibility=if(controls.visibility==View.VISIBLE)View.GONE else View.VISIBLE
        } },FrameLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT,ViewGroup.LayoutParams.WRAP_CONTENT,Gravity.BOTTOM or Gravity.END))
        setContentView(layout)
        layout.post { window.insetsController?.hide(WindowInsets.Type.systemBars());applyProfile() }
    }
    private fun applyProfile(){
        val mode=display?.supportedModes?.filter {
            maxOf(it.physicalWidth,it.physicalHeight)==3200&&minOf(it.physicalWidth,it.physicalHeight)==2136
        }?.minByOrNull { kotlin.math.abs(it.refreshRate-profile.fps) }
        if(mode!=null)window.attributes=window.attributes.apply { preferredDisplayModeId=mode.modeId }
        if(surfaceReady){
            surfaceView.holder.setFixedSize(profile.width,profile.height)
            surfaceView.holder.surface.setFrameRate(profile.fps.toFloat(),Surface.FRAME_RATE_COMPATIBILITY_FIXED_SOURCE,Surface.CHANGE_FRAME_RATE_ALWAYS)
        }
    }
    private fun stopClient():VideoClient? {
        generation.incrementAndGet();val previous=client;client=null;previous?.stop();return previous
    }
    private fun connect(){
        val old=stopClient()
        if(!surfaceReady||!resumed)return
        if(token.isEmpty()){status.text="Start tools/start-display.ps1 on Windows to pair this USB session.";return}
        val request=generation.get();val selected=profile;val surface=surfaceView.holder.surface
        status.text="Connecting ${selected.label}..."
        worker.execute {
            old?.awaitStop()
            if(generation.get()!=request||!surface.isValid)return@execute
            val connection=VideoClient(surface,selected,token,filesDir){message,connected ->runOnUiThread {
                if(!isDestroyed&&generation.get()==request){status.text=message;controls.visibility=if(connected)View.GONE else View.VISIBLE}
            }}
            client=connection
            if(generation.get()==request)connection.start() else connection.stop()
        }
    }
    private fun probe(){
        val old=stopClient();if(!surfaceReady)return
        val request=generation.get();val selected=profile;val surface=surfaceView.holder.surface
        status.text="Checking ${selected.label}..."
        worker.execute {
            old?.awaitStop()
            try {
                val report=CapabilityProbe.collect(this,surface,selected)
                File(filesDir,"capabilities-${selected.id}.json").writeText(report.toString(2))
                runOnUiThread { if(!isDestroyed&&generation.get()==request)status.text="Decoder report saved for ${selected.label}." }
            }catch(e:Exception){runOnUiThread {if(!isDestroyed&&generation.get()==request)status.text="Probe failed: $e"}}
        }
    }
    override fun onResume(){super.onResume();resumed=true;if(surfaceReady)connect()}
    override fun onPause(){resumed=false;stopClient();super.onPause()}
    override fun surfaceCreated(holder:SurfaceHolder){surfaceReady=true;applyProfile();connect()}
    override fun surfaceChanged(holder:SurfaceHolder,format:Int,width:Int,height:Int){}
    override fun surfaceDestroyed(holder:SurfaceHolder){surfaceReady=false;stopClient()}
    override fun onDestroy(){stopClient();worker.shutdown();super.onDestroy()}
}
