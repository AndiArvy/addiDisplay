// SPDX-FileCopyrightText: 2026 AndiArvy
// SPDX-License-Identifier: GPL-3.0-only
// See LICENSE and NOTICE for the license and attribution terms.

package dev.addidisplay

import android.annotation.SuppressLint
import android.app.Activity
import android.app.PendingIntent
import android.content.ActivityNotFoundException
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.content.res.Configuration
import android.hardware.usb.UsbManager
import android.net.Uri
import android.os.Build
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.os.SystemClock
import android.view.Surface
import android.view.SurfaceHolder
import android.view.SurfaceView
import android.view.WindowManager
import android.window.OnBackInvokedDispatcher
import android.widget.Toast
import androidx.core.content.ContextCompat
import androidx.core.view.WindowCompat
import com.google.zxing.integration.android.IntentIntegrator
import org.json.JSONObject
import java.io.File
import java.net.Socket
import java.util.concurrent.Executors
import java.util.concurrent.atomic.AtomicInteger

class MainActivity : Activity(), SurfaceHolder.Callback {
    private lateinit var surfaceView: SurfaceView
    private lateinit var screen: ReceiverScreen
    private lateinit var profile: StreamProfile
    private var transport = Transport.USB
    private val nativeUsb get() = transport == Transport.USB
    private val wifiMode get() = transport == Transport.WIFI
    private var token = ""
    private var surfaceReady = false
    private var resumed = false
    private var connected = false
    private var connecting = false
    private var displayRequest: StreamProfile? = null
    private val decoderRecovery = DecoderRecovery()
    private val workingModeKey get() = "renderedMode.${transport.preference}"
    private var autoUsb = true
    private var autoWifi = true
    private var retryNeeded = false
    private var presetToken: String? = null
    private var requestedPreset = 0
    private var requestedControls = 0L
    private var offlineTiming = false
    private var activeToken: String? = null
    internal val modes by lazy { DeviceModes(this) }

    internal fun applyQuickPreset(id: Int, divisor: Int, fps: Int, active: DisplayControls?) {
        if (!connected || activeToken == null) return
        requestedControls = active?.bitrateSettings() ?: 0L
        requestedPreset = id
        presetToken = activeToken
        applyDisplaySelection(divisor, fps, true, quick = true)
    }
    private val usbPermission = UsbPermissionRequest()
    private var searchingWifi = false
    private var searchRevision = 0
    private var wifiFailures = 0
    private var nextWifiAttempt = 0L
    private var wifiPairing: WifiPairing? = null
    private var selectedWifiPc: WifiDiscovery.Pc? = null
    private val usbSelection = UsbProfileSelection()
    private val usbLinkLock = Any()
    @Volatile private var pendingWifi: Socket? = null
    @Volatile private var usbLink: UsbAccessoryLink? = null
    private val usbManager by lazy { getSystemService(USB_SERVICE) as UsbManager }
    private val handler = Handler(Looper.getMainLooper())
    private val worker = Executors.newSingleThreadExecutor()
    private val generation = AtomicInteger(0)
    @Volatile private var client: VideoClient? = null
    private var previousClient: VideoClient? = null
    private val prefs by lazy { getSharedPreferences("settings", MODE_PRIVATE) }
    private var phase = ConnectionPhase.WAITING
    private var detail = ""
    private var technicalDetail: String? = null

