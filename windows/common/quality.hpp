// SPDX-FileCopyrightText: 2026 AndiArvy
// SPDX-License-Identifier: LicenseRef-addiDisplay-Proprietary
// See LICENSE for the addiDisplay proprietary terms.

#pragma once
#include <algorithm>
#include <cstdint>
#include <stdexcept>
#include <string_view>

namespace addi {
struct StreamQuality {
    static constexpr unsigned minBandwidth=3, maxBandwidth=120, wideFrameThreshold=2000;
    unsigned percent=33, bandwidth=maxBandwidth;

    static StreamQuality fromPreset(std::string_view quality){
        if(quality=="balanced")return {};
        if(quality=="high")return {66};
        if(quality=="maximum")return {100};
        if(quality=="wireless"||quality=="auto")return {10,12};
        throw std::invalid_argument("Quality must be auto, wireless, balanced, high, or maximum");
    }

    // The controller previews this same curve. Resolve only after HELLO,
    // so a receiver fallback uses the actual encoded dimensions and rate.
    unsigned streamingTarget(std::string_view mode,unsigned width,unsigned height,unsigned fps,unsigned manual) const{
        if(mode=="legacy")return targetMbps(width);
        if(mode=="custom")return std::clamp(manual,minBandwidth,maxBandwidth);
        const unsigned weight=mode=="low"?50:mode=="balanced"?85:mode=="auto"?100:mode=="high"?150:mode=="maximum"?250:0;
        if(!weight)throw std::invalid_argument("Invalid streaming quality");
        constexpr std::uint64_t unit=213600, divisor=unit*90*100;
        const auto scaled=(8*unit+std::uint64_t(width)*height)*(fps+30)*weight;
        return std::clamp(static_cast<unsigned>((scaled+divisor-1)/divisor),minBandwidth,bandwidth);
    }

    unsigned targetMbps(unsigned width) const{
        // Round up to preserve the former preset targets at their migrated percentages.
        const unsigned fullQuality=width>wideFrameThreshold?maxBandwidth:72;
        return std::clamp((fullQuality*percent+99)/100,minBandwidth,bandwidth);
    }
};

inline std::uint32_t qualityBitrate(std::string_view quality,unsigned width){
    return StreamQuality::fromPreset(quality).targetMbps(width)*1000000u;
}

class WifiQuality {
    unsigned floor_, ceiling_, poor_=0, stable_=0, jitter_=0;
public:
    WifiQuality(unsigned width,unsigned ceiling)
        :floor_(std::min(width>StreamQuality::wideFrameThreshold?4u:3u,ceiling)),ceiling_(ceiling){}

    void resetSamples(){ poor_=stable_=jitter_=0; }
    unsigned update(unsigned current,unsigned targetFps,unsigned renderedMilliFps,unsigned arrivalDelayMs,unsigned renderGapMs,
                    bool adaptiveTiming=false){
        // Require evidence of network delay before reducing bitrate. A slow
        // decoder or a display running below the target Hz can also reduce FPS.
        bool congested=arrivalDelayMs>=100 && (renderGapMs>=100 || renderedMilliFps<targetFps*800);
        // In Adaptive mode a recurring 50-99 ms stall warrants a smaller
        // correction even when the one-second FPS average looks healthy.
        bool jitter=adaptiveTiming && arrivalDelayMs>=50 && renderGapMs>=50;
        bool healthy=arrivalDelayMs<=35 && renderGapMs<=75 && renderedMilliFps>=targetFps*850;
        poor_=congested?poor_+1:0;
        stable_=healthy?stable_+1:0;
        jitter_=jitter?jitter_+1:0;
        if(poor_>=2){resetSamples();return current>floor_?std::max(floor_,current*3/4):current;}
        if(jitter_>=3){resetSamples();return current>floor_?current-1:current;}
        if(stable_>=6){stable_=0;return current<ceiling_?current+1:current;}
        return current;
    }
};
}
