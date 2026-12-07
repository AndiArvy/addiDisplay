#include "video.hpp"
#include "hevc.hpp"
#include "virtual-display.hpp"

#include <X11/Xlib-xcb.h>
#include <X11/extensions/Xrandr.h>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <string_view>
#include <x265.h>

extern "C" {
#include <libavutil/imgutils.h>
#include <libswscale/swscale.h>
}

namespace addi::linux_host {
namespace {
using ScreenResources = std::unique_ptr<XRRScreenResources, decltype(&XRRFreeScreenResources)>;
using OutputInfo = std::unique_ptr<XRROutputInfo, decltype(&XRRFreeOutputInfo)>;
using CrtcInfo = std::unique_ptr<XRRCrtcInfo, decltype(&XRRFreeCrtcInfo)>;

struct Region {
    int x, y, width, height;
};

Region findOutput(Display* display, Window root, const std::string& name) {
    ScreenResources resources(XRRGetScreenResourcesCurrent(display, root), XRRFreeScreenResources);
    if (resources) {
        for (int i = 0; i < resources->noutput; ++i) {
            OutputInfo output(XRRGetOutputInfo(display, resources.get(), resources->outputs[i]), XRRFreeOutputInfo);
            if (!output || !output->crtc || std::string_view(output->name, output->nameLen) != name) continue;
            CrtcInfo crtc(XRRGetCrtcInfo(display, resources.get(), output->crtc), XRRFreeCrtcInfo);
            if (crtc && crtc->width && crtc->height)
                return {crtc->x, crtc->y, static_cast<int>(crtc->width), static_cast<int>(crtc->height)};
        }
    }
    throw std::runtime_error("The selected X11 display is unavailable. Choose an active display in Settings.");
}

std::vector<std::uint8_t> annexB(x265_nal* nals, uint32_t count) {
    std::vector<std::uint8_t> result;
    for (uint32_t i = 0; i < count; ++i)
        result.insert(result.end(), nals[i].payload, nals[i].payload + nals[i].sizeBytes);
    return result;
}
}

struct DesktopVideo::State {
    std::unique_ptr<Display, decltype(&XCloseDisplay)> display{nullptr, XCloseDisplay};
    std::unique_ptr<VirtualDisplay> virtualDisplay;
    std::unique_ptr<x265_param, decltype(&x265_param_free)> params{x265_param_alloc(), x265_param_free};
    std::unique_ptr<x265_encoder, decltype(&x265_encoder_close)> encoder{nullptr, x265_encoder_close};
    std::unique_ptr<SwsContext, decltype(&sws_freeContext)> scale{nullptr, sws_freeContext};
    std::array<uint8_t*, 4> planes{};
    std::array<int, 4> strides{};
    Region source{};
    int width = 0, height = 0;
    Window root = 0;
    std::string output;
    std::chrono::steady_clock::time_point nextLayoutCheck{};
    ~State() { av_freep(&planes[0]); }
};

DesktopVideo::DesktopVideo(const std::string& output, const RequestedMode& mode, unsigned targetMbps)
    : state_(std::make_unique<State>()) {
    auto& s = *state_;
    if (output != virtualOutput) {
        s.display.reset(XOpenDisplay(nullptr));
        if (!s.display || output.empty()) throw std::runtime_error("Screen capture requires an Xorg desktop session");
        s.root = DefaultRootWindow(s.display.get());
        s.output = output;
        s.source = findOutput(s.display.get(), s.root, output);
    }
    s.width = mode.width;
    s.height = mode.height;

    if (!s.params || x265_param_default_preset(s.params.get(), "ultrafast", "zerolatency") < 0)
        throw std::runtime_error("Initialize HEVC settings");
    auto& params = *s.params;
    params.sourceWidth = s.width;
    params.sourceHeight = s.height;
    params.fpsNum = mode.fps;
    params.fpsDenom = 1;
    params.internalCsp = X265_CSP_I420;
    params.bAnnexB = 1;
    params.bRepeatHeaders = 1;
    params.keyframeMax = -1;
    params.logLevel = X265_LOG_ERROR;
    params.numaPools = "4";
    params.frameNumThreads = 1;
    params.rc.rateControlMode = X265_RC_ABR;
    params.rc.bitrate = targetMbps * 1000;
    params.rc.vbvMaxBitrate = params.rc.bitrate;
    params.rc.vbvBufferSize = params.rc.bitrate / mode.fps * 4;
    s.encoder.reset(x265_encoder_open(s.params.get()));
    if (!s.encoder) throw std::runtime_error("Start HEVC encoder. Try a smaller resolution.");
    if (av_image_alloc(s.planes.data(), s.strides.data(), s.width, s.height, AV_PIX_FMT_YUV420P, 32) < 0)
        throw std::runtime_error("Allocate video frame");
    if (output == virtualOutput) s.virtualDisplay = std::make_unique<VirtualDisplay>(mode);
}

DesktopVideo::~DesktopVideo() = default;

std::vector<std::uint8_t> DesktopVideo::configuration() const {
    x265_nal* nals = nullptr;
    uint32_t count = 0;
    if (x265_encoder_headers(state_->encoder.get(), &nals, &count) <= 0)
        throw std::runtime_error("Read HEVC configuration");
    auto data = readHevcAnnexB(annexB(nals, count)).configuration();
    if (data.empty()) throw std::runtime_error("Missing HEVC parameter sets");
    return data;
}

std::vector<std::uint8_t> DesktopVideo::frame(std::uint64_t pts, double& encodeMs) {
    auto& s = *state_;
    std::unique_ptr<xcb_get_image_reply_t, decltype(&std::free)> image(nullptr, std::free);
    DesktopFrame desktop{};
    if (s.virtualDisplay) {
        desktop = s.virtualDisplay->frame();
    } else {
        const auto now = std::chrono::steady_clock::now();
        if (now >= s.nextLayoutCheck) {
            s.source = findOutput(s.display.get(), s.root, s.output);
            s.nextLayoutCheck = now + std::chrono::seconds(1);
        }
        const auto [x, y, width, height] = s.source;
        auto* connection = XGetXCBConnection(s.display.get());
        // Handle an output disappearing during capture without a fatal Xlib error.
        const auto cookie = xcb_get_image(connection, XCB_IMAGE_FORMAT_Z_PIXMAP, s.root, x, y, width, height, ~0u);
        xcb_generic_error_t* error = nullptr;
        image.reset(xcb_get_image_reply(connection, cookie, &error));
        std::free(error);
        if (!image) throw std::runtime_error("Could not capture the X11 display. Check the display layout.");
        const auto* visual = DefaultVisual(s.display.get(), DefaultScreen(s.display.get()));
        const int stride = xcb_get_image_data_length(image.get()) / height;
        if (stride != width * 4 || visual->red_mask != 0xff0000 || visual->blue_mask != 0xff ||
            ImageByteOrder(s.display.get()) != LSBFirst)
            throw std::runtime_error("The X11 display needs a standard 24-bit RGB visual");
        desktop = {xcb_get_image_data(image.get()), width, height, stride};
    }
    const auto [pixels, width, height, stride] = desktop;
    const double ratio = std::min(double(s.width) / width, double(s.height) / height);
    const int fittedWidth = std::max(2, static_cast<int>(ratio * width) & ~1);
    const int fittedHeight = std::max(2, static_cast<int>(ratio * height) & ~1);
    const int left = ((s.width - fittedWidth) / 2) & ~1;
    const int top = ((s.height - fittedHeight) / 2) & ~1;
    s.scale.reset(sws_getCachedContext(s.scale.release(), width, height, AV_PIX_FMT_BGR0,
                                     fittedWidth, fittedHeight, AV_PIX_FMT_YUV420P,
                                     SWS_FAST_BILINEAR, nullptr, nullptr, nullptr));
    if (!s.scale) throw std::runtime_error("Initialize desktop color conversion");

    auto fittedPlanes = s.planes;
    for (int plane = 0; plane < 3; ++plane) {
        const int shift = plane != 0;
        if (left || top || fittedWidth != s.width || fittedHeight != s.height)
            std::memset(s.planes[plane], plane ? 128 : 16, s.strides[plane] * (s.height >> shift));
        fittedPlanes[plane] += (top >> shift) * s.strides[plane] + (left >> shift);
    }
    if (sws_scale(s.scale.get(), &pixels, &stride, 0, height, fittedPlanes.data(), s.strides.data()) != fittedHeight)
        throw std::runtime_error("Convert desktop frame");

    x265_picture picture{};
    x265_picture_init(s.params.get(), &picture);
    picture.pts = pts;
    for (int plane = 0; plane < 3; ++plane) {
        picture.planes[plane] = s.planes[plane];
        picture.stride[plane] = s.strides[plane];
    }
    x265_nal* nals = nullptr;
    uint32_t count = 0;
    const auto start = std::chrono::steady_clock::now();
    const auto encoded = x265_encoder_encode(s.encoder.get(), &nals, &count, &picture, nullptr);
    encodeMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    if (encoded != 1) throw std::runtime_error("Low-latency HEVC encoder did not return a frame");
    return annexB(nals, count);
}
}