    private val permissionAction = "dev.addidisplay.USB_PERMISSION"
    private val usbReceiver = object : BroadcastReceiver() {
        override fun onReceive(context: Context, intent: Intent) {
            if (intent.action == permissionAction) {
                if (!usbPermission.complete(intent.identifier)) return
                if (!nativeUsb || !autoUsb) return
                val accessory = usbManager.accessoryList?.firstOrNull { UsbAccessoryLink.matches(it) }
                if (accessory == null) {
                    // A late permission response after detach must not pause the next connection.
                    logConnection("USB permission response without an attached accessory")
                    return
                }
                if (usbManager.hasPermission(accessory)) {
                    logConnection("USB permission granted")
                    connect()
                } else {
                    logConnection("USB permission not granted")
                    autoUsb = false
                    present(ConnectionPhase.PAUSED, "Allow USB access in the Android prompt to use this accessory.")
                }
            }
            if (intent.action == UsbManager.ACTION_USB_ACCESSORY_DETACHED && nativeUsb &&
                usbManager.accessoryList?.any { UsbAccessoryLink.matches(it) } != true) {
                logConnection("USB accessory detached")
                usbPermission.cancel()
                stopClient()
                closeUsbLink()
                connected = false
                connecting = false
                displayRequest = null
                present(if (autoUsb) ConnectionPhase.WAITING else ConnectionPhase.PAUSED,
                    "USB accessory disconnected. Reconnect the data cable.")
            }
        }
    }
    private val retry = object : Runnable {
        override fun run() {
            if (resumed && surfaceReady && !connected && !connecting) {
                val networkRetry = SystemClock.elapsedRealtime() >= nextWifiAttempt
                val available = when (transport) {
                    Transport.USB -> autoUsb && networkRetry && !usbPermission.isPending &&
                        usbManager.accessoryList?.any { UsbAccessoryLink.matches(it) } == true
                    Transport.WIFI -> autoWifi && !searchingWifi && wifiPairing != null && networkRetry
                    Transport.ADB -> autoUsb && retryNeeded && networkRetry
                }
                if (available) connect()
            }
            handler.postDelayed(this, 1500)
        }
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        val themeChoice = AppTheme.fromPreference(prefs.getString("theme", null))
        if (themeChoice.resolve(resources.configuration.uiMode) == AppPalette.LIGHT)
            setTheme(R.style.AddiDisplayLight)
        super.onCreate(savedInstanceState)
        val legacy = intent.getStringExtra("profile")
        val resolution = intent.getStringExtra("resolution") ?: legacy?.takeWhile { !it.isDigit() } ?: prefs.getString("resolution", "native")
        val fps = intent.getIntExtra("fps", legacy?.filter { it.isDigit() }?.toIntOrNull() ?: prefs.getInt("fps", 60))
        profile = StreamProfile.create(this, resolution, fps).let { modes.resolve(it, it.divisor, it.target) }
        token = intent.getStringExtra("token") ?: prefs.getString("token", "").orEmpty()
        transport = when {
            intent.action == UsbManager.ACTION_USB_ACCESSORY_ATTACHED -> Transport.USB
            intent.hasExtra("token") -> Transport.ADB
            else -> Transport.entries.firstOrNull { it.preference == prefs.getString("transport", "usb") } ?: Transport.USB
        }
        wifiPairing = WifiCredentials.load(this)
        if (!temporaryAdbMode()) prefs.edit().putString("token", token)
            .putString("transport", transport.preference).apply()
        try {
            File(filesDir, "device.json").writeText(JSONObject().put("model", Build.MODEL).put("nativeWidth", profile.nativeWidth)
                .put("nativeHeight", profile.nativeHeight).put("resolution", profile.resolution).put("fps", profile.fps).toString())
        } catch (e: java.io.IOException) { android.util.Log.w("addiDisplay", "Device report unavailable", e) }

        WindowCompat.setDecorFitsSystemWindows(window, false)
        // The video uses the full panel. ReceiverScreen insets interactive controls separately.
        window.attributes = window.attributes.apply {
            layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES
        }
        surfaceView = createDisplaySurface()
        screen = ReceiverScreen(this, surfaceView, profile, transport)
        setContentView(screen.create())
        updateWifiSaved(wifiPairing?.host)
        present(ConnectionPhase.WAITING, waitingInstructions())
        if (Build.VERSION.SDK_INT >= 33) {
            onBackInvokedDispatcher.registerOnBackInvokedCallback(OnBackInvokedDispatcher.PRIORITY_DEFAULT, screen::back)
        }
        val filter = IntentFilter(permissionAction).apply { addAction(UsbManager.ACTION_USB_ACCESSORY_DETACHED) }
        ContextCompat.registerReceiver(this, usbReceiver, filter, ContextCompat.RECEIVER_NOT_EXPORTED)
        worker.execute {
            val compatible = runCatching { CapabilityProbe.hevcDecoders.isNotEmpty() }.getOrNull()
            runOnUiThread { if (!isDestroyed) screen.decoderCheck(compatible) }
        }
        if (intent.action == Intent.ACTION_VIEW && intent.data?.scheme == "addidisplay") acceptPairing(intent.data.toString())
        handler.post(retry)
    }

