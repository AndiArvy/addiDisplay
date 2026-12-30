// SPDX-FileCopyrightText: 2026 AndiArvy
// SPDX-License-Identifier: GPL-3.0-only
// See LICENSE and NOTICE for the license and attribution terms.

#include "video.hpp"
#include "virtual-display.hpp"
#include "frame_timeline.hpp"

#include <X11/Xlib-xcb.h>
#include <X11/extensions/Xrandr.h>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <string_view>

extern "C" {
#include <libavutil/frame.h>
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

struct FrameFree {
    void operator()(AVFrame* ptr) const { av_frame_free(&ptr); }
};
}

struct DesktopVideo::State {
    std::unique_ptr<Display, decltype(&XCloseDisplay)> display{nullptr, XCloseDisplay};
    std::unique_ptr<VirtualDisplay> virtualDisplay;
    HevcEncoder encoder;
    std::unique_ptr<AVFrame, FrameFree> frame{av_frame_alloc()};
    std::unique_ptr<SwsContext, decltype(&sws_freeContext)> scale{nullptr, sws_freeContext};
    Region source{};
    Window root = 0;
    std::string output, touchFailure;
    std::chrono::steady_clock::time_point nextLayoutCheck{};
    bool first = true, touch = false, eco = false;
    IdleCadence idle;
    std::vector<std::uint8_t> lastImage;

    State(const RequestedMode& mode, unsigned bitrate, EncoderChoice choice) : encoder(mode, bitrate, choice) {
        if (!frame) throw std::runtime_error("Allocate desktop video frame");
        frame->width = mode.width;
        frame->height = mode.height;
        frame->format = encoder.format();
        if (av_frame_get_buffer(frame.get(), 32) < 0) throw std::runtime_error("Allocate desktop video pixels");
    }
};

DesktopVideo::DesktopVideo(const std::string& output, const RequestedMode& mode, unsigned targetMbps, EncoderChoice choice,
                           TouchMode touchMode)
    : state_(std::make_unique<State>(mode, targetMbps, choice)) {
    auto& s = *state_;
    if (output == virtualOutput) {
        if (touchMode != TouchMode::off) {
            try {
                s.virtualDisplay = std::make_unique<VirtualDisplay>(mode, touchMode);
                s.touch = true;
            } catch (const std::exception& error) {
                s.touchFailure = std::string("Touch input unavailable. ") + error.what();
            }
        }
        if (!s.virtualDisplay) s.virtualDisplay = std::make_unique<VirtualDisplay>(mode, TouchMode::off);
    } else {
        s.display.reset(XOpenDisplay(nullptr));
        if (!s.display || output.empty()) throw std::runtime_error("Screen capture requires an Xorg desktop session");
        s.root = DefaultRootWindow(s.display.get());
        s.output = output;
        s.source = findOutput(s.display.get(), s.root, output);
    }
}

DesktopVideo::~DesktopVideo() = default;
const HevcEncoder& DesktopVideo::encoder() const { return state_->encoder; }
bool DesktopVideo::changeBitrate(unsigned targetMbps) {
    if (!state_->encoder.changeBitrate(targetMbps)) return false;
    // Re-upload the mapped desktop before a new hardware context emits its IDR.
    if (state_->encoder.choice() != EncoderChoice::x265) state_->first = true;
    return true;
}
void DesktopVideo::enableEco(bool enabled) { state_->eco = enabled; }
VirtualDisplay* DesktopVideo::touchscreen() const { return state_->touch ? state_->virtualDisplay.get() : nullptr; }
std::string DesktopVideo::connector() const {
    return state_->virtualDisplay ? state_->virtualDisplay->connector() : std::string{};
}
const std::string& DesktopVideo::touchFailure() const { return state_->touchFailure; }

std::vector<std::uint8_t> DesktopVideo::frame(std::uint64_t pts, double& encodeMs, bool& fresh) {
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
        desktop = {xcb_get_image_data(image.get()), width, height, stride, true};
        if (s.eco) {
            const auto size = static_cast<std::size_t>(stride) * height;
            desktop.fresh = s.lastImage.size() != size || std::memcmp(s.lastImage.data(), desktop.pixels, size) != 0;
            if (desktop.fresh) s.lastImage.assign(desktop.pixels, desktop.pixels + size);
        }
    }
    fresh = desktop.fresh || s.first;
    s.first = false;
    if (s.eco && !s.idle.shouldSend(pts, fresh)) return {};
    if (fresh) {
        const auto* pixels = desktop.pixels;
        const int width = desktop.width, height = desktop.height, stride = desktop.stride;
        AVFrame& frame = *s.frame;
        const auto format = s.encoder.format();
        const bool packed = format == AV_PIX_FMT_BGR0;
        if (packed && width == frame.width && height == frame.height && stride >= width * 4) {
            // CUDA uploads the mapped desktop pixels before the capture buffer is released.
            AVFrame source{};
            source.data[0] = const_cast<std::uint8_t*>(pixels);
            source.linesize[0] = stride;
            source.format = format;
            source.width = width;
            source.height = height;
            return s.encoder.encode(&source, true, pts, encodeMs);
        }
        if (av_frame_make_writable(&frame) < 0) throw std::runtime_error("Update desktop video pixels");
        const double ratio = std::min(double(frame.width) / width, double(frame.height) / height);
        const int fittedWidth = std::max(2, static_cast<int>(ratio * width) & ~1);
        const int fittedHeight = std::max(2, static_cast<int>(ratio * height) & ~1);
        const int left = ((frame.width - fittedWidth) / 2) & ~1;
        const int top = ((frame.height - fittedHeight) / 2) & ~1;
        s.scale.reset(sws_getCachedContext(s.scale.release(), width, height, AV_PIX_FMT_BGR0,
                                         fittedWidth, fittedHeight, format,
                                         SWS_FAST_BILINEAR, nullptr, nullptr, nullptr));
        if (!s.scale) throw std::runtime_error("Initialize desktop color conversion");
        const auto* bt709 = sws_getCoefficients(SWS_CS_ITU709);
        if (!packed && sws_setColorspaceDetails(s.scale.get(), bt709, 1, bt709, 0, 0, 1 << 16, 1 << 16) < 0)
            throw std::runtime_error("Set desktop color conversion matrix");
        std::array<std::uint8_t*, 4> planes{};
        const bool nv12 = format == AV_PIX_FMT_NV12;
        const int planeCount = packed ? 1 : nv12 ? 2 : 3;
        for (int plane = 0; plane < planeCount; ++plane) {
            const int rows = plane != 0;
            const int columns = rows && !nv12;
            if (fittedWidth != frame.width || fittedHeight != frame.height)
                std::memset(frame.data[plane], packed ? 0 : plane ? 128 : 16,
                            frame.linesize[plane] * (frame.height >> rows));
            planes[plane] = frame.data[plane] + (top >> rows) * frame.linesize[plane] +
                            (packed ? left * 4 : left >> columns);
        }
        if (sws_scale(s.scale.get(), &pixels, &stride, 0, height, planes.data(), frame.linesize) != fittedHeight)
            throw std::runtime_error("Convert desktop frame");
    }
    return s.encoder.encode(s.frame.get(), fresh, pts, encodeMs);
}
}
