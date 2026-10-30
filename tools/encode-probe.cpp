// Headless throughput/phase measurements using generated GPU input, no capture or USB.
#include "../windows/host/encoder.hpp"
#include "../windows/common/quality.hpp"
#include <dxgi1_2.h>
#include <iostream>
#include <iomanip>
#include <memory>
using Microsoft::WRL::ComPtr;
int main(int argc,char** argv){
    try {
        UINT width=3200,height=2136,count=360;bool asynchronous=false,pipeline=false,fast=false,singlePass=false;std::string quality="balanced";
        for(int i=1;i<argc;++i){std::string arg=argv[i];
            if(arg=="--width"&&i+1<argc)width=std::stoul(argv[++i]);
            else if(arg=="--height"&&i+1<argc)height=std::stoul(argv[++i]);
            else if(arg=="--frames"&&i+1<argc)count=std::stoul(argv[++i]);
            else if(arg=="--async")asynchronous=true;
            else if(arg=="--pipeline"){pipeline=true;asynchronous=true;}
            else if(arg=="--fast")fast=true;
            else if(arg=="--single-pass")singlePass=true;
            else if(arg=="--quality"&&i+1<argc)quality=argv[++i];
            else throw std::runtime_error("Usage: addi-encode-probe [--width N] [--height N] [--frames N] [--async | --pipeline] [--fast | --single-pass]");
        }
        if(width<256||width>8192||height<256||height>8192||(width&1)||(height&1)||count<120||count>36000)
            throw std::runtime_error("Invalid benchmark dimensions or frame count");
        ComPtr<IDXGIFactory1> factory;if(FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))))throw std::runtime_error("DXGI factory failed");
        ComPtr<IDXGIAdapter1> gpu;
        for(UINT i=0;;++i){ComPtr<IDXGIAdapter1> candidate;if(factory->EnumAdapters1(i,&candidate)==DXGI_ERROR_NOT_FOUND)break;
            DXGI_ADAPTER_DESC1 desc{};candidate->GetDesc1(&desc);if(desc.VendorId==0x10de){gpu=candidate;break;}}
        if(!gpu)throw std::runtime_error("NVIDIA adapter missing");
        ComPtr<ID3D11Device> device;ComPtr<ID3D11DeviceContext> context;
        if(FAILED(D3D11CreateDevice(gpu.Get(),D3D_DRIVER_TYPE_UNKNOWN,nullptr,D3D11_CREATE_DEVICE_BGRA_SUPPORT,nullptr,0,D3D11_SDK_VERSION,&device,nullptr,&context)))
            throw std::runtime_error("D3D device failed");
        addi::Encoder encoder(device.Get(),width,height,120,asynchronous,fast,singlePass,addi::qualityBitrate(quality,width));
        ComPtr<ID3D11RenderTargetView> target;if(FAILED(device->CreateRenderTargetView(encoder.texture(),nullptr,&target)))throw std::runtime_error("Render target failed");
        using Clock=std::chrono::steady_clock;auto start=Clock::now();addi::Encoder::Timings total;UINT64 bytes=0;
        struct Results {UINT completed=0;Clock::time_point start;addi::Encoder::Timings total;UINT64 bytes=0;};
        auto results=std::make_shared<Results>();
        if(pipeline)encoder.startOutput([results](addi::Encoder::Output&& out){
            UINT index=results->completed++;if(index==60)results->start=Clock::now();
            if(index>=60){auto t=out.timings;auto& sum=results->total;sum.copyMs+=t.copyMs;sum.mapMs+=t.mapMs;sum.submitMs+=t.submitMs;
                sum.waitMs+=t.waitMs;sum.lockMs+=t.lockMs;sum.readMs+=t.readMs;sum.unmapMs+=t.unmapMs;results->bytes+=out.bytes.size();}
        });
        for(UINT i=0;i<count+60;++i){
            if(i==60)start=Clock::now();
            float color[]={0.03f+float(i%120)/600,0.08f,0.12f,1};context->ClearRenderTargetView(target.Get(),color);
            if(pipeline){
                if(!encoder.waitForSpace(std::chrono::seconds(5))||!encoder.submit(nullptr,UINT64(i)*8333,i==0,true))throw std::runtime_error("Encoder pipeline stalled");
                continue;
            }
            auto data=encoder.encode(nullptr,UINT64(i)*8333,i==0);
            if(i>=60){auto t=encoder.timings;total.copyMs+=t.copyMs;total.mapMs+=t.mapMs;total.submitMs+=t.submitMs;total.waitMs+=t.waitMs;total.lockMs+=t.lockMs;total.readMs+=t.readMs;total.unmapMs+=t.unmapMs;bytes+=data.size();}
        }
        if(pipeline){encoder.finish();if(results->completed!=count+60)throw std::runtime_error("Missing encoder outputs");start=results->start;total=results->total;bytes=results->bytes;}
        double elapsed=std::chrono::duration<double>(Clock::now()-start).count();
        std::cout<<std::fixed<<std::setprecision(4)<<"{\"async\":"<<(asynchronous?"true":"false")<<",\"pipeline\":"<<(pipeline?"true":"false")<<",\"fastPreset\":"<<(fast?"true":"false")<<",\"multiPass\":"<<encoder.multiPass()<<",\"width\":"<<width<<",\"height\":"<<height<<",\"frames\":"<<count
            <<",\"quality\":\""<<quality<<"\",\"bitrateMbps\":"<<encoder.bitrate()/1000000
            <<",\"elapsedSeconds\":"<<elapsed<<",\"fps\":"<<count/elapsed<<",\"copyMs\":"<<total.copyMs/count
            <<",\"mapMs\":"<<total.mapMs/count<<",\"submitMs\":"<<total.submitMs/count<<",\"waitMs\":"<<total.waitMs/count<<",\"lockMs\":"<<total.lockMs/count
            <<",\"readMs\":"<<total.readMs/count<<",\"unmapMs\":"<<total.unmapMs/count<<",\"encodedBytes\":"<<bytes<<"}"<<std::endl;
        return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