    // The rendered surface owns remote touch coordinates. Local controls are separate views.
    @SuppressLint("ClickableViewAccessibility")
    private fun createDisplaySurface() = SurfaceView(this).apply {
        tag = "videoSurface"
        holder.addCallback(this@MainActivity)
        setOnTouchListener { view, event ->
            connected && screen.forwardTouch && resumed && hasWindowFocus() && screen.showingVideoOnly &&
                client?.touch(event, view.width, view.height) == true
        }
        addOnLayoutChangeListener { _, left, top, right, bottom, oldLeft, oldTop, oldRight, oldBottom ->
            if (left != oldLeft || top != oldTop || right != oldRight || bottom != oldBottom) cancelRemoteTouch()
        }
    }

    private fun waitingInstructions() = when (transport) {
        Transport.USB -> "Select USB Accessory in addiDisplay on your PC, then connect a USB data cable."
        Transport.WIFI -> if (wifiPairing != null) "Select Wi-Fi in addiDisplay on your PC and join the same local network."
            else "Use the same local network as your PC. In addiDisplay for Windows, select Wi-Fi and show its pairing QR."
        Transport.ADB -> "Select ADB on your PC, enable USB debugging on Android, and approve the authorization prompt."
    }

    private fun present(next: ConnectionPhase = phase, message: String = detail) {
        phase = next
        detail = message
        val canConnect = when (transport) {
            Transport.USB -> true
            Transport.WIFI -> wifiPairing != null && (selectedWifiPc == null || selectedWifiPc?.id == wifiPairing?.id)
            Transport.ADB -> token.isNotEmpty()
        }
        val allowRetry = !connected && !connecting && !searchingWifi && canConnect &&
            phase in setOf(ConnectionPhase.RECONNECTING, ConnectionPhase.PAUSED, ConnectionPhase.FAILED)
        val allowPause = connecting || (retryNeeded && phase in setOf(ConnectionPhase.RECONNECTING, ConnectionPhase.FAILED) &&
            if (wifiMode) autoWifi else autoUsb)
        screen.render(phase, detail, allowRetry, allowPause, searchingWifi, technicalDetail, connecting)
        updateWakeLock()
    }

    internal fun updateWakeLock() {
        if (connected && screen.keepScreenAwake) window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        else window.clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
    }

    internal fun cancelRemoteTouch() { client?.cancelTouch() }

    internal fun requestTouch(mode: Int) = connected && client?.requestTouch(mode) == true

    internal fun applyDisplaySelection(divisor: Int, fps: Int, timingChanged: Boolean, quick: Boolean = false,
                                       controls: DisplayControls? = null) {
        if (connecting || (!timingChanged && controls == null && profile.divisor == divisor && profile.target == fps)) return
        if (!quick) {
            requestedPreset = 0
            presetToken = if (connected) activeToken else null
            offlineTiming = !connected && timingChanged
            val timing = screen.latencyOverride ?: controls?.timing?.takeUnless { timingChanged }
            requestedControls = (controls?.customRequest() ?: 0L) or (((timing?.ordinal ?: -1) + 1L) shl 34)
        }
        decoderRecovery.reset()
        val wasConnected = connected
        profile = modes.resolve(profile, divisor, fps)
        if (nativeUsb || wifiMode) {
            if (wasConnected) usbSelection.selectLocal(divisor, fps) else usbSelection.selectForNextHost(divisor, fps)
        }
        if (!wasConnected) prefs.edit().putString("resolution", profile.resolution).putInt("fps", profile.target).apply()
        logConnection("Android requested ${profile.id}")
        screen.updateProfile(profile, follow = true)
        if (wasConnected) {
            displayRequest = profile
            connect()
            screen.showApplying()
        } else {
            screen.displayFeedback("Display settings saved.")
        }
    }

    private fun temporaryAdbMode() = transport == Transport.ADB && intent.getBooleanExtra("temporaryMode", false)

    private fun updateNegotiatedProfile(chosen: StreamProfile) {
        val follow = screen.followsProfile()
        profile = chosen
        screen.updateProfile(chosen, follow)
        applyProfile()
    }

