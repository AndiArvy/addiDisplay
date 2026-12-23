// SPDX-FileCopyrightText: 2026 AndiArvy
// SPDX-License-Identifier: GPL-3.0-only
// See LICENSE and NOTICE for the license and attribution terms.

#include "protocol.hpp"
#include "display-controls.hpp"
#include "stream_health.hpp"
#include "touch-input.hpp"
#include "modes.hpp"
#include "quality.hpp"
#include "frame_timeline.hpp"
#include "display_recovery.hpp"
#ifdef _WIN32
#include "../windows/host/display.hpp"
#endif
#include "latest_frame.hpp"
#include "hevc.hpp"
#include <iostream>
#include <string>
#include <limits>
#include <functional>
int checks=0;
void check(bool ok) { ++checks; if(!ok) throw std::runtime_error("check "+std::to_string(checks)+" failed"); }
void rejects(const std::function<void()>& fn) { bool rejected=false; try{fn();}catch(const std::invalid_argument&){rejected=true;} check(rejected); }
void captureOverload() {
    using namespace std::chrono;
    struct Frame {
        int* closes;
        explicit operator bool() const { return closes != nullptr; }
        void Close() { ++*closes; closes = nullptr; }
    };
    const steady_clock::time_point start{};
    // No newer change, a replacement during submit, or after requeue.
    for(int replacement : {0, 1, 2}) {
        int first = 0, newer = 0;
        addi::LatestFrame<Frame> capture;
        capture.publish({&first}, start);
        for(unsigned reject = 0; reject < 4; ++reject) {
            auto frame = capture.take();
            check(frame.closes == &first && capture.retryCount() == reject);
            check(capture.ageUs(start + milliseconds(10 * reject)) == 10000 * reject);
            if(reject == 3 && replacement == 1) capture.publish({&newer}, start + milliseconds(31));
            capture.retryUnlessSuperseded(frame);
            if(frame) frame.Close();
            if(reject == 3 && replacement == 2) capture.publish({&newer}, start + milliseconds(31));
        }
        // Space returns after the last change. No more capture callbacks.
        auto finalFrame = capture.take();
        check(finalFrame.closes == (replacement ? &newer : &first));
        check(capture.retryCount() == (replacement ? 0u : 4u));
        check(capture.ageUs(start + milliseconds(40)) == (replacement ? 9000 : 40000));
        finalFrame.Close();
        check(!capture && first == 1 && newer == (replacement ? 1 : 0));
    }
}
#ifdef _WIN32
void savedDesktop() {
    // Pure snapshots. No display changes or device queries in this fixture.
    addi::Topology live;
    live.paths.resize(1);
    live.modes.resize(2);
    auto& p=live.paths.front();
    p.sourceInfo.modeInfoIdx=0;
    p.targetInfo.modeInfoIdx=1;
    p.targetInfo.id=4353;
    p.targetInfo.scaling=DISPLAYCONFIG_SCALING_IDENTITY;
    p.targetInfo.refreshRate={165004,1000};
    live.modes[0].sourceMode.width=1920;
    live.modes[0].sourceMode.height=1080;
    live.modes[1].targetMode.targetVideoSignalInfo.activeSize={1920,1080};
    auto saved=live;
    saved.paths[0].targetInfo.scaling=DISPLAYCONFIG_SCALING_ASPECTRATIOCENTEREDMAX;
    saved.paths[0].targetInfo.refreshRate={41251,250};
    auto candidate=live;
    check(candidate.matchSavedDesktop(saved));
    check(candidate.paths[0].targetInfo.scaling==DISPLAYCONFIG_SCALING_ASPECTRATIOCENTEREDMAX);
    auto incompatible=[&](auto edit){
        auto changed=live;
        edit(changed);
        check(!changed.matchSavedDesktop(saved));
        check(changed.paths[0].targetInfo.scaling==DISPLAYCONFIG_SCALING_IDENTITY);
    };
    incompatible([](auto& t){t.modes[0].sourceMode.position.x=-1920;});
    incompatible([](auto& t){t.modes[0].sourceMode.width=1280;});
    incompatible([](auto& t){t.modes[1].targetMode.targetVideoSignalInfo.activeSize.cx=2560;});
    incompatible([](auto& t){t.paths[0].targetInfo.refreshRate={60,1};});
    incompatible([](auto& t){t.paths[0].targetInfo.adapterId.LowPart++;});
    incompatible([](auto& t){t.paths[0].targetInfo.id++;});
    incompatible([](auto& t){t.paths[0].targetInfo.rotation=DISPLAYCONFIG_ROTATION_ROTATE90;});
    incompatible([](auto& t){t.paths[0].sourceInfo.modeInfoIdx=DISPLAYCONFIG_PATH_MODE_IDX_INVALID;});
    incompatible([](auto& t){t.paths.resize(2);});
}
#endif
void displayRecovery() {
    using namespace std::chrono_literals;
    using Action=addi::DisplayRecovery::Action;
    const std::chrono::steady_clock::time_point t{};
    addi::DisplayRecovery recovery;
    // A still, active desktop never needs a new capture session.
    check(recovery.poll(t,true)==Action::none && !recovery.suspended());
    check(recovery.poll(t+12h,true)==Action::none);
    auto loss=t+12h;
    check(recovery.poll(loss,false)==Action::suspend && recovery.suspended());
    check(!recovery.acceptedFrame(loss));
    check(recovery.poll(loss+499ms,false)==Action::none);
    check(recovery.poll(loss+500ms,false)==Action::reopen);
    check(recovery.poll(loss+750ms,true)==Action::none && recovery.suspended());
    check(recovery.acceptedFrame(loss+800ms) && !recovery.suspended());
    check(!recovery.acceptedFrame(loss+810ms));
    // A rapid second loss shares the retry budget. A capture with no
    // first frame is retried even when its new HMONITOR looks valid.
    check(recovery.poll(loss+1s,false)==Action::suspend);
    check(recovery.poll(loss+1500ms,false)==Action::reopen && recovery.attempts()==2);
    check(recovery.poll(loss+4500ms,true)==Action::suspend);
    check(recovery.poll(loss+7s,false)==Action::none);
    check(recovery.poll(loss+7500ms,false)==Action::reopen);
    check(recovery.poll(loss+8s,false)==Action::stop);
    check(recovery.poll(loss+1h,false)==Action::none && recovery.suspended());
    check(!recovery.acceptedFrame(loss+1h));

    addi::DisplayRecovery separate;
    check(separate.poll(t,false)==Action::suspend);
    check(separate.poll(t+500ms,false)==Action::reopen);
    check(separate.poll(t+750ms,false)==Action::suspend);
    check(separate.poll(t+1500ms,false)==Action::none);
    check(separate.poll(t+1750ms,false)==Action::reopen);
    check(separate.acceptedFrame(t+2s));
    check(separate.poll(t+32s,false)==Action::suspend && separate.attempts()==0);
    check(separate.poll(t+33s,false)==Action::reopen);
    separate.binding();
    for(int i=1;i<=8;++i)
        check(separate.poll(t+33s+i*250ms,false)==Action::capture && separate.attempts()==1);
    separate.opened(t+35s);
    check(separate.poll(t+36s,true)==Action::none && separate.suspended());
    check(separate.acceptedFrame(t+36s));
    // Successive Alt+Tab transitions are independent after the monitor settles.
    for(int i=1;i<=6;++i){
        auto next=t+36s+i*4s;
        check(separate.poll(next,false)==Action::suspend);
        check(separate.poll(next+500ms,false)==Action::reopen && separate.attempts()==1);
        check(separate.acceptedFrame(next+600ms));
    }
}
int main() {
    try {
        captureOverload();
#ifdef _WIN32
        savedDesktop();
#endif
        displayRecovery();
        rejects([]{addi::FrameTimeline invalid(31);});
        for(unsigned fps:{60u,90u,120u}){
            addi::IdleCadence cadence;
            for(unsigned i=0;i<fps;i++)check(cadence.shouldSend(i*1000000ull/fps,i==0));
            unsigned repeats=0;
            for(unsigned i=fps;i<fps*2;i++)if(cadence.shouldSend(i*1000000ull/fps,false))++repeats;
            check(cadence.idle()&&repeats==10);
            check(cadence.shouldSend(2000000,true)&&!cadence.idle());
            check(cadence.shouldSend(2000000+1000000/fps,false));
            addi::FrameTimeline timeline(fps);
            for(std::uint64_t slot=0;slot<600;++slot){
                auto deadline=timeline.deadlineNs();
                check(deadline==slot*1000000000ull/fps);
                // Jitter changes submission time, never its intended PTS slot.
                check(timeline.take(deadline+(slot%3)*1000000ull)==slot*1000000ull/fps);
            }
            auto stalled=timeline.deadlineNs()+125000000ull;
            auto pts=timeline.take(stalled);
            check(pts>=stalled/1000-1000000ull/fps);
            check(timeline.deadlineNs()>stalled);
            check(timeline.deadlineNs()-stalled<=1000000000ull/fps+1);
            auto next=timeline.deadlineNs();
            check(timeline.take(next)>pts);
        }
        check(addi::qualityBitrate("balanced",3200)==40000000u);
        check(addi::qualityBitrate("high",3200)==80000000u);
        check(addi::qualityBitrate("maximum",3200)==120000000u);
        check(addi::qualityBitrate("balanced",1600)==24000000u);
        check(addi::qualityBitrate("high",1600)==48000000u);
        check(addi::qualityBitrate("maximum",800)==72000000u);
        check(addi::qualityBitrate("balanced",2000)==24000000u);
        check(addi::qualityBitrate("balanced",2002)==40000000u);
        rejects([]{addi::qualityBitrate("unknown",3200);});
        check(addi::qualityBitrate("wireless",3200)==12000000u);
        check(addi::qualityBitrate("wireless",1600)==8000000u);
        check(addi::qualityBitrate("wireless",2000)==8000000u);
        check(addi::qualityBitrate("auto",3200)==12000000u);
        const addi::StreamQuality defaults{};
        for(unsigned i=0;i<3;++i){
            check(defaults.streamingTarget("auto",3200,2136,60+30*i,0)==std::array{40u,54u,67u}[i]);
            check(defaults.streamingTarget("auto",1600,1068,60+30*i,0)==std::array{16u,22u,27u}[i]);
        }
        check(defaults.streamingTarget("custom",3200,2136,120,3)==3);
        check(defaults.streamingTarget("maximum",3200,2136,120,0)==120);
        check(addi::requestedPreset(512|(3<<10),true)==3);
        check(!addi::requestedPreset(512|(5<<10),true)&&!addi::requestedPreset(512|(3<<10),false));
        check(addi::requestedPreset(addi::shared_controls_hello|512|(5<<10),true)==5);
        check(addi::requestedPreset(addi::shared_controls_hello|512|(6<<10),true)==6);
        addi::DisplayControls shared{0,0,false,"auto",120,40};
        shared.select(1);
        check(shared.eco&&shared.quality=="auto");
        shared.select(3);
        check(!shared.eco&&shared.timingId()==1);
        shared.select(4);
        check(!shared.eco&&shared.quality=="high");
        shared.select(5);
        check(shared.quality=="maximum"&&shared.timingId()==0);
        check(shared.encode(120,4)==std::array<unsigned char,8>{5,4,0,120,40,90,120,90});
        check(shared.encode(90,16)==std::array<unsigned char,8>{5,4,0,120,40,90,90,90});
        shared.apply((70ull<<41)|(35ull<<48));
        check(shared.preset==5&&shared.cap==70&&shared.manual==35);
        shared.apply((4ull<<34)|(6ull<<37)|(1ull<<40)|(90ull<<41)|(36ull<<48));
        check(!shared.preset&&shared.timing==addi::latency_adaptive&&shared.eco&&shared.quality=="custom"&&shared.cap==90&&shared.manual==36);
        rejects([&]{shared.apply(7ull<<37);});
        rejects([&]{shared.apply(6ull<<37);});
        addi::TouchInput remote(91,1);
        addi::Header request{addi::Type::capabilities,1,91,1,1};
        for(unsigned char mode=0;mode<4;++mode){
            check(remote.acceptMode(request,{&mode,1})==mode);
            rejects([&]{remote.acceptMode(request,{&mode,1});});
            ++request.sequence;
        }
        unsigned char value=4;
        rejects([&]{remote.acceptMode(request,{&value,1});});
        value=1;
        request.session=90;
        rejects([&]{remote.acceptMode(request,{&value,1});});
        check(addi::staleUsbControl({addi::Type::capabilities,1,91}));
        check(!addi::staleUsbControl({addi::Type::capabilities,2,91}));
        const addi::StreamQuality customQuality{35,32};
        check(customQuality.targetMbps(3200)==32);
        check(customQuality.targetMbps(1600)==26);
        const addi::StreamQuality minimumQuality{1,120};
        check(minimumQuality.targetMbps(3200)==3 && minimumQuality.targetMbps(1600)==3);
        {
            addi::UsbQuality usb(40,41);
            addi::DeliveryWindow motion{};
            motion.sent=motion.fresh=60;
            motion.bytes=4500000;
            motion.sendUs=800000;
            addi::WifiFeedback report{};
            report.windowUs=1000000;
            report.renderedMilliFps=60000;
            auto sample=[&](unsigned rate,unsigned drops=0,bool startup=false,unsigned rtt=80000){
                return usb.update(rate,60,motion,report,1000000,startup,drops,0,rtt);
            };
            check(sample(40,2,true)==40 && sample(40,2)==40);
            motion.idle=true;
            check(sample(40,2)==40);
            motion.idle=false;
            check(sample(40,2)==40 && sample(40,2)==32);
            check(sample(3,2)==3 && sample(3,2)==3);
            motion.sendUs=120000;
            motion.fresh=1;
            for(int i=0;i<10;++i)check(sample(40)==40);
            motion.fresh=60;
            for(int i=0;i<10;++i)check(sample(40,0,false,165000)==40);
            for(int i=0;i<7;++i)check(sample(40)==40);
            check(sample(40)==41);
            for(int i=0;i<10;++i)check(sample(41)==41);
            usb=addi::UsbQuality(40,120);
            for(int i=0;i<10;++i)check(sample(48)==48);
        }
        addi::WifiQuality autoQuality(3200,12);
        check(autoQuality.update(12,60,40000,120,200)==12);
        check(autoQuality.update(12,60,40000,120,200)==9);
        for(int i=0;i<12;++i)check(autoQuality.update(9,60,30000,8,110)==9);
        for(int i=0;i<5;++i)check(autoQuality.update(9,60,59000,8,25)==9);
        check(autoQuality.update(9,60,59000,8,25)==10);
        check(autoQuality.update(4,60,40000,120,200)==4);
        check(autoQuality.update(4,60,40000,120,200)==4);
        addi::WifiQuality cappedQuality(3200,5);
        check(cappedQuality.update(5,60,40000,120,200)==5);
        check(cappedQuality.update(5,60,40000,120,200)==4);
        for(int i=0;i<5;++i)check(cappedQuality.update(4,60,59000,8,25)==4);
        check(cappedQuality.update(4,60,59000,8,25)==5);
        for(int i=0;i<7;++i)check(cappedQuality.update(5,60,59000,8,25)==5);
        addi::WifiQuality minimumCap(3200,3);
        for(int i=0;i<7;++i)check(minimumCap.update(3,60,59000,8,25)==3);
        addi::WifiQuality jitter(1600,8);
        for(int i=0;i<4;++i){
            check(jitter.update(8,90,88000,62,55)==8);
            check(jitter.update(8,90,88000,12,55,true)==8);
            check(jitter.update(8,90,88000,62,18,true)==8);
        }
        for(int i=0;i<2;++i)check(jitter.update(8,90,88000,62,55,true)==8);
        jitter.resetSamples(); // Eco idle breaks the streak.
        for(int i=0;i<2;++i)check(jitter.update(8,90,88000,62,55,true)==8);
        check(jitter.update(8,90,88000,62,55,true)==7);
        for(int i=0;i<5;++i)check(jitter.update(7,90,89000,12,12,true)==7);
        check(jitter.update(7,90,89000,12,12,true)==8);
        for(int i=0;i<6;++i)check(jitter.update(3,90,88000,70,62,true)==3);
        std::array<unsigned char,12> feedback{};
        addi::put(feedback,0,59940,4);addi::put(feedback,4,120,4);addi::put(feedback,8,200,4);
        addi::Header feedbackHeader{addi::Type::stats,12,53,2,1,0};
        auto metrics=addi::readWifiFeedback(feedbackHeader,feedback,53,1);
        check(metrics.renderedMilliFps==59940&&metrics.arrivalDelayMs==120&&metrics.renderGapMs==200);
        std::array<unsigned char,32> extended{};
        std::copy(feedback.begin(),feedback.end(),extended.begin());
        addi::put(extended,12,16666,4);addi::put(extended,16,33333,4);
        addi::put(extended,20,17,4);addi::put(extended,24,27000,4);addi::put(extended,28,1,4);
        auto extendedHeader=feedbackHeader;extendedHeader.payload_size=32;
        auto full=addi::readWifiFeedback(extendedHeader,extended,53,1,true);
        check(full.p95Us==16666&&full.p99Us==33333&&full.drops==17&&full.leadUs==27000&&full.preset==1);
        rejects([&]{addi::readWifiFeedback(extendedHeader,extended,53,1);});
        rejects([&]{addi::readWifiFeedback(feedbackHeader,feedback,53,1,true);});
        addi::put(extended,28,3,4);
        rejects([&]{addi::readWifiFeedback(extendedHeader,extended,53,1,true);});
        check(addi::timingFeatures(0,64)==0 && addi::timingFeatures(32,64)==0);
        check(addi::timingFeatures(7,64)==4 && addi::timingFeatures(7,16)==20);
        check(addi::timingFeatures(39,64)==100 && addi::timingFeatures(39,8)==44);
        check(addi::timingFeatures(167,64)==228 && addi::timingFeatures(135,64)==4);
        addi::Header ready{addi::Type::capabilities,0,53,1,1,0};
        check(addi::decoderReady(ready,53)&&!addi::decoderReady(ready,52));
        ready.payload_size=1;
        check(!addi::decoderReady(ready,53));
        std::array<unsigned char,44> ack{};
        std::copy(extended.begin(),extended.end(),ack.begin());
        auto ackHeader=extendedHeader;ackHeader.payload_size=44;
        auto readAck=[&]{return addi::readWifiFeedback(ackHeader,ack,53,1,true,true);};
        check(readAck().preset==3 && readAck().renderRoundTripUs(50000)==0);
        rejects([&]{addi::readWifiFeedback(ackHeader,ack,53,1,true);});
        rejects([&]{addi::readWifiFeedback(extendedHeader,extended,53,1,true,true);});
        addi::put(ack,32,5000000000ULL,8);
        rejects(readAck);
        addi::put(ack,40,12000,4);
        check(readAck().renderRoundTripUs(5000052000ULL)==40000);
        std::array<unsigned char,104> pipeline{};
        std::copy(ack.begin(),ack.end(),pipeline.begin());
        auto usbHeader=ackHeader;usbHeader.payload_size=104;
        auto readUsb=[&]{return addi::readWifiFeedback(usbHeader,pipeline,53,1,true,true,true);};
        rejects(readUsb);
        addi::put(pipeline,84,1000000,4);addi::put(pipeline,96,1,4);
        addi::put(pipeline,100,static_cast<std::uint32_t>(-345678),4);
        addi::put(pipeline,44,20000,4);addi::put(pipeline,52,70000,4);addi::put(pipeline,56,100000,4);
        check(readUsb().firstRenderUs==100000 && readUsb().thermal==1 && readUsb().batteryUa==-345678);
        rejects([&]{addi::readWifiFeedback(usbHeader,pipeline,53,1,true,true);});
        rejects([&]{addi::readWifiFeedback(ackHeader,ack,53,1,true,true,true);});
        addi::put(pipeline,92,18,4);rejects(readUsb);addi::put(pipeline,92,0,4);
        addi::put(pipeline,68,1025,4);rejects(readUsb);addi::put(pipeline,68,4,4);
        addi::put(pipeline,56,1000,4);rejects(readUsb);
        check(addi::counterDelta(7,9)==0 && addi::counterDelta(14,9)==5);
        for(unsigned rate:{60u,90u,120u}){
            addi::DeliveryWindow host;
            for(unsigned i=0;i<rate;++i)host.record(true,3000,400,200,1000+i,500,i,2200);
            check(host.copyUs==rate*200 && host.peakCopyUs==200);
            check(host.bytes==rate*1000+rate*(rate-1)/2 && host.peakBytes==999+rate);
            check(host.submitUs==rate*500 && host.completionWaitUs==rate*2200);
            check(host.outputQueueUs==rate*(rate-1)/2 && host.peakOutputQueueUs==rate-1);
            addi::WifiFeedback sample{rate*1000,1,0};
            sample.windowUs=1000000;
            auto cause=[&](unsigned missed=0){return addi::diagnose(host,sample,rate,1000000,false,0,0,missed);};
            check(cause()=="ok" && host.encodeUs==rate*3000 && host.peakSendUs==400);
            check(cause(1)=="ok" && cause(6)=="uneven");
            sample.p99Us=2000000/rate;
            check(cause()=="uneven");
            sample.p99Us=1000000/rate;
            sample.queueAgeUs=6000000/rate;sample.queueFrames=7;
            check(cause()=="backlog");
            sample.queueAgeUs=0;sample.queueFrames=0;
            sample.p99Us=55900;sample.maxGapUs=55900;sample.renderedMilliFps=rate*61000/90;
            check(cause()=="unknown");
            auto slowCopy=host;
            slowCopy.sent=slowCopy.fresh=rate*3/4;
            slowCopy.copyUs=slowCopy.sent*(1000000/rate+3000);
            check(addi::diagnose(slowCopy,sample,rate,1000000,false,0,0,6)=="copy");
            slowCopy.peakSendUs=50000;
            check(addi::diagnose(slowCopy,sample,rate,1000000,false,0,0,6)=="transport");
            check(addi::diagnose(host,sample,rate,1000000,true,10,55,8)=="startup");
            host.idle=true;check(cause()=="idle");host.idle=false;
            host.fresh=0;check(cause()=="static");
            host.fresh=rate/2;host.captureAgeUs=50000;
            check(cause()=="capture");
            host.fresh=rate;host.peakSendUs=60000;check(cause()=="transport");
            host.peakSendUs=500;sample.arrivalDelayMs=70;check(cause()=="transport");
            sample.queueFrames=6;sample.inputWaitUs=55000;check(cause()=="decoding");
            sample.inputWaitUs=0;sample.arrivalDelayMs=0;
            sample.leadUs=27000;sample.decodeToRenderUs=55000;check(cause()=="presentation");
            host.peakEncodeUs=50000;host.encoderFrames=4;
            check(addi::diagnose(host,sample,rate,1000000,false,2,0,2)=="encoding");
            host.sendUs=host.sent*(1000000/rate+500);
            host.peakSendUs=1000000/rate+500;
            host.outputQueueUs=host.sent*(1000000/rate+2000);
            check(addi::diagnose(host,sample,rate,1000000,false,2,0,2)=="transport");
            sample.queueFrames=5;sample.inputWaitUs=55000;
            check(addi::diagnose(host,sample,rate,1000000,false,2,0,2)=="decoding");
            sample.windowUs=2000000;check(cause()=="unknown");
        }
        check(!readAck().renderRoundTripUs(5000010000ULL) && !readAck().renderRoundTripUs(42));
        addi::put(ack,40,1000001,4);
        rejects(readAck);
        addi::put(ack,40,3000,4);addi::put(ack,28,4,4);
        rejects(readAck);
        addi::put(extended,28,0,4);addi::put(extended,16,10000,4);
        rejects([&]{addi::readWifiFeedback(extendedHeader,extended,53,1,true);});
        rejects([&]{addi::readWifiFeedback(feedbackHeader,feedback,53,2);});
        rejects([&]{addi::readWifiFeedback(feedbackHeader,feedback,54,1);});
        rejects([&]{addi::readWifiFeedback(feedbackHeader,std::span(feedback).first(8),53,1);});
        addi::put(feedback,0,240001,4);
        rejects([&]{addi::readWifiFeedback(feedbackHeader,feedback,53,1);});
        const std::vector<unsigned char> accessUnit={
            0,0,0,1,64,1,8, 0,0,1,66,1,7, 0,0,0,1,68,1,6, 0,0,1,38,1,5
        };
        auto hevc=addi::readHevcAnnexB(accessUnit);
        check(hevc.annexB&&hevc.randomAccess&&hevc.configuration().size()==21);
        check(!addi::readHevcAnnexB(std::span(accessUnit).subspan(1,2)).annexB);
        check(addi::readHevcAnnexB(std::span(accessUnit).first(15)).configuration().empty());
        std::array<std::uint8_t,16> modeRequest{};
        addi::put(modeRequest,0,3200,4);addi::put(modeRequest,4,2136,4);
        for(unsigned scale:{1u,2u,4u})for(unsigned fps:{60u,90u,120u}){
            addi::put(modeRequest,8,scale,4);addi::put(modeRequest,12,fps,4);
            auto mode=addi::requestedMode(modeRequest);check(mode.width==(3200/scale)&&mode.height==((2136/scale)&~1u)&&mode.fps==fps);
        }
        addi::put(modeRequest,0,2560,4);addi::put(modeRequest,4,1600,4);check(addi::requestedMode(modeRequest).height==400);
        addi::put(modeRequest,8,0,4);rejects([&]{addi::requestedMode(modeRequest);});addi::put(modeRequest,8,1,4);
        for(auto rate:addi::streamRates){
            addi::put(modeRequest,12,rate,4);
            check(addi::requestedMode(modeRequest).fps==rate);
            check(addi::monitorRate(rate)>=60 && addi::monitorRate(rate)%rate==0);
            addi::FrameTimeline timeline(rate);
            check(timeline.take(0)==0);
        }
        check(addi::streamSize(2404,1080,85)==std::pair{2042u,918u});
        check(addi::streamSize(2404,1080,67)==std::pair{1610u,722u});
        check(addi::streamSize(3200,2136,75)==std::pair{2400u,1602u});
        check(addi::streamSize(3200,2136,2160)==std::pair{3840u,2160u});
        check(addi::panelLimit(1ull<<62)==144&&addi::panelLimit(1ull<<63)==165);
        for(auto item:addi::resolutions)check(addi::resolutionId(item.key)==item.id);
        addi::put(modeRequest,12,0,4);rejects([&]{addi::requestedMode(modeRequest);});
        addi::put(modeRequest,12,143,4);rejects([&]{addi::requestedMode(modeRequest);});addi::put(modeRequest,12,120,4);
        addi::put(modeRequest,0,0xffffffff,4);rejects([&]{addi::requestedMode(modeRequest);});
        rejects([&]{addi::requestedMode(std::span(modeRequest).first(12));});
        addi::Header h{addi::Type::touch,12,0x1122334455667788,1,3,123456};
        auto bytes=addi::encode(h);
        check(bytes[0]=='A'&&bytes[1]=='D'&&bytes[2]=='I'&&bytes[3]=='1');
        auto decoded=addi::decode(bytes); check(decoded.session==h.session&&decoded.timestamp_us==123456);
        for(std::size_t n=0;n<addi::header_size;++n) rejects([&]{addi::decode(std::span(bytes).first(n));});
        auto bad=bytes; bad[4]=2; rejects([&]{addi::decode(bad);});
        bad=bytes; bad[12]=1; rejects([&]{addi::decode(bad);});
        bad=bytes; addi::put(bad,8,addi::max_payload+1,4); rejects([&]{addi::decode(bad);});
        bad=bytes; bad[6]=12; rejects([&]{addi::decode(bad);});
        auto stop=addi::decode(addi::encode({addi::Type::stop,0,h.session,2,1,0}));
        check(stop.type==addi::Type::stop&&stop.payload_size==0&&stop.session==h.session);
        check(addi::normalize(1600,1068,0,0,3200,2136,0).x==0.5);
        check(addi::normalize(100,50,100,50,200,100,1).y==1);
        check(addi::normalize(100,50,100,50,200,100,2).x==1);
        check(addi::normalize(100,50,100,50,200,100,3).x==1);
        check(addi::normalize(-10,500,0,0,100,100,0).y==1);
        rejects([]{addi::normalize(0,0,0,0,0,100,0);});
        rejects([]{addi::normalize(std::numeric_limits<double>::quiet_NaN(),0,0,0,100,100,0);});
        addi::Contacts contacts; contacts.reset(h.session,h.generation);
        std::vector<std::uint8_t> touch(12); addi::put(touch,0,1,2); touch[5]=1;
        contacts.accept(h,touch); check(contacts.any());
        rejects([&]{contacts.accept(h,touch);});
        ++h.sequence; rejects([&]{contacts.accept(h,touch);}); // duplicate down
        touch[5]=2; contacts.accept(h,touch);
        ++h.sequence; auto old=h; ++old.generation; rejects([&]{contacts.accept(old,touch);});
        auto truncated=touch; truncated.pop_back(); rejects([&]{contacts.accept(h,truncated);});
        touch[4]=10; rejects([&]{contacts.accept(h,touch);}); touch[4]=0;
        auto missing=h; missing.payload_size=4; std::array<std::uint8_t,4> empty{};
        rejects([&]{contacts.accept(missing,empty);});
        touch[5]=3; contacts.accept(h,touch); check(!contacts.any());
        ++h.sequence; touch[5]=1; contacts.accept(h,touch); contacts.cancel(); check(!contacts.any());
        // Ten simultaneous contacts; a malformed eleventh contact must leave state intact.
        contacts.reset(h.session,h.generation); h.sequence=1; h.payload_size=84;
        touch.assign(84,0); addi::put(touch,0,10,2);
        for(int i=0;i<10;++i){touch[4+i*8]=static_cast<std::uint8_t>(i);touch[5+i*8]=1;}
        contacts.accept(h,touch); check(contacts.any());
        ++h.sequence; touch[12]=0; rejects([&]{contacts.accept(h,touch);});
        touch[12]=1;
        check(addi::staleUsbControl({addi::Type::stop,0}));
        check(addi::staleUsbControl({addi::Type::stats,104,7}));
        check(addi::staleUsbControl({addi::Type::touch,84,7}));
        check(!addi::staleUsbControl({addi::Type::touch,85,7}));
        check(!addi::staleUsbControl({addi::Type::stats,105,7}));
        check(!addi::staleUsbControl({addi::Type::hello,48}));
        addi::PointerPress pointer;
        check(!pointer.needsDown(false,false)&&!pointer.pressed()); // Cancel before lift sends no mouse buttons.
        check(pointer.needsDown(true,false)&&pointer.needsDown(false,true));
        pointer.down();
        check(pointer.pressed()&&!pointer.needsDown(true,true));
        pointer.up();
        check(!pointer.pressed());
        addi::GestureGate muted;
        check(!muted.accept(true,1,4)); // Off queued, previous injector still exists.
        check(!muted.accept(false,1,4));
        check(!muted.accept(true,4,4)); // Tap while off.
        muted.switchOutput();
        check(!muted.accept(false,9,9)); // Lift after re-enabling cannot click.
        check(muted.accept(true,9,9));
        check(!muted.accept(false,9,17)); // Rapid off/on, same method.
        check(addi::touchRevision(0)==1&&addi::touchRevision(3)==1);
        check(addi::touchRevision(17)==5&&addi::touchRevision(0xffffffffu)==(1ull<<30));
        addi::GestureGate confirmed;
        confirmed.switchOutput(addi::touchRevision(1));
        check(!confirmed.accept(true,1,1)); // Late tap before first confirmation.
        check(!confirmed.accept(false,1,1));
        confirmed.cancel(1);
        check(confirmed.accept(true,1,1));
        confirmed.switchOutput(addi::touchRevision(9)); // Off/on coalesced on the video writer.
        check(!confirmed.accept(false,9,9));
        for(auto stale:{0u,1u,2u}){
            confirmed.cancel(stale);
            check(confirmed.awaiting());
            check(!confirmed.accept(true,9,9)&&!confirmed.accept(false,9,9));
        }
        check(!confirmed.accept(true,9,9)); // Old DOWN already on the wire, its UP discarded.
        confirmed.cancel(3);
        check(!confirmed.awaiting()&&confirmed.accept(true,9,9)&&confirmed.accept(false,9,9));
        confirmed.switchOutput(addi::touchRevision(15));
        confirmed.cancel(4);
        check(!confirmed.accept(true,15,19)); // A newer switch is already pending.
        confirmed.switchOutput(); // Legacy peer still waits for lift.
        check(!confirmed.accept(false,19,19)&&confirmed.accept(true,19,19));
        // Replay a delayed complete tap and an interrupted one on the same
        // session. Only the first fresh pair after the matching cancel passes.
        addi::TouchInput delayed(91,1);
        addi::GestureGate switched;
        switched.switchOutput(addi::touchRevision(9));
        unsigned serial=0;
        auto replay=[&](unsigned char phase,std::uint64_t revision=0){
            std::array<std::uint8_t,12> bytes{1,0,0,0,0,phase};
            auto packet=addi::decode(addi::encode({phase?addi::Type::touch:addi::Type::cancel,
                phase?12u:0u,91,++serial,1,revision}));
            delayed.accept(packet,std::span(bytes).first(packet.payload_size));
            if(packet.type==addi::Type::cancel)switched.cancel(packet.timestamp_us);
            return switched.accept(delayed.any(),9,9);
        };
        check(!replay(1)&&!replay(3));
        check(!replay(0,1)&&!replay(1));
        check(replay(0,3)&&!delayed.any());
        check(replay(1)&&replay(3));
        addi::GestureGate gate;
        check(gate.accept(true));
        gate.switchOutput();
        check(!gate.accept(true));
        gate.switchOutput();
        check(!gate.accept(true));
        check(!gate.accept(false));
        check(gate.accept(true));
        check(gate.accept(false));
        gate.switchOutput();
        check(gate.accept(true));
        addi::TouchInput input(h.session,h.generation);
        addi::put(touch,6,65535,2);addi::put(touch,8,32768,2);
        auto ioctl=input.accept(h,touch);
        check(input.any()&&ioctl.count==10&&ioctl.version==1&&ioctl.sequence==h.sequence&&ioctl.generation==h.generation);
        check(ioctl.contacts[0].id==0&&ioctl.contacts[0].phase==1&&ioctl.contacts[0].x==65535&&ioctl.contacts[0].y==32768);
        for(unsigned i=0;i<10;++i)check(ioctl.contacts[i].id==i&&ioctl.contacts[i].reserved==0);
        auto heartbeat=addi::Header{addi::Type::heartbeat,0,h.session,h.sequence+1,h.generation,0};
        auto stale=heartbeat;++stale.session;
        rejects([&]{input.accept(stale,{});});
        input.accept(heartbeat,{});
        check(input.any());
        rejects([&]{input.accept(heartbeat,{});});
        auto cancel=heartbeat;cancel.type=addi::Type::cancel;++cancel.sequence;
        auto malformed=cancel;malformed.payload_size=1;
        rejects([&]{input.accept(malformed,std::span(touch).first(1));});
        check(input.any());
        input.accept(cancel,{});
        check(!input.any());
        auto next=h;next.sequence=cancel.sequence+1;
        touch[5]=2;
        rejects([&]{input.accept(next,touch);});
        touch[5]=1;
        input.accept(next,touch);
        check(input.any());
        ++next.sequence;
        for(unsigned i=0;i<10;++i)touch[5+i*8]=3;
        input.accept(next,touch);
        check(!input.any());
        std::cout << checks << " protocol and touch checks passed\n";
        return 0;
    } catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
