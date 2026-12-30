// SPDX-FileCopyrightText: 2026 AndiArvy
// SPDX-License-Identifier: GPL-3.0-only

// Capture a known desktop in a private Xvfb display and decode the actual host
// output, including the first frame after each live encoder reconfiguration.
#include "../linux/video.hpp"
#include "../linux/virtual-display.hpp"
#include <array>
#include <cmath>
#include <cstring>
#include <iostream>
extern "C" {
#include <libavcodec/avcodec.h>
}
#include <X11/Xlib.h>

using namespace addi::linux_host;

namespace {
void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

class Receiver {
    const AVCodec* codec = avcodec_find_decoder(AV_CODEC_ID_HEVC);
    AVCodecContext* decoder = avcodec_alloc_context3(codec);
    AVFrame* frame = av_frame_alloc();
    AVPacket* packet = av_packet_alloc();
public:
    Receiver() {
        check(decoder && codec && frame && packet, "HEVC decoder allocation");
        decoder->thread_count = 1;
        check(avcodec_open2(decoder, codec, nullptr) == 0, "HEVC decoder initialization");
    }
    ~Receiver() {
        av_packet_free(&packet);
        av_frame_free(&frame);
        avcodec_free_context(&decoder);
    }
    void decode(const std::vector<std::uint8_t>& bytes, std::int64_t pts) {
        av_packet_unref(packet);
        check(!bytes.empty() && av_new_packet(packet, static_cast<int>(bytes.size())) == 0, "Missing video packet");
        std::memcpy(packet->data, bytes.data(), bytes.size());
        packet->pts = packet->dts = pts;
        check(avcodec_send_packet(decoder, packet) == 0, "Invalid HEVC access unit");
        check(avcodec_receive_frame(decoder, frame) == 0, "HEVC decoding delayed or failed");
        check(!frame->decode_error_flags && frame->pts == pts && frame->width == 640 && frame->height == 360 &&
              frame->format == AV_PIX_FMT_YUV420P && frame->colorspace == AVCOL_SPC_BT709, "Frame metadata");
    }
    void pixel(int x, int y, std::array<int,3> expected) {
        for (int i = 0; i < 3; ++i) {
            const int actual = frame->data[i][(y >> (i != 0)) * frame->linesize[i] + (x >> (i != 0))];
            if (std::abs(expected[i] - actual) > 10) {
                std::cerr << "At " << x << "," << y << " plane " << i << " expected " << expected[i]
                          << " but got " << actual << '\n';
                throw std::runtime_error("Incorrect color or desktop placement");
            }
        }
    }
};
}

int main() {
    std::unique_ptr<Display, decltype(&XCloseDisplay)> display(XOpenDisplay(nullptr), XCloseDisplay);
    auto* d = display.get();
    check(d && DisplayWidth(d, 0) == 640 && DisplayHeight(d, 0) == 480, "Run under the 640x480 test X server");
    const auto panel = XCreateSimpleWindow(d, DefaultRootWindow(d), 0, 0, 640, 480, 0, 0, 0);
    XMapRaised(d, panel);
    auto gc = XCreateGC(d, panel, 0, nullptr);
    auto paint = [&](unsigned left, unsigned right) {
        XSetForeground(d, gc, left);
        XFillRectangle(d, panel, gc, 0, 0, 320, 480);
        XSetForeground(d, gc, right);
        XFillRectangle(d, panel, gc, 320, 0, 320, 480);
        XSync(d, False);
    };
    DesktopVideo host("screen", {640, 360, 1, 60, 640, 360}, 9, EncoderChoice::x265, TouchMode::off);
    host.enableEco(true);
    Receiver receiver;
    auto capture = [&](std::uint64_t pts, bool changed, bool send = true) {
        double ms = 0;
        bool fresh = false;
        const auto data = host.frame(pts, ms, fresh);
        check(fresh == changed && data.empty() == !send, "Unexpected idle frame cadence");
        if (send) receiver.decode(data, pts);
    };
    paint(0xff0000, 0x00ff00);
    capture(0, true);
    // 4:3 fitted into 16:9 leaves 80-pixel side bars.
    receiver.pixel(40, 180, {16, 128, 128});
    receiver.pixel(120, 180, {63, 102, 240});
    receiver.pixel(520, 180, {173, 42, 26});
    receiver.pixel(600, 180, {16, 128, 128});
    capture(983333, false);
    capture(1000000, false, false);
    capture(1083333, false);
    check(!host.changeBitrate(2) && !host.changeBitrate(121), "Out of range bitrate accepted");
    check(host.changeBitrate(6), "Reduce x265 bitrate");
    paint(0x0000ff, 0xffffff);
    capture(1100000, true);
    receiver.pixel(120, 180, {32, 240, 118});
    receiver.pixel(520, 180, {235, 128, 128});
    check(host.changeBitrate(9), "Restore x265 bitrate");
    paint(0xffffff, 0xff0000);
    capture(1116667, true);
    receiver.pixel(120, 180, {235, 128, 128});
    receiver.pixel(520, 180, {63, 102, 240});
    XFreeGC(d, gc);
    XDestroyWindow(d, panel);
    std::cout << "HEVC decoding, BT.709 colors, fit, Eco mode and live bitrate changes passed\n";
}
