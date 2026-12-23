// SPDX-FileCopyrightText: 2026 AndiArvy
// SPDX-License-Identifier: GPL-3.0-only
// See LICENSE and NOTICE for the license and attribution terms.

#pragma once
#include "protocol.hpp"
#include <string_view>
#include <utility>

namespace addi {
// The original 1/2/4 wire values are divisors. Additional IDs are percentages or 16:9 heights.
struct Resolution { unsigned id; const char* key; const char* label; };
inline constexpr Resolution resolutions[]{
    {1,"native","Native"},{85,"scale85","85%"},{75,"scale75","75%"},{67,"scale67","67%"},
    {2,"half","Half"},{4,"quarter","Quarter"},{720,"hd","720p HD"},{1080,"fhd","1080p Full HD"},
    {1440,"qhd","1440p QHD"},{2160,"uhd","4K UHD"}
};
inline constexpr unsigned streamRates[]{30,40,45,60,72,90,120,144,165};
constexpr unsigned monitorRate(unsigned fps){
    switch(fps){
        case 30:return 60;
        case 40:return 120;
        case 45:return 90;
        case 72:return 144;
        default:return fps;
    }
}
inline bool validRate(unsigned fps){
    for(auto rate:streamRates)if(fps==rate)return true;
    return false;
}
inline const Resolution& resolutionById(unsigned id){
    for(const auto& item:resolutions)if(id==item.id)return item;
    throw std::invalid_argument("Invalid resolution ID");
}
inline unsigned resolutionId(std::string_view key){
    for(const auto& item:resolutions)if(key==item.key)return item.id;
    throw std::invalid_argument("Invalid resolution name");
}
inline std::pair<unsigned,unsigned> streamSize(unsigned w,unsigned h,unsigned id){
    resolutionById(id);
    if(id>=720)return {id*16/9,id};
    const unsigned percent=id<=4?100/id:id;
    return {(w*percent/100)&~1u,(h*percent/100)&~1u};
}
// HELLO bits 56..63 describe native panel cadences above the 30 FPS baseline.
inline unsigned rateMask(std::uint64_t hello){return static_cast<unsigned>(hello>>56);}
inline unsigned panelLimit(std::uint64_t hello){
    unsigned mask=rateMask(hello);
    if(!mask)return static_cast<unsigned>((hello>>13)&7)*30;
    for(unsigned i=8;i>0;--i)if(mask&(1u<<(i-1)))return streamRates[i];
    return 30;
}
struct RequestedMode { unsigned nativeWidth,nativeHeight,divisor,fps,width,height,rateMask=0; };
inline RequestedMode requestedMode(std::span<const std::uint8_t> payload){
    if(payload.size()!=16)throw std::invalid_argument("Invalid display request length");
    unsigned w=static_cast<unsigned>(get(payload,0,4)),h=static_cast<unsigned>(get(payload,4,4));
    unsigned divisor=static_cast<unsigned>(get(payload,8,4)),fps=static_cast<unsigned>(get(payload,12,4));
    if(w<256||h<256||w>8192||h>8192||(w&1)||(h&1))throw std::invalid_argument("Invalid native display size");
    if(!validRate(fps))throw std::invalid_argument("Invalid frame rate");
    auto [width,height]=streamSize(w,h,divisor);
    return {w,h,divisor,fps,width,height};
}
}