    private fun applyProfile() {
        val mode = display?.supportedModes
            ?.filter { maxOf(it.physicalWidth, it.physicalHeight) == profile.nativeWidth && minOf(it.physicalWidth, it.physicalHeight) == profile.nativeHeight }
            ?.minByOrNull {
                val hz = Math.round(it.refreshRate)
                if (hz % profile.fps == 0) hz else 1000 + kotlin.math.abs(hz - profile.fps)
            }
        if (mode != null) window.attributes = window.attributes.apply { preferredDisplayModeId = mode.modeId }
        // The surface bounds can adapt to the window without resizing the decoder’s buffer.
        if (surfaceReady) {
            surfaceView.holder.setFixedSize(profile.nativeWidth, profile.nativeHeight)
            surfaceView.holder.surface.setFrameRate(profile.fps.toFloat(), Surface.FRAME_RATE_COMPATIBILITY_FIXED_SOURCE, Surface.CHANGE_FRAME_RATE_ALWAYS)
        }
    }

    private fun logConnection(message: String) = try {
        synchronized(filesDir) {
            val log = File(filesDir, "connection-events.log")
            if (log.length() > 65536) log.writeText(log.readText().takeLast(32768))
            log.appendText("${System.currentTimeMillis()} $message\n")
        }
    } catch (e: java.io.IOException) { android.util.Log.w("addiDisplay", "Connection log unavailable", e) }

    private fun closeUsbLink() = synchronized(usbLinkLock) { usbLink?.close(); usbLink = null }

    private fun stopClient(): VideoClient? {
        generation.incrementAndGet()
        pendingWifi?.close()
        pendingWifi = null
        val old = client ?: previousClient
        client = null
        previousClient = old
        old?.stop()
        if (::screen.isInitialized) screen.sampleFps(null)
        return old
    }

