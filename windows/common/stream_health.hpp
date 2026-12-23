// SPDX-FileCopyrightText: 2026 AndiArvy
// SPDX-License-Identifier: GPL-3.0-only
// See LICENSE and NOTICE for the license and attribution terms.

#pragma once
#include "protocol.hpp"
#include <string_view>

namespace addi {
// Output worker totals between consecutive receiver reports. Keep peak times
// alongside means so one blocked write is visible even in a 120-frame window.
struct DeliveryWindow {
    unsigned sent=0,fresh=0,encoderFrames=0,retries=0;
    std::uint64_t encodeUs=0,sendUs=0,copyUs=0,peakEncodeUs=0,peakSendUs=0,peakCopyUs=0,captureAgeUs=0;
    std::uint64_t submitUs=0,outputQueueUs=0,peakOutputQueueUs=0,completionWaitUs=0,bytes=0,peakBytes=0;
    bool idle=false;

    void record(bool captured,std::uint64_t encode,std::uint64_t send,std::uint64_t copy,
                std::uint64_t size,std::uint64_t submit,std::uint64_t outputQueue,std::uint64_t completionWait){
        ++sent;
        if(captured)++fresh;
        encodeUs+=encode;sendUs+=send;copyUs+=copy;
        bytes+=size;submitUs+=submit;outputQueueUs+=outputQueue;completionWaitUs+=completionWait;
        peakBytes=std::max(peakBytes,size);
        peakOutputQueueUs=std::max(peakOutputQueueUs,outputQueue);
        peakCopyUs=std::max(peakCopyUs,copy);
        peakEncodeUs=std::max(peakEncodeUs,encode);
        peakSendUs=std::max(peakSendUs,send);
    }
    unsigned rate(unsigned count,std::uint64_t us) const {
        return us ? static_cast<unsigned>(count*1000000000ull/us) : 0;
    }
};

inline unsigned counterDelta(unsigned current,unsigned previous){
    return current>=previous ? current-previous : 0;
}

inline std::string_view diagnose(const DeliveryWindow& host,const WifiFeedback& android,unsigned fps,
                                 std::uint64_t durationUs,bool startup,unsigned hostDrops,unsigned androidDrops,
                                 unsigned missed){
    if(startup)return "startup";
    if(host.idle)return "idle";
    if(host.sent && host.fresh<=1)return "static";
    // A missing report, a delayed feedback reader or a major mismatch between
    // observation periods prevents attributing the receiver's symptoms.
    if(durationUs<750000 || durationUs>1500000 || android.windowUs+100000ull<durationUs ||
       android.windowUs>durationUs+100000 || !host.sent)return "unknown";
    const unsigned period=1000000/fps;
    const auto sent=host.rate(host.sent,durationUs);
    const bool stalled=android.p99Us>period*2+2 || android.maxGapUs>period*3+3 ||
        android.renderedMilliFps<fps*900 || androidDrops || hostDrops;
    if(!stalled){
        // At 90 FPS a 22.2 ms interval misses a slot without exceeding
        // two periods. Acknowledge recurring gaps without guessing a cause.
        if(missed>=2 || android.p99Us>period*3/2+2)return "uneven";
        if(android.queueFrames>4 && android.queueAgeUs>period*4+4)return "backlog";
        return "ok";
    }
    // Arrival is sampled after the previous MediaCodec input wait. A blocked
    // decoder can itself create apparent transport delay.
    const bool blocked=android.inputWaitUs>period*2 && android.queueFrames>=3;
    // A synchronous GPU copy can exhaust the frame budget before the
    // hardware encoder sees the frame. Arrival lag alone cannot rule it out.
    if(sent<fps*900 && host.copyUs/host.sent>period && host.peakSendUs<=period*2)
        return "copy";
    // A stream of slightly slow writes can fill the output queue without a
    // single large send spike. The resulting encode total includes that wait.
    if(host.sendUs/host.sent>=period && host.outputQueueUs/host.sent>=period)
        return blocked ? "decoding" : "transport";
    const bool wire=host.peakSendUs>period*2 ||
        (!blocked && android.arrivalDelayMs*1000>period*2 && android.maxGapUs>period*2);
    if(wire)return "transport";
    if((hostDrops || sent<fps*900) && host.peakEncodeUs>period*2 && host.encoderFrames>=2)
        return "encoding";
    if(blocked || (android.queueAgeUs>period*4 && android.queueFrames>4 && androidDrops))
        return "decoding";
    if(sent>=fps*950 && android.decodeToRenderUs>android.leadUs+period &&
       android.leadUs && android.maxGapUs>period*2)return "presentation";
    // Sparse desktop updates by themselves are normal. Require a stale capture
    // as well as repeats and exclude retries caused by encoder backpressure.
    if(!host.retries && host.captureAgeUs>period*2 && host.fresh*4<host.sent*3)return "capture";
    return "unknown";
}
}
