// SPDX-FileCopyrightText: 2026 AndiArvy
// SPDX-License-Identifier: GPL-3.0-only
// See LICENSE and NOTICE for the license and attribution terms.

#include "encoder.hpp"
#include "hevc.hpp"

#include <chrono>
#include <filesystem>
#include <utility>
#include <x265.h>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/hwcontext.h>
#include <libavutil/opt.h>
}

namespace addi::linux_host {
namespace {

constexpr std::array choices{
    EncoderChoice::automatic, EncoderChoice::nvencFast, EncoderChoice::nvencQuality,
    EncoderChoice::vaapi, EncoderChoice::x265
};
constexpr std::array<std::string_view, choices.size()> keys{"auto", "nvenc-p1", "nvenc-p3", "vaapi", "x265"};
constexpr std::array<std::string_view, choices.size()> labels{
    "Auto", "NVIDIA NVENC (P1)", "NVIDIA NVENC (P3)", "VA-API", "Software (x265)"
};

bool nvidia(EncoderChoice choice) {
    return choice == EncoderChoice::nvencFast || choice == EncoderChoice::nvencQuality;
}

void check(int result, std::string_view message) {
    if (result >= 0) return;
    std::array<char, AV_ERROR_MAX_STRING_SIZE> error{};
    av_strerror(result, error.data(), error.size());
    throw std::runtime_error(std::string(message) + ": " + error.data());
}

std::vector<std::uint8_t> annexB(x265_nal* nals, uint32_t count) {
    std::vector<std::uint8_t> result;
    for (uint32_t i = 0; i < count; ++i)
        result.insert(result.end(), nals[i].payload, nals[i].payload + nals[i].sizeBytes);
    return result;
}

struct CodecFree {
    void operator()(AVCodecContext* ptr) const { avcodec_free_context(&ptr); }
};
struct FrameFree {
    void operator()(AVFrame* ptr) const { av_frame_free(&ptr); }
};
struct PacketFree {
    void operator()(AVPacket* ptr) const { av_packet_free(&ptr); }
};
struct BufferFree {
    void operator()(AVBufferRef* ptr) const { av_buffer_unref(&ptr); }
};

using Codec = std::unique_ptr<AVCodecContext, CodecFree>;
using Frame = std::unique_ptr<AVFrame, FrameFree>;
using Packet = std::unique_ptr<AVPacket, PacketFree>;
using Buffer = std::unique_ptr<AVBufferRef, BufferFree>;

std::vector<std::string> renderNodes() {
    std::vector<std::string> nodes;
    std::error_code error;
    for (const auto& entry : std::filesystem::directory_iterator("/dev/dri", error)) {
        if (entry.path().filename().string().starts_with("renderD"))
            nodes.push_back(entry.path().string());
    }
    std::ranges::sort(nodes);
    return nodes;
}

}

std::string_view encoderKey(EncoderChoice choice) {
    return keys.at(static_cast<std::size_t>(choice));
}

std::string_view encoderLabel(EncoderChoice choice) {
    return labels.at(static_cast<std::size_t>(choice));
}

EncoderChoice encoderChoice(std::string_view key) {
    auto found = std::ranges::find(keys, key);
    return found == keys.end() ? EncoderChoice::automatic : choices[found - keys.begin()];
}

struct HevcEncoder::Backend {
    EncoderChoice choice;
    std::unique_ptr<x265_param, decltype(&x265_param_free)> params{nullptr, x265_param_free};
    std::unique_ptr<x265_encoder, decltype(&x265_encoder_close)> x265{nullptr, x265_encoder_close};
    Codec codec;
    Frame surface;
    Packet packet;
    std::vector<std::uint8_t> configuration;
    bool first = true;
    RequestedMode mode;

    Backend(const RequestedMode& mode, unsigned bitrate, EncoderChoice selected) : choice(selected), mode(mode) {
        if (choice == EncoderChoice::x265) {
            openSoftware(mode, bitrate);
        } else if (nvidia(choice)) {
            openHardware(mode, bitrate, nullptr);
        } else {
            std::string lastError = "No DRM render nodes found";
            for (const auto& node : renderNodes()) {
                try {
                    openHardware(mode, bitrate, node.c_str());
                    return;
                } catch (const std::exception& error) {
                    lastError = node + ": " + error.what();
                }
            }
            throw std::runtime_error(lastError);
        }
    }