    private fun connect(afterUsbStop: Boolean = false) {
        if (connecting || !surfaceReady || !resumed || !(if (wifiMode) autoWifi else autoUsb)) return
        val old = stopClient()
        connected = false
        val accessory = if (nativeUsb) usbManager.accessoryList?.firstOrNull { UsbAccessoryLink.matches(it) } else null
        if (nativeUsb && accessory == null) {
            usbPermission.cancel()
            if (displayRequest != null) {
                displayRequest = null
                present(ConnectionPhase.FAILED, "Reconnect the USB accessory, then try the display settings again.")
            } else present(ConnectionPhase.WAITING, waitingInstructions())
            return
        }
        if (accessory != null && !usbManager.hasPermission(accessory)) {
            if (!usbPermission.isPending) {
                val response = Intent(permissionAction).setPackage(packageName).setIdentifier(usbPermission.begin())
                logConnection("USB permission requested")
                usbManager.requestPermission(accessory, PendingIntent.getBroadcast(this, 0, response,
                    PendingIntent.FLAG_IMMUTABLE or PendingIntent.FLAG_ONE_SHOT))
            }
            present(ConnectionPhase.WAITING, "Unlock Android and allow addiDisplay to use the USB accessory.")
            return
        }
        if (wifiMode && selectedWifiPc?.let { it.id != wifiPairing?.id } == true) {
            autoWifi = false
            present(ConnectionPhase.WAITING, "Scan the pairing QR for ${selectedWifiPc?.name}.")
            return
        }
        val pairing = if (wifiMode) wifiPairing else null
        if ((wifiMode && pairing == null) || (transport == Transport.ADB && token.isEmpty())) {
            present(ConnectionPhase.WAITING, waitingInstructions())
            return
        }

        val reconnecting = retryNeeded
        connecting = true
        retryNeeded = false
        val request = generation.get()
        val selected = profile
        val latencyOverride = screen.latencyOverride
        val preset = requestedPreset
        val owner = presetToken
        val edits = requestedControls
        val useOfflineTiming = offlineTiming
        val rate = modes.panel.last()
        val surface = surfaceView.holder.surface
        val discoverRoute = pairing != null && WifiPairing.shouldDiscover(wifiFailures)
        val selectedPc = selectedWifiPc.takeIf { wifiFailures == 0 }
        val requestedToken = token
        present(when {
            displayRequest != null -> ConnectionPhase.APPLYING
            reconnecting -> ConnectionPhase.RECONNECTING
            else -> ConnectionPhase.CONNECTING
        }, if (discoverRoute) "Looking for your paired PC on this network."
           else if (afterUsbStop) "Waiting for the PC to start the next USB display session."
           else "${transport.label} · ${selected.width} × ${selected.height} · ${selected.fps} FPS target")

        worker.execute {
            try {
                old?.awaitStop()
                if (generation.get() != request) return@execute
                check(surface.isValid) { "Display surface changed. Try reconnecting." }
                var chosen = selected
                var sessionToken = requestedToken
                var link: StreamConnection? = null
                if (pairing != null) {
                    val route = if (discoverRoute) {
                        try { WifiDiscovery.find(pairing.id).firstOrNull() }
                        catch (_: Exception) { null } // Some networks block broadcasts.
                    } else selectedPc
                    val endpoint = route?.let { pairing.retryEndpoint(it.id, it.host, it.port) } ?: pairing
                    if (generation.get() != request) return@execute
                    val session = WifiConnection.open(this, endpoint, Build.MODEL) { pending ->
                        pendingWifi = pending
                        if (generation.get() != request) pending?.close()
                    }
                    // UDP replies are hints. Only remember a route after pinned TLS
                    // and the authenticated session prelude have both succeeded.
                    onRequest(request) {
                        selectedWifiPc = null
                        if (endpoint !== pairing) {
                            wifiPairing = endpoint
                            try { WifiCredentials.save(this, endpoint) }
                            catch (error: Exception) { logConnection("Saving updated PC address: ${error.message}") }
                            logConnection("Verified a new Wi-Fi route for the paired PC")
                        }
                        updateWifiSaved(endpoint.host)
                    }
                    val target = usbSelection.negotiate(session.token, session.divisor, session.fps)
                    chosen = modes.resolve(selected, target[0], target[1])
                    sessionToken = session.token
                    link = session.connection
                }
                if (accessory != null) {
                    val descriptor = synchronized(usbLinkLock) {
                        if (generation.get() != request) return@execute
                        usbLink?.takeIf { it.isOpen } ?: UsbAccessoryLink(usbManager, accessory).also {
                            usbLink = it
                            logConnection("USB permission available, accessory opened")
                        }
                    }
                    val session = descriptor.begin(selected, usbSelection)
                    chosen = modes.resolve(selected, session.profile.divisor, session.profile.fps)
                    sessionToken = session.token
                    link = session.connection
                }
                if (generation.get() != request) { link?.close(); return@execute }
                logConnection("Connecting ${chosen.id} via ${link?.name ?: "adb"}")
                val quick = if (sessionToken == owner) preset else 0
                val connection = VideoClient(surface, chosen, sessionToken, filesDir,
                    { message, active -> onRequest(request) { sessionStatus(message, active) } },
                    { sample -> onRequest(request) {
                        screen.sampleFps(sample)
                        if (sample.timing.firstNs > 0 && decoderRecovery.confirmRender()) {
                            if (accessory != null) logConnection("USB first render confirmed")
                            wifiFailures = 0
                            if (sample.temporary || temporaryAdbMode()) return@onRequest
                            prefs.edit().putString(workingModeKey, chosen.id)
                                .putString("resolution", chosen.resolution).putInt("fps", chosen.target).apply()
                        }
                    } }, if (quick == 0) latencyOverride else null, link, appContext = applicationContext,
                    quickPreset = quick, supportedRate = rate, rateMask = modes.mask,
                    displayRequest = if (sessionToken == owner || useOfflineTiming) edits else 0L,
                    onDisplay = { controls -> onRequest(request) { screen.syncDisplay(controls) } },
                    onUsbStop = { onRequest(request) {
                        // A Windows mode change sends STOP and immediately opens a new host.
                        // Only skip failure backoff after this session actually rendered.
                        if (nativeUsb && autoUsb && connected && decoderRecovery.hasConfirmedRender()) {
                            logConnection("USB host stopped after render, waiting for the next session")
                            connect(afterUsbStop = true)
                        } else sessionStatus("PC stopped the display.", false)
                    } },
                    onControls = { mode, shared, presets, revision ->
                        onRequest(request) {
                            if (revision != 0L) client?.confirmTouch(revision)
                            screen.enableControls(mode, shared, presets)
                        }
                    },
                    onDecoderPreparing = { onRequest(request) {
                        if (displayRequest == null) present(ConnectionPhase.INITIALIZING, "Starting the hardware HEVC decoder.")
                    } }, onModeFailure = { reason, retry -> onRequest(request) { modeFailure(reason, retry) } })
                runOnUiThread {
                    if (!isDestroyed && generation.get() == request) {
                        activeToken = sessionToken
                        if (useOfflineTiming) presetToken = sessionToken
                        offlineTiming = false
                        if (presetToken != sessionToken) presetToken = null
                        updateNegotiatedProfile(chosen)
                        decoderRecovery.beginSession()
                        client = connection
                        connection.start()
                    } else connection.stop()
                }
            } catch (error: Exception) {
                logConnection("Reconnect: ${error.message}")
                onRequest(request) { sessionStatus(error.message ?: "Connection attempt could not finish.", false) }
            }
        }
    }

