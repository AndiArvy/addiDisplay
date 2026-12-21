// SPDX-FileCopyrightText: 2026 AndiArvy
// SPDX-License-Identifier: LicenseRef-addiDisplay-Proprietary
// See LICENSE for the addiDisplay proprietary terms.

#pragma once

#include "modes.hpp"

#include <memory>
#include <string>
#include <string_view>

extern "C" {
#include <libavutil/pixfmt.h>
struct AVFrame;
}

namespace addi::linux_host {

enum class EncoderChoice { automatic, nvencFast, nvencQuality, vaapi, x265 };

std::string_view encoderKey(EncoderChoice choice);
std::string_view encoderLabel(EncoderChoice choice);
EncoderChoice encoderChoice(std::string_view key);

class HevcEncoder {
public:
    HevcEncoder(const RequestedMode& mode, unsigned targetMbps, EncoderChoice choice);
    ~HevcEncoder();

    AVPixelFormat format() const;
    EncoderChoice choice() const;
    const std::string& fallback() const;
    const std::vector<std::uint8_t>& configuration() const;
    std::vector<std::uint8_t> encode(AVFrame* frame, bool fresh, std::uint64_t pts, double& encodeMs);

private:
    struct Backend;
    std::unique_ptr<Backend> backend_;
    std::string fallback_;
};

}
