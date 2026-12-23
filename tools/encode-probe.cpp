// Headless throughput/phase measurements using generated GPU input, no capture or USB.
#include "../windows/host/encoder.hpp"
#include "../windows/common/quality.hpp"
#include "../windows/common/frame_timeline.hpp"
#include "../windows/host/pacing.hpp"
#include "../windows/common/latest_frame.hpp"
#include <dxgi1_2.h>
#include <fstream>
#include <iostream>
#include <iomanip>
#include <memory>
#include <optional>
#include <semaphore>
using Microsoft::WRL::ComPtr;

// Stall the sender with all encoder slots occupied. A single white update
// arrives, optionally superseded by gray, then capture stays silent. Decode
// the resulting Annex B file to verify the last image, including its repeat.
static void overloadCheck(addi::Encoder& encoder,ID3D11Device& device,ID3D11DeviceContext& context,
                          UINT fps,const std::string& path,bool replace){
    struct Frame {
        ComPtr<ID3D11Texture2D> pixels;
        explicit operator bool() const {return pixels.Get()!=nullptr;}
        void Close(){pixels.Reset();}
    };
    auto solid=[&](float level){
        D3D11_TEXTURE2D_DESC desc{};encoder.texture()->GetDesc(&desc);
        Frame frame{};
        ComPtr<ID3D11RenderTargetView> view;
        if(FAILED(device.CreateTexture2D(&desc,nullptr,&frame.pixels))||
           FAILED(device.CreateRenderTargetView(frame.pixels.Get(),nullptr,&view)))
            throw std::runtime_error("Test texture creation failed");
        float color[]{level,level,level,1.f};
        context.ClearRenderTargetView(view.Get(),color);
        return frame;
    };
    struct Sender {
        std::binary_semaphore entered{0},resume{0};
        std::ofstream output;
        unsigned frames=0;
    };
    auto sender=std::make_shared<Sender>();
    sender->output.exceptions(std::ios::failbit|std::ios::badbit);
    sender->output.open(path,std::ios::binary);
    encoder.startOutput([sender](addi::Encoder::Output&& frame){
        if(!sender->frames){
            sender->entered.release();
            if(!sender->resume.try_acquire_for(std::chrono::seconds(5)))throw std::runtime_error("Sender stalled");
        }
        sender->output.write(reinterpret_cast<const char*>(frame.bytes.data()),frame.bytes.size());
        ++sender->frames;
    });
    unsigned slot=0;
    auto submit=[&](ID3D11Texture2D* pixels){
        bool first=slot==0;
        return encoder.submit(pixels,UINT64(slot++)*1000000/fps,first,pixels!=nullptr);
    };
    if(!submit(solid(0).pixels.Get())||!sender->entered.try_acquire_for(std::chrono::seconds(5)))
        throw std::runtime_error("Sender did not start");
    for(unsigned i=0;i<encoder.capacity();++i)
        if(!submit(nullptr))throw std::runtime_error("Could not fill all slots");
    addi::LatestFrame<Frame> capture;
    capture.publish(solid(1));
    auto rejected=capture.take();
    if(submit(rejected.pixels.Get()))throw std::runtime_error("Expected encoder saturation");
    capture.retryUnlessSuperseded(rejected);
    if(replace)capture.publish(solid(0.5f));
    sender->resume.release();
    auto finalFrame=capture.take();
    if(!finalFrame||!encoder.waitForSpace(std::chrono::seconds(5))||!submit(finalFrame.pixels.Get())||
       !encoder.waitForSpace(std::chrono::seconds(5))||!submit(nullptr))
        throw std::runtime_error("Final image or its repeat was lost");
    encoder.finish();
    sender->output.close();
    if(sender->frames!=encoder.capacity()+3)throw std::runtime_error("Missing encoded output");
    std::cout<<"frames="<<sender->frames<<" saturated_slots="<<encoder.capacity()
             <<" retries="<<capture.retryCount()<<" expected_final="<<(replace?"gray":"white")<<std::endl;
}
int main(int argc,char** argv){
    try {
        std::string overloadPath;bool replace=false,usbQueue=false;
        std::optional<UINT> sendDelayUs;
        UINT width=3200,height=2136,count=360,fps=120,gopSeconds=0;bool asynchronous=false,pipeline=false,fast=false,singlePass=false,detail=false;std::string quality="balanced";
        for(int i=1;i<argc;++i){std::string arg=argv[i];
            if(arg=="--width"&&i+1<argc)width=std::stoul(argv[++i]);
            else if(arg=="--height"&&i+1<argc)height=std::stoul(argv[++i]);
            else if(arg=="--frames"&&i+1<argc)count=std::stoul(argv[++i]);
            else if(arg=="--fps"&&i+1<argc)fps=std::stoul(argv[++i]);
            else if(arg=="--gop-seconds"&&i+1<argc)gopSeconds=std::stoul(argv[++i]);
            else if(arg=="--detail")detail=true;
            else if(arg=="--async")asynchronous=true;
            else if(arg=="--pipeline"){pipeline=true;asynchronous=true;}
            else if(arg=="--usb-queue")usbQueue=true;
            else if(arg=="--send-delay-us"&&i+1<argc)sendDelayUs=std::stoul(argv[++i]);
            else if((arg=="--overload"||arg=="--overload-replace")&&i+1<argc){
                overloadPath=argv[++i];replace=arg=="--overload-replace";asynchronous=true;
            }
            else if(arg=="--fast")fast=true;
            else if(arg=="--single-pass")singlePass=true;
            else if(arg=="--quality"&&i+1<argc)quality=argv[++i];
            else throw std::runtime_error("Usage: addi-encode-probe [--width N] [--height N] [--frames N] [--fps 30|40|45|60|72|90|120|144|165] [--quality wireless|balanced|high|maximum] [--async | --pipeline | --overload file.hevc | --overload-replace file.hevc] [--usb-queue] [--send-delay-us 0..100000] [--fast | --single-pass] [--detail] [--gop-seconds 0|2]");
        }
        if(width<256||width>8192||height<256||height>8192||(width&1)||(height&1)||count<120||count>36000)
            throw std::runtime_error("Invalid benchmark dimensions or frame count");
        if(!addi::validRate(fps)||(gopSeconds!=0&&gopSeconds!=2))throw std::runtime_error("Invalid benchmark FPS or GOP (0=infinite, 2=legacy)");
        if(usbQueue && !pipeline && overloadPath.empty())throw std::runtime_error("USB queue requires pipeline or overload mode");
        if(sendDelayUs && (!pipeline || !overloadPath.empty() || *sendDelayUs>100000))
            throw std::runtime_error("Sender simulation requires --pipeline and a delay of 0..100000 us");
        if((detail||gopSeconds)&&!pipeline)throw std::runtime_error("Detail and GOP comparisons require --pipeline");
        ComPtr<IDXGIFactory1> factory;if(FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))))throw std::runtime_error("DXGI factory failed");
        ComPtr<IDXGIAdapter1> gpu;
        for(UINT i=0;;++i){ComPtr<IDXGIAdapter1> candidate;if(factory->EnumAdapters1(i,&candidate)==DXGI_ERROR_NOT_FOUND)break;
            DXGI_ADAPTER_DESC1 desc{};candidate->GetDesc1(&desc);if(desc.VendorId==0x10de){gpu=candidate;break;}}
        if(!gpu)throw std::runtime_error("NVIDIA adapter missing");
        ComPtr<ID3D11Device> device;ComPtr<ID3D11DeviceContext> context;
        if(FAILED(D3D11CreateDevice(gpu.Get(),D3D_DRIVER_TYPE_UNKNOWN,nullptr,D3D11_CREATE_DEVICE_BGRA_SUPPORT,nullptr,0,D3D11_SDK_VERSION,&device,nullptr,&context)))
            throw std::runtime_error("D3D device failed");
        addi::Encoder encoder(device.Get(),width,height,fps,asynchronous,fast,singlePass,addi::qualityBitrate(quality,width),gopSeconds?gopSeconds*fps:NVENC_INFINITE_GOPLENGTH);
        if(usbQueue)encoder.limitUsbQueue();
        if(!overloadPath.empty()){
            overloadCheck(encoder,*device.Get(),*context.Get(),fps,overloadPath,replace);
            return 0;
        }
        ComPtr<ID3D11RenderTargetView> target;if(FAILED(device->CreateRenderTargetView(encoder.texture(),nullptr,&target)))throw std::runtime_error("Render target failed");
        ComPtr<ID3D11Texture2D> background;ComPtr<ID3D11DeviceContext1> drawing;
        if(detail){
            // Deterministic generated detail plus a moving block. No captured pixels.
            std::vector<UINT> pixels(size_t(width)*height);
            for(UINT y=0;y<height;++y)for(UINT x=0;x<width;++x){
                UINT v=((x/3)^(y/3))&1?190:45;
                pixels[size_t(y)*width+x]=0xff000000u|(v<<16)|(((x*17+y*5)%180+30)<<8)|v;
            }
            D3D11_TEXTURE2D_DESC desc{};encoder.texture()->GetDesc(&desc);desc.BindFlags=0;
            D3D11_SUBRESOURCE_DATA data{pixels.data(),width*4,0};
            if(FAILED(device->CreateTexture2D(&desc,&data,&background))||FAILED(context.As(&drawing)))throw std::runtime_error("Generated detail setup failed");
        }
        using Clock=std::chrono::steady_clock;auto start=Clock::now();addi::Encoder::Timings total;UINT64 bytes=0;
        struct Results {UINT completed=0,keyframes=0,interframes=0;double keyQp=0,interQp=0,latencyMs=0;Clock::time_point start,end;addi::Encoder::Timings total;UINT64 bytes=0;};
        auto results=std::make_shared<Results>();
        auto sender=sendDelayUs ? std::make_shared<FramePacer>() : nullptr;
        if(pipeline)encoder.startOutput([results,sender,sendDelayUs](addi::Encoder::Output&& out){
            UINT index=results->completed++;
            if(out.keyframe){++results->keyframes;results->keyQp+=out.averageQp;}
            else{++results->interframes;results->interQp+=out.averageQp;}
            if(index>=60){auto t=out.timings;auto& sum=results->total;sum.copyMs+=t.copyMs;sum.mapMs+=t.mapMs;sum.submitMs+=t.submitMs;
                sum.outputQueueMs+=t.outputQueueMs;sum.waitMs+=t.waitMs;sum.lockMs+=t.lockMs;sum.readMs+=t.readMs;sum.unmapMs+=t.unmapMs;results->bytes+=out.bytes.size();results->latencyMs+=out.latencyMs;}
            if(sender)sender->waitUntil(Clock::now()+std::chrono::microseconds(*sendDelayUs));
            // Time complete output intervals and exclude the final EOS flush.
            results->end=Clock::now();
            if(index==59)results->start=results->end;
        });
        // With a simulated sender, use the live slot grid and reject raw
        // submissions under pressure. Still measure exactly count outputs.
        std::optional<FramePacer> pacer;
        if(sendDelayUs)pacer.emplace();
        addi::FrameTimeline timeline(fps);
        auto origin=Clock::now();
        UINT rejected=0;
        for(UINT i=0;i<count+60;){
            UINT64 pts=UINT64(i)*1000000/fps;
            if(pacer){
                pacer->waitUntil(origin+std::chrono::nanoseconds(timeline.deadlineNs()));
                pts=timeline.take(std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now()-origin).count());
            }
            if(i==60)start=Clock::now();
            float color[]={0.03f+float(i%120)/600,0.08f,0.12f,1};context->ClearRenderTargetView(target.Get(),color);
            if(detail){
                context->CopyResource(encoder.texture(),background.Get());
                LONG x=(i*7)%(width-120),y=(i*3)%(height-80);D3D11_RECT rect{x,y,x+120,y+80};
                drawing->ClearView(target.Get(),color,&rect,1);
            }
            if(pipeline){
                if(!pacer&&!encoder.waitForSpace(std::chrono::seconds(5)))throw std::runtime_error("Encoder pipeline stalled");
                if(!encoder.submit(nullptr,pts,i==0,true)){
                    if(!pacer)throw std::runtime_error("Encoder rejected a free slot");
                    ++rejected;
                    continue;
                }
                ++i;
                continue;
            }
            auto data=encoder.encode(nullptr,pts,i==0);
            if(i>=60){auto t=encoder.timings;total.copyMs+=t.copyMs;total.mapMs+=t.mapMs;total.submitMs+=t.submitMs;total.waitMs+=t.waitMs;total.lockMs+=t.lockMs;total.readMs+=t.readMs;total.unmapMs+=t.unmapMs;bytes+=data.size();}
            ++i;
        }
        if(pipeline){encoder.finish();if(results->completed!=count+60)throw std::runtime_error("Missing encoder outputs");start=results->start;total=results->total;bytes=results->bytes;}
        double elapsed=std::chrono::duration<double>((pipeline?results->end:Clock::now())-start).count();
        std::cout<<std::fixed<<std::setprecision(4)<<"{\"async\":"<<(asynchronous?"true":"false")<<",\"pipeline\":"<<(pipeline?"true":"false")<<",\"fastPreset\":"<<(fast?"true":"false")<<",\"multiPass\":"<<encoder.multiPass()<<",\"width\":"<<width<<",\"height\":"<<height<<",\"frames\":"<<count
            <<",\"quality\":\""<<quality<<"\",\"bitrateMbps\":"<<encoder.bitrate()/1000000
            <<",\"targetFps\":"<<fps<<",\"gopSeconds\":"<<gopSeconds<<",\"generatedDetail\":"<<(detail?"true":"false");
        if(sendDelayUs)std::cout<<",\"sendDelayUs\":"<<*sendDelayUs<<",\"rejectedIncludingWarmup\":"<<rejected;
        if(pipeline)std::cout<<",\"slots\":"<<encoder.capacity()<<",\"outputQueueMs\":"<<total.outputQueueMs/count
            <<",\"keyframesIncludingWarmup\":"<<results->keyframes<<",\"meanKeyframeQp\":"<<results->keyQp/std::max(1u,results->keyframes)
            <<",\"meanInterQp\":"<<results->interQp/std::max(1u,results->interframes)<<",\"meanPipelineLatencyMs\":"<<results->latencyMs/count;
        std::cout<<",\"elapsedSeconds\":"<<elapsed<<",\"fps\":"<<count/elapsed<<",\"copyMs\":"<<total.copyMs/count
            <<",\"mapMs\":"<<total.mapMs/count<<",\"submitMs\":"<<total.submitMs/count<<",\"waitMs\":"<<total.waitMs/count<<",\"lockMs\":"<<total.lockMs/count
            <<",\"readMs\":"<<total.readMs/count<<",\"unmapMs\":"<<total.unmapMs/count<<",\"encodedBytes\":"<<bytes<<"}"<<std::endl;
        return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
