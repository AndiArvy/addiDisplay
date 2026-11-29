#pragma once
#include <algorithm>
#include <cstdint>
#include <stdexcept>
#include <string_view>

namespace addi {
inline std::uint32_t qualityBitrate(std::string_view quality,unsigned width){
    if(quality=="wireless"||quality=="auto")return (width>2000?12u:8u)*1000000u;
    const unsigned base=width>2000?40:24;
    const unsigned multiplier=quality=="balanced"?1:quality=="high"?2:quality=="maximum"?3:0;
    if(!multiplier)throw std::invalid_argument("Quality must be auto, wireless, balanced, high, or maximum");
    return base*multiplier*1000000u;
}

class WifiQuality {
    unsigned floor_, ceiling_, poor_=0, stable_=0;
public:
    explicit WifiQuality(unsigned width):floor_(width>2000?4:3),ceiling_(qualityBitrate("auto",width)/1000000){}

    unsigned update(unsigned current,unsigned targetFps,unsigned renderedMilliFps,unsigned arrivalDelayMs,unsigned renderGapMs){
        // Require evidence of network delay before reducing bitrate. A slow
        // decoder or a display running below the target Hz can also reduce FPS.
        bool congested=arrivalDelayMs>=100 && (renderGapMs>=100 || renderedMilliFps<targetFps*800);
        bool healthy=arrivalDelayMs<=35 && renderGapMs<=75 && renderedMilliFps>=targetFps*850;
        poor_=congested?poor_+1:0;
        stable_=healthy?stable_+1:0;
        if(poor_>=2){poor_=0;return current>floor_?std::max(floor_,current*3/4):current;}
        if(stable_>=6){stable_=0;return current<ceiling_?current+1:current;}
        return current;
    }
};
}