    void openSoftware(const RequestedMode& mode, unsigned bitrate) {
        params.reset(x265_param_alloc());
        if (!params || x265_param_default_preset(params.get(), "ultrafast", "zerolatency") < 0)
            throw std::runtime_error("Initialize HEVC settings");
        auto& p = *params;
        p.sourceWidth = mode.width;
        p.sourceHeight = mode.height;
        p.fpsNum = mode.fps;
        p.fpsDenom = 1;
        p.internalCsp = X265_CSP_I420;
        p.bAnnexB = 1;
        p.bRepeatHeaders = 1;
        p.keyframeMax = -1;
        p.logLevel = X265_LOG_ERROR;
        p.vui.bEnableVideoSignalTypePresentFlag = 1;
        p.vui.bEnableColorDescriptionPresentFlag = 1;
        p.vui.colorPrimaries = 1;
        p.vui.transferCharacteristics = 1;
        p.vui.matrixCoeffs = 1;
        p.numaPools = "4";
        p.frameNumThreads = 1;
        p.rc.rateControlMode = X265_RC_ABR;
        p.rc.bitrate = bitrate / 1000;
        p.rc.vbvMaxBitrate = p.rc.bitrate;
        p.rc.vbvBufferSize = p.rc.bitrate / mode.fps * 4;
        x265.reset(x265_encoder_open(params.get()));
        if (!x265) throw std::runtime_error("Start x265 encoder. Try a smaller resolution.");
        x265_nal* nals = nullptr;
        uint32_t count = 0;
        if (x265_encoder_headers(x265.get(), &nals, &count) <= 0)
            throw std::runtime_error("Read x265 configuration");
        setConfiguration(annexB(nals, count));
    }

    void openHardware(const RequestedMode& mode, unsigned bitrate, const char* node) {
        const bool nvenc = nvidia(choice);
        auto* encoder = avcodec_find_encoder_by_name(nvenc ? "hevc_nvenc" : "hevc_vaapi");
        if (!encoder) throw std::runtime_error("FFmpeg does not provide this HEVC encoder");
        Codec context(avcodec_alloc_context3(encoder));
        if (!context) throw std::runtime_error("Allocate hardware encoder");
        auto& c = *context;
        c.width = mode.width;
        c.height = mode.height;
        c.framerate = {static_cast<int>(mode.fps), 1};
        c.time_base = {1, 1000000};
        c.pix_fmt = nvenc ? AV_PIX_FMT_CUDA : AV_PIX_FMT_VAAPI;
        c.bit_rate = c.rc_max_rate = bitrate;
        c.rc_buffer_size = bitrate / mode.fps;
        c.max_b_frames = 0;
        c.gop_size = nvenc ? -1 : 32767;
        c.flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
        c.color_range = AVCOL_RANGE_MPEG;
        c.colorspace = AVCOL_SPC_BT709;
        c.color_primaries = AVCOL_PRI_BT709;
        c.color_trc = AVCOL_TRC_BT709;

        AVBufferRef* deviceRef = nullptr;
        check(av_hwdevice_ctx_create(&deviceRef, nvenc ? AV_HWDEVICE_TYPE_CUDA : AV_HWDEVICE_TYPE_VAAPI,
                                     node, nullptr, 0), nvenc ? "Open NVIDIA CUDA" : "Open VA-API device");
        Buffer device(deviceRef);
        c.hw_frames_ctx = av_hwframe_ctx_alloc(device.get());
        if (!c.hw_frames_ctx) throw std::runtime_error("Allocate hardware frame pool");
        auto& pool = *reinterpret_cast<AVHWFramesContext*>(c.hw_frames_ctx->data);
        pool.format = c.pix_fmt;
        pool.sw_format = nvenc ? AV_PIX_FMT_BGR0 : AV_PIX_FMT_NV12;
        pool.width = c.width;
        pool.height = c.height;
        pool.initial_pool_size = 8;
        check(av_hwframe_ctx_init(c.hw_frames_ctx), "Initialize hardware frame pool");

        if (nvenc) {
            check(av_opt_set(c.priv_data, "preset", choice == EncoderChoice::nvencFast ? "p1" : "p3", 0), "Set NVENC preset");
            check(av_opt_set(c.priv_data, "tune", "ull", 0), "Set NVENC tuning");
            check(av_opt_set(c.priv_data, "rc", "cbr", 0), "Set NVENC bitrate mode");
            check(av_opt_set_int(c.priv_data, "delay", 0, 0), "Set NVENC output delay");
            check(av_opt_set_int(c.priv_data, "zerolatency", 1, 0), "Enable NVENC zero latency");
        } else {
            check(av_opt_set(c.priv_data, "rc_mode", "CBR", 0), "Set VA-API bitrate mode");
            if (av_opt_find(c.priv_data, "async_depth", nullptr, 0, 0))
                check(av_opt_set_int(c.priv_data, "async_depth", 1, 0), "Set VA-API output delay");
        }
        check(avcodec_open2(context.get(), encoder, nullptr), "Start hardware HEVC encoder");
        if (!c.extradata || c.extradata_size <= 0)
            throw std::runtime_error("No hardware HEVC configuration");
        setConfiguration({c.extradata, static_cast<std::size_t>(c.extradata_size)});
        surface.reset(av_frame_alloc());
        packet.reset(av_packet_alloc());
        if (!surface || !packet) throw std::runtime_error("Allocate hardware encode buffers");
        codec = std::move(context);
    }

    void setConfiguration(std::span<const std::uint8_t> data) {
        configuration = readHevcAnnexB(data).configuration();
        if (configuration.empty()) throw std::runtime_error("Missing Annex B HEVC parameter sets");
    }