    private fun onRequest(request: Int, action: () -> Unit) {
        runOnUiThread { if (!isDestroyed && generation.get() == request) action() }
    }

    private fun modeFailure(reason: String, canRecover: Boolean) {
        logConnection(reason)
        technicalDetail = reason
        connecting = false
        connected = false
        displayRequest = null
        retryNeeded = false
        val previous = prefs.getString(workingModeKey, null)
        val fallback = StreamProfile.presets(this).firstOrNull { it.id == previous }
        presetToken = null
        if (fallback != null && decoderRecovery.tryRestore(canRecover, profile.id, fallback.id)) {
            logConnection("Restoring ${fallback.id} after decoder failure in ${profile.id}")
            if (nativeUsb || wifiMode) usbSelection.selectForNextHost(fallback.divisor, fallback.fps)
            profile = fallback
            screen.updateProfile(fallback, follow = true)
            applyProfile()
            Toast.makeText(this, "Decoder could not start. Restoring ${fallback.label}.", Toast.LENGTH_LONG).show()
            connect()
            return
        }
        if (wifiMode) autoWifi = false else autoUsb = false
        present(ConnectionPhase.FAILED, if (canRecover) "Decoder could not start. Choose a lower mode and retry."
            else "This device needs a hardware HEVC decoder.")
    }

    private fun sessionStatus(message: String, active: Boolean) {
        logConnection(message)
        connecting = false
        connected = active
        retryNeeded = !active
        val requestedDisplay = displayRequest
        displayRequest = null
        if (active) {
            technicalDetail = null
            present(ConnectionPhase.CONNECTED, "${transport.label} · ${profile.width} × ${profile.height} · ${profile.fps} FPS target")
            if (requestedDisplay != null) {
                val result = if (requestedDisplay.id == profile.id) "Display settings applied."
                    else "The PC selected ${profile.label}."
                Toast.makeText(this, result, Toast.LENGTH_SHORT).show()
            }
            return
        }

        screen.sampleFps(null)
        technicalDetail = message
        val pairAgain = wifiMode && (message.contains("Pairing was reset") || message.contains("PC identity changed"))
        if (pairAgain) autoWifi = false
        if (!pairAgain) scheduleNetworkRetry()
        if (wifiFailures >= 4) {
            autoUsb = false
            autoWifi = false
            closeUsbLink()
            present(ConnectionPhase.FAILED, "Reconnect attempts stopped. Check the PC and cable or network, then select Retry.")
            return
        }
        val reason = when {
            requestedDisplay != null -> "Could not apply display settings. Check the connection or select a lower target."
            pairAgain -> "Pairing changed on the PC. Scan its new QR code."
            message.contains("Decoder could not start") -> "The decoder could not start this display mode. Try a lower resolution or frame rate."
            message.contains("No hardware HEVC") -> "Android did not report a hardware HEVC decoder."
            wifiMode -> "Check that both devices use the same network and Wi-Fi is selected on the PC."
            nativeUsb -> "Check the USB data cable and select USB Accessory on the PC."
            else -> "Check USB debugging and select ADB on the PC."
        }
        val next = if (requestedDisplay == null && !pairAgain && wifiFailures < 4)
            ConnectionPhase.RECONNECTING else ConnectionPhase.FAILED
        present(next, reason)
    }

    private fun scheduleNetworkRetry() {
        wifiFailures = (wifiFailures + 1).coerceAtMost(1000000)
        val delay = longArrayOf(1000, 2000, 4000, 8000)[(wifiFailures - 1).coerceIn(0, 3)]
        nextWifiAttempt = SystemClock.elapsedRealtime() + delay
    }

    private fun rememberTransport(newTransport: Transport) {
        if (transport != newTransport) {
            searchRevision++
            searchingWifi = false
        }
        transport = newTransport
        screen.setTransport(transport)
        prefs.edit().putString("transport", transport.preference).apply()
    }

