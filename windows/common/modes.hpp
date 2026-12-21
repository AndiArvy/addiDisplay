// SPDX-FileCopyrightText: 2026 AndiArvy
// SPDX-License-Identifier: LicenseRef-addiDisplay-Proprietary
// See LICENSE for the addiDisplay proprietary terms.

#pragma once
#include "protocol.hpp"
namespace addi {
struct RequestedMode { unsigned nativeWidth,nativeHeight,divisor,fps,width,height; };
inline RequestedMode requestedMode(std::span<const std::uint8_t> payload){
    if(payload.size()!=16)throw std::invalid_argument("Invalid display request length");
    unsigned w=static_cast<unsigned>(get(payload,0,4)),h=static_cast<unsigned>(get(payload,4,4));
    unsigned divisor=static_cast<unsigned>(get(payload,8,4)),fps=static_cast<unsigned>(get(payload,12,4));
    if(w<256||h<256||w>8192||h>8192||(w&1)||(h&1))throw std::invalid_argument("Invalid native display size");
    if(divisor!=1&&divisor!=2&&divisor!=4)throw std::invalid_argument("Invalid resolution scale");
    if(fps!=60&&fps!=90&&fps!=120)throw std::invalid_argument("Invalid frame rate");
    return {w,h,divisor,fps,(w/divisor)&~1u,(h/divisor)&~1u};
}
}
