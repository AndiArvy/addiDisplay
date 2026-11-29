package dev.addidisplay

import android.content.Context
import android.hardware.display.DisplayManager
import android.media.MediaCodec
import android.media.MediaCodecInfo
import android.media.MediaCodecList
import android.media.MediaFormat
import android.os.Build
import android.view.Surface
import org.json.JSONArray
import org.json.JSONObject

object CapabilityProbe {
    internal val hevcDecoders:List<MediaCodecInfo> by lazy {
        MediaCodecList(MediaCodecList.ALL_CODECS).codecInfos.mapNotNull { info ->
            if(info.isEncoder||info.isAlias||!info.isHardwareAccelerated||"video/hevc" !in info.supportedTypes) return@mapNotNull null
            val caps=runCatching {info.getCapabilitiesForType("video/hevc")}.getOrNull()?:return@mapNotNull null
            if(caps.isFeatureRequired(MediaCodecInfo.CodecCapabilities.FEATURE_SecurePlayback)||
                caps.isFeatureRequired(MediaCodecInfo.CodecCapabilities.FEATURE_TunneledPlayback)) return@mapNotNull null
            info to caps.isFeatureSupported(MediaCodecInfo.CodecCapabilities.FEATURE_LowLatency)
        }.sortedByDescending {it.second}.map {it.first}
    }

    fun collect(context: Context, surface: Surface, profile: StreamProfile): JSONObject {
        val (WIDTH,HEIGHT)=StreamProfile.nativeSize(context)
        val display = context.getSystemService(DisplayManager::class.java).getDisplay(0)
        val report = JSONObject().put("schema", 1)
            .put("manufacturer", Build.MANUFACTURER).put("model", Build.MODEL)
            .put("androidApi", Build.VERSION.SDK_INT).put("soc", Build.SOC_MODEL)
            .put("profile", profile.id).put("targetWidth", profile.width).put("targetHeight", profile.height).put("targetRefreshHz", profile.fps)
            .put("note", "Capabilities and configure/start checks only; no measured video throughput yet.")
        val modes = JSONArray()
        display.supportedModes.forEach { mode ->
            modes.put(JSONObject().put("id", mode.modeId).put("width", mode.physicalWidth)
                .put("height", mode.physicalHeight).put("refreshHz", mode.refreshRate))
        }
        report.put("displayModes", modes).put("activeModeId", display.mode.modeId)
        val codecs = JSONArray()
        for (info in MediaCodecList(MediaCodecList.ALL_CODECS).codecInfos) {
            if (info.isEncoder || info.isAlias) continue
            for (mime in info.supportedTypes.filter { it in listOf("video/avc", "video/hevc", "video/av01") }) {
                val item = JSONObject().put("name", info.name).put("mime", mime)
                    .put("hardwareAccelerated", info.isHardwareAccelerated)
                    .put("softwareOnly", info.isSoftwareOnly)
                try {
                    val caps = info.getCapabilitiesForType(mime)
                    val video = caps.videoCapabilities
                    val secure = caps.isFeatureRequired(MediaCodecInfo.CodecCapabilities.FEATURE_SecurePlayback)
                    val tunneled = caps.isFeatureRequired(MediaCodecInfo.CodecCapabilities.FEATURE_TunneledPlayback)
                    val lowLatency = caps.isFeatureSupported(MediaCodecInfo.CodecCapabilities.FEATURE_LowLatency)
                    item.put("secureRequired", secure).put("tunneledRequired", tunneled)
                        .put("lowLatency", lowLatency)
                        .put("widthAlignment", video.widthAlignment).put("heightAlignment", video.heightAlignment)
                    val rates = JSONArray()
                    for (rate in listOf(60, 90, 120, 144)) {
                        rates.put(JSONObject().put("fps", rate)
                            .put("sizeAndRateSupported", video.areSizeAndRateSupported(WIDTH, HEIGHT, rate.toDouble())))
                    }
                    val profileSupport = JSONArray()
                    for (preset in StreamProfile.presets(context)) profileSupport.put(JSONObject()
                        .put("id", preset.id).put("width", preset.width).put("height", preset.height).put("fps", preset.fps)
                        .put("supported", video.areSizeAndRateSupported(preset.width, preset.height, preset.fps.toDouble())))
                    item.put("profiles", profileSupport)
                    item.put("nativeResolutionRates", rates)
                    try { item.put("nativeResolutionRateRange", video.getSupportedFrameRatesFor(WIDTH, HEIGHT).toString()) }
                    catch (e: Exception) { item.put("nativeResolutionRateRangeError", e.toString()) }
                    item.put("performancePoints", video.supportedPerformancePoints?.toString() ?: JSONObject.NULL)
                    val profiles = JSONArray()
                    caps.profileLevels.forEach { profiles.put(JSONObject().put("profile", it.profile).put("level", it.level)) }
                    item.put("profileLevels", profiles)
                    if (info.isHardwareAccelerated && !secure && !tunneled) {
                        var codec: MediaCodec? = null
                        try {
                            codec = MediaCodec.createByCodecName(info.name)
                            val format = MediaFormat.createVideoFormat(mime, profile.width, profile.height)
                            format.setInteger(MediaFormat.KEY_FRAME_RATE, profile.fps)
                            if (lowLatency) format.setInteger(MediaFormat.KEY_LOW_LATENCY, 1)
                            codec.configure(format, surface, null, 0)
                            codec.start()
                            item.put("configureStartSelectedProfile", "passed; no bitstream decoded")
                        } catch (e: Exception) {
                            item.put("configureStartSelectedProfile", "failed: $e")
                        } finally { codec?.release() }
                    }
                } catch (e: Exception) { item.put("error", e.toString()) }
                codecs.put(item)
            }
        }
        return report.put("decoders", codecs)
    }
}