    internal fun selectTransport(newTransport: Transport) {
        if (newTransport != Transport.USB) usbPermission.cancel()
        decoderRecovery.reset()
        stopClient()
        closeUsbLink()
        connected = false
        connecting = false
        displayRequest = null
        retryNeeded = false
        autoUsb = true
        autoWifi = true
        wifiFailures = 0
        nextWifiAttempt = 0
        technicalDetail = null
        rememberTransport(newTransport)
        present(ConnectionPhase.WAITING, waitingInstructions())
        connect()
    }

    internal fun resumeConnection() {
        decoderRecovery.reset()
        autoUsb = true
        autoWifi = true
        retryNeeded = false
        wifiFailures = 0
        nextWifiAttempt = 0
        connect()
    }

    internal fun pauseConnection() {
        usbPermission.cancel()
        autoUsb = false
        autoWifi = false
        stopClient()
        closeUsbLink()
        connected = false
        connecting = false
        displayRequest = null
        retryNeeded = false
        technicalDetail = null
        present(ConnectionPhase.PAUSED, "Select Resume connection when you’re ready.")
    }

    internal fun connectToWifiAddress() {
        val paired = wifiPairing
        if (paired == null || selectedWifiPc?.let { it.id != paired.id } == true) {
            present(ConnectionPhase.WAITING, "Pair this PC before connecting to its address.")
            return
        }
        try {
            val updated = paired.withHost(screen.wifiAddress.text.toString().trim())
            WifiCredentials.save(this, updated)
            selectedWifiPc = null
            wifiPairing = updated
            updateWifiSaved()
            stopClient()
            connected = false
            connecting = false
            resumeConnection()
        } catch (_: Exception) {
            present(ConnectionPhase.FAILED, "Enter a valid PC address, or scan its pairing QR again.")
        }
    }

    internal fun scanWifiPairing() {
        try {
            IntentIntegrator(this).setDesiredBarcodeFormats(IntentIntegrator.QR_CODE)
                .setPrompt("Scan the addiDisplay pairing QR on your PC").setBeepEnabled(false).setOrientationLocked(false).initiateScan()
        } catch (_: ActivityNotFoundException) {
            present(ConnectionPhase.FAILED, "The QR scanner could not open. Paste the pairing code from Wi-Fi options.")
        }
    }

    internal fun forgetWifi() {
        autoWifi = false
        stopClient()
        wifiPairing = null
        selectedWifiPc = null
        WifiCredentials.forget(this)
        connected = false
        connecting = false
        retryNeeded = false
        technicalDetail = null
        updateWifiSaved("")
        present(ConnectionPhase.WAITING, "PC forgotten. Scan a pairing QR to connect again.")
    }

    private fun updateWifiSaved(address: String? = null) {
        val pairing = wifiPairing
        val pc = selectedWifiPc
        val summary = when {
            pc != null && pc.id != pairing?.id -> "${pc.name} · Pairing needed"
            pc != null -> "Paired PC · ${pc.name}"
            pairing != null -> "Paired PC · ${pairing.host}"
            else -> "No paired PC yet"
        }
        screen.wifiState(address, summary, pairing != null)
    }

    internal fun selectWifiPc(pc: WifiDiscovery.Pc) {
        stopClient()
        closeUsbLink()
        connecting = false
        connected = false
        autoWifi = false
        selectedWifiPc = pc
        rememberTransport(Transport.WIFI)
        try {
            val paired = wifiPairing?.forDiscoveredPc(pc.id, pc.host, pc.port)
            if (paired == null) {
                updateWifiSaved(pc.host)
                present(ConnectionPhase.WAITING, "Pair once with ${pc.name} to connect automatically.")
                screen.showPairChoices(pc.name)
                return
            }
            updateWifiSaved(pc.host)
            logConnection("Selected nearby PC ${pc.name} at ${pc.host}:${pc.port}")
            resumeConnection()
        } catch (_: Exception) {
            updateWifiSaved()
            present(ConnectionPhase.FAILED, "Could not save the selected PC. Try selecting it again.")
        }
    }

