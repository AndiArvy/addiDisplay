#pragma once
#include <cstdint>
#include <stdexcept>
#include <string_view>

namespace addi {
inline std::uint32_t qualityBitrate(std::string_view quality,unsigned width){
    const unsigned base=width>2000?40:24;
    const unsigned multiplier=quality=="balanced"?1:quality=="high"?2:quality=="maximum"?3:0;
    if(!multiplier)throw std::invalid_argument("Quality must be balanced, high, or maximum");
    return base*multiplier*1000000u;
}
}
