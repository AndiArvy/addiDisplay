// SPDX-FileCopyrightText: 2026 AndiArvy
// SPDX-License-Identifier: LicenseRef-addiDisplay-Proprietary
// See LICENSE for the addiDisplay proprietary terms.

#pragma once
#include <algorithm>
#include <cstdint>
#include <stdexcept>

namespace addi {
// Keep polling capture at full rate. Thin only repeats after one second without a new image.
class IdleCadence {
    std::uint64_t lastFresh_=0,lastSent_=0;
    bool idle_=false;
public:
    bool shouldSend(std::uint64_t pts,bool fresh){
        if(fresh)lastFresh_=pts;
        idle_=pts-lastFresh_>=1000000;
        if(idle_&&pts-lastSent_<99999)return false;
        lastSent_=pts;
        return true;
    }
    bool idle() const{return idle_;}
};

// Presentation slots stay on one grid even when the capture/encode thread stalls.
// Skip missed slots instead of sending a burst of old deadlines to the receiver.
class FrameTimeline {
    std::uint64_t next_=0;
    unsigned fps_;
public:
    explicit FrameTimeline(unsigned fps):fps_(fps){
        if(fps!=60&&fps!=90&&fps!=120)throw std::invalid_argument("Unsupported frame rate");
    }
    std::uint64_t deadlineNs() const{return next_*1000000000ull/fps_;}
    std::uint64_t take(std::uint64_t elapsedNs){
        // Round deadline truncation up by less than one nanosecond.
        auto slot=std::max<std::uint64_t>(next_,(elapsedNs*fps_+fps_-1)/1000000000ull);
        next_=slot+1;
        return slot*1000000ull/fps_;
    }
};
}