    std::vector<std::uint8_t> encode(AVFrame* frame, bool fresh, std::uint64_t pts) {
        if (x265) {
            x265_picture picture{};
            x265_picture_init(params.get(), &picture);
            picture.pts = pts;
            for (int plane = 0; plane < 3; ++plane) {
                picture.planes[plane] = frame->data[plane];
                picture.stride[plane] = frame->linesize[plane];
            }
            x265_nal* nals = nullptr;
            uint32_t count = 0;
            if (x265_encoder_encode(x265.get(), &nals, &count, &picture, nullptr) != 1)
                throw std::runtime_error("Low-latency x265 encoder did not return a frame");
            return annexB(nals, count);
        }

        // A repeat presentation slot can reuse the same GPU image without
        // another CPU-to-GPU upload. Its encoded picture has a fresh PTS.
        if (fresh || !surface->buf[0]) {
            av_frame_unref(surface.get());
            check(av_hwframe_get_buffer(codec->hw_frames_ctx, surface.get(), 0), "Get hardware image buffer");
            check(av_hwframe_transfer_data(surface.get(), frame, 0), "Upload desktop frame");
        }
        surface->pts = pts;
        check(avcodec_send_frame(codec.get(), surface.get()), "Submit hardware HEVC frame");
        av_packet_unref(packet.get());
        check(avcodec_receive_packet(codec.get(), packet.get()), "Receive low-latency HEVC frame");
        if (packet->size <= 0 || packet->pts != static_cast<int64_t>(pts))
            throw std::runtime_error("Hardware HEVC returned an empty or delayed frame");
        std::span data(packet->data, static_cast<std::size_t>(packet->size));
        if (std::exchange(first, false)) {
            auto info = readHevcAnnexB(data);
            if (!info.randomAccess) throw std::runtime_error("Hardware HEVC stream did not start with an IDR");
            if (info.configuration().empty()) {
                auto accessUnit = configuration;
                accessUnit.insert(accessUnit.end(), data.begin(), data.end());
                return accessUnit;
            }
        }
        return {data.begin(), data.end()};
    }
};

HevcEncoder::HevcEncoder(const RequestedMode& mode, unsigned targetMbps, EncoderChoice choice) {
    const auto bitrate = targetMbps * 1000000u;
    auto open = [&](EncoderChoice candidate) {
        try {
            backend_ = std::make_unique<Backend>(mode, bitrate, candidate);
            return true;
        } catch (const std::exception& error) {
            std::string message = std::string(encoderLabel(candidate)) + ": " + error.what();
            if (choice != EncoderChoice::automatic || candidate == EncoderChoice::x265)
                throw std::runtime_error(message);
            if (!fallback_.empty()) fallback_ += "\n";
            fallback_ += message;
            return false;
        }
    };

    if (choice != EncoderChoice::automatic) {
        open(choice);
    } else if (!open(mode.fps >= 90 ? EncoderChoice::nvencFast : EncoderChoice::nvencQuality) &&
               !open(EncoderChoice::vaapi)) {
        open(EncoderChoice::x265);
    }
}

HevcEncoder::~HevcEncoder() = default;
AVPixelFormat HevcEncoder::format() const {
    if (backend_->x265) return AV_PIX_FMT_YUV420P;
    return nvidia(backend_->choice) ? AV_PIX_FMT_BGR0 : AV_PIX_FMT_NV12;
}
EncoderChoice HevcEncoder::choice() const { return backend_->choice; }
const std::string& HevcEncoder::fallback() const { return fallback_; }
const std::vector<std::uint8_t>& HevcEncoder::configuration() const { return backend_->configuration; }

bool HevcEncoder::changeBitrate(unsigned targetMbps) {
    if (targetMbps < 3 || targetMbps > 120) return false;
    auto& b = *backend_;
    if (b.x265) {
        auto& rc = b.params->rc;
        const auto previous = rc;
        rc.bitrate = rc.vbvMaxBitrate = targetMbps * 1000;
        rc.vbvBufferSize = rc.bitrate / b.mode.fps * 4;
        if (x265_encoder_reconfig(b.x265.get(), b.params.get()) == 0) return true;
        rc = previous;
        return false;
    }
    // FFmpeg backends do not consistently implement live CBR changes. Only
    // switch at an IDR with identical decoder configuration, keeping the old
    // encoder alive if the driver refuses a second context.
    try {
        auto replacement = std::make_unique<Backend>(b.mode, targetMbps * 1000000u, b.choice);
        if (replacement->configuration != b.configuration) return false;
        backend_ = std::move(replacement);
        return true;
    } catch (const std::exception&) {
        return false;
    }
}

std::vector<std::uint8_t> HevcEncoder::encode(AVFrame* frame, bool fresh, std::uint64_t pts, double& encodeMs) {
    const auto start = std::chrono::steady_clock::now();
    auto data = backend_->encode(frame, fresh, pts);
    encodeMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    return data;
}
}