    internal fun acceptPairing(code: String) {
        try {
            val scanned = WifiPairing.parse(code)
            val selected = selectedWifiPc
            WifiCredentials.save(this, scanned)
            stopClient()
            closeUsbLink()
            if (selected?.id != scanned.id) selectedWifiPc = null
            wifiPairing = scanned
            connected = false
            connecting = false
            rememberTransport(Transport.WIFI)
            updateWifiSaved(scanned.host)
            present(ConnectionPhase.WAITING, "PC paired. Connecting over encrypted Wi-Fi.")
            resumeConnection()
        } catch (_: Exception) {
            present(ConnectionPhase.FAILED, "Could not save pairing. Scan the QR on your PC or paste the complete pairing code.")
        }
    }

    internal fun findWifiPcs() {
        if (searchingWifi || connecting) return
        searchingWifi = true
        present(ConnectionPhase.DISCOVERING, "Keep addiDisplay open on your PC with Wi-Fi selected.")
        val search = ++searchRevision
        worker.execute {
            val found = runCatching { WifiDiscovery.find() }
            runOnUiThread {
                if (isDestroyed || searchRevision != search) return@runOnUiThread
                searchingWifi = false
                if (!resumed || !wifiMode) return@runOnUiThread
                val pcs = found.getOrNull().orEmpty()
                if (pcs.isEmpty()) {
                    technicalDetail = found.exceptionOrNull()?.message
                    present(ConnectionPhase.FAILED, "No PC found. Check the local network, search again, or scan the pairing QR.")
                } else {
                    present(ConnectionPhase.WAITING, "Choose a PC to connect.")
                    screen.showPcs(pcs, wifiPairing?.id)
                }
            }
        }
    }

    internal fun cancelWifiSearch() {
        searchRevision++
        searchingWifi = false
        present(ConnectionPhase.WAITING, waitingInstructions())
    }

    internal fun openAboutLink(address: String) {
        try { startActivity(Intent(Intent.ACTION_VIEW, Uri.parse(address))) }
        catch (_: ActivityNotFoundException) {
            Toast.makeText(this, getString(R.string.no_browser, address), Toast.LENGTH_LONG).show()
        }
    }

    @Deprecated("Used for system Back on Android 12")
    override fun onBackPressed() { screen.back() }

    @Deprecated("Legacy scanner callback")
    override fun onActivityResult(requestCode: Int, resultCode: Int, data: Intent?) {
        val scan = IntentIntegrator.parseActivityResult(requestCode, resultCode, data)
        if (scan != null) { scan.contents?.let(::acceptPairing); return }
        super.onActivityResult(requestCode, resultCode, data)
    }

    override fun onNewIntent(intent: Intent) {
        super.onNewIntent(intent)
        setIntent(intent)
        if (intent.action == UsbManager.ACTION_USB_ACCESSORY_ATTACHED && autoUsb) selectTransport(Transport.USB)
        if (intent.action == Intent.ACTION_VIEW && intent.data?.scheme == "addidisplay") acceptPairing(intent.data.toString())
    }

    override fun onResume() { super.onResume(); resumed = true; if (surfaceReady) connect() }

    override fun onPause() {
        resumed = false
        screen.restoreTemporaryControls()
        searchRevision++
        if (searchingWifi) phase = ConnectionPhase.WAITING
        searchingWifi = false
        stopClient()
        if (connecting) closeUsbLink()
        connecting = false
        connected = false
        displayRequest = null
        updateWakeLock()
        super.onPause()
    }

    override fun onConfigurationChanged(configuration: Configuration) {
        super.onConfigurationChanged(configuration)
        cancelRemoteTouch()
        screen.configurationChanged()
    }

    override fun onWindowFocusChanged(hasFocus: Boolean) {
        super.onWindowFocusChanged(hasFocus)
        if (hasFocus && ::screen.isInitialized) screen.updateBars() else cancelRemoteTouch()
    }

    override fun surfaceCreated(holder: SurfaceHolder) { surfaceReady = true; applyProfile(); connect() }

    override fun surfaceChanged(holder: SurfaceHolder, format: Int, width: Int, height: Int) {}

    override fun surfaceDestroyed(holder: SurfaceHolder) {
        surfaceReady = false
        screen.restoreTemporaryControls()
        stopClient()
        connecting = false
        connected = false
        updateWakeLock()
    }

    override fun onDestroy() {
        handler.removeCallbacks(retry)
        unregisterReceiver(usbReceiver)
        stopClient()
        closeUsbLink()
        worker.shutdown()
        super.onDestroy()
    }
}
