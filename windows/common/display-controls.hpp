// SPDX-FileCopyrightText: 2026 AndiArvy
// SPDX-License-Identifier: LicenseRef-addiDisplay-Proprietary
// See LICENSE for the addiDisplay proprietary terms.

#pragma once
#include "modes.hpp"
#include "quality.hpp"

namespace addi {
// The order matches the Android selectors and Windows StreamQuality.Modes.
struct DisplayControls {
    static constexpr std::array<std::string_view,6> qualities{"auto","low","balanced","high","maximum","custom"};
    static constexpr std::array<unsigned,4> timings{0,latency_fast,latency_smooth,latency_adaptive};
    unsigned preset, timing;
    bool eco;
    std::string_view quality;
    unsigned cap, manual;

    void select(unsigned id){
        preset=id;
        timing=id==3?latency_fast:0;
        eco=id==1;
        quality=id==5?"maximum":id==4?"high":"auto";
    }
    void apply(std::uint64_t hello){
        const unsigned latency=(hello>>34)&7, mode=(hello>>37)&7;
        if(latency>timings.size()||mode>qualities.size())throw std::invalid_argument("Invalid display control");
        if(latency){
            timing=timings[latency-1];
            preset=0;
        }
        if(mode){
            preset=0;
            quality=qualities[mode-1];
            eco=(hello>>40)&1;
        }
        if(mode||((hello>>41)&16383)){
            cap=(hello>>41)&127;
            manual=(hello>>48)&127;
            if(cap<3||cap>120||manual<3||manual>120)throw std::invalid_argument("Invalid display bitrate");
        }
    }
    unsigned timingId() const {return static_cast<unsigned>(std::find(timings.begin(),timings.end(),timing)-timings.begin());}
    unsigned qualityId() const {return static_cast<unsigned>(std::find(qualities.begin(),qualities.end(),quality)-qualities.begin());}
    std::array<unsigned char,8> encode(unsigned ceiling,unsigned rejected) const {
        // Bits 0..2 represent rejected Native rates, bits 3..5 represent Half.
        auto rate=[&](unsigned desired,unsigned shift){
            for(unsigned fps=desired;fps>60;fps-=30)
                if(fps<=ceiling&&!(rejected&(1u<<(shift+fps/30-2))))return static_cast<unsigned char>(fps);
            return static_cast<unsigned char>(60);
        };
        return {static_cast<unsigned char>(preset),static_cast<unsigned char>(qualityId()),
            static_cast<unsigned char>(eco),static_cast<unsigned char>(cap),static_cast<unsigned char>(manual),
            rate(90,0),rate(120,3),rate(120,0)};
    }
};
}
