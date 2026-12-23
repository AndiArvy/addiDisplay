#pragma once
#include "mf-encoder.hpp"
#include <variant>
#include <string_view>

namespace addi {
class StreamEncoder {
    std::variant<std::unique_ptr<Encoder>,std::unique_ptr<MfEncoder>> encoder_;
    template<class Call> decltype(auto) use(Call&& call){
        return std::visit([&](auto& encoder)->decltype(auto){return call(*encoder);},encoder_);
    }
public:
    Microsoft::WRL::ComPtr<ID3D11Device> device;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> context;
    std::string backend;
    std::string_view preset;
    std::string fallback;
    int multiPass=0;

    StreamEncoder(UINT width,UINT height,UINT fps,UINT bitrate,bool wireless,std::string_view preferred,bool directUsb=false){
        using Microsoft::WRL::ComPtr;
        ComPtr<IDXGIFactory1> factory;
        if(FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))))throw std::runtime_error("Cannot enumerate Windows graphics adapters");
        struct Backend {const char* key;UINT vendor;const char* label;};
        constexpr Backend backends[]={{"nvenc",0x10de,"NVENC"},{"intel",0x8086,"Intel"},{"amd",0x1002,"AMD"}};
        const bool fastPreset=preferred=="nvenc-p1" || (preferred!="nvenc-p3" && fps>=120);
        const bool explicitPreset=preferred=="nvenc-p1" || preferred=="nvenc-p3";
        const auto requestedBackend=explicitPreset ? std::string_view("nvenc") : preferred;
        auto recordFailure=[&](std::string_view backendName,std::string_view detail){
            if(!fallback.empty())fallback+=' ';
            fallback+=backendName;
            fallback+=": ";
            fallback+=detail;
            if(fallback.back()!='.')fallback+='.';
        };
        for(const auto& candidate:backends){
            if(requestedBackend!="auto"&&requestedBackend!=candidate.key)continue;
            const bool nvenc=candidate.vendor==0x10de;
            const std::string label=nvenc ? (fastPreset ? "NVENC P1" : "NVENC P3") : candidate.label;
            bool found=false;
            for(UINT index=0;;++index){
                ComPtr<IDXGIAdapter1> adapter;
                auto status=factory->EnumAdapters1(index,&adapter);
                if(status==DXGI_ERROR_NOT_FOUND)break;
                if(FAILED(status))throw std::runtime_error("Cannot read Windows graphics adapter");
                DXGI_ADAPTER_DESC1 description{};
                if(FAILED(adapter->GetDesc1(&description))||description.VendorId!=candidate.vendor||
                    (description.Flags&DXGI_ADAPTER_FLAG_SOFTWARE))continue;
                found=true;
                try{
                    UINT flags=D3D11_CREATE_DEVICE_BGRA_SUPPORT;
                    if(!nvenc)flags|=D3D11_CREATE_DEVICE_VIDEO_SUPPORT;
                    if(FAILED(D3D11CreateDevice(adapter.Get(),D3D_DRIVER_TYPE_UNKNOWN,nullptr,flags,
                        nullptr,0,D3D11_SDK_VERSION,device.ReleaseAndGetAddressOf(),nullptr,context.ReleaseAndGetAddressOf())))
                        throw std::runtime_error("Cannot open the D3D11 graphics device");
                    if(nvenc){
                        auto encoder=std::make_unique<Encoder>(device.Get(),width,height,fps,true,fastPreset,wireless,bitrate);
                        if(directUsb)encoder->limitUsbQueue();
                        preset=fastPreset ? "P1" : "P3";
                        multiPass=encoder->multiPass();
                        encoder_=std::move(encoder);
                    }else encoder_=std::make_unique<MfEncoder>(device.Get(),description.AdapterLuid,width,height,fps,bitrate);
                    backend=candidate.label;
                    return;
                }catch(const std::exception& error){
                    recordFailure(label,error.what());
                }
            }
            if(!found)recordFailure(label,"adapter unavailable");
        }
        if(requestedBackend!="auto")
            throw std::runtime_error("The selected HEVC encoder could not start. Choose Auto or check the graphics driver and display mode. "+fallback);
        throw std::runtime_error("No hardware HEVC encoder could start this mode. Update the graphics driver or try a lower resolution or FPS. "+fallback);
    }
    ID3D11Texture2D* texture(){return use([](auto& encoder){return encoder.texture();});}
    UINT capacity(){return use([](auto& encoder){return encoder.capacity();});}
    UINT queued(){return use([](auto& encoder){return encoder.queued();});}
    UINT bitrate(){return use([](auto& encoder){return encoder.bitrate();});}
    bool setBitrate(UINT bitrate){return use([&](auto& encoder){return encoder.setBitrate(bitrate);});}
    std::vector<unsigned char> configuration(){return use([](auto& encoder){return encoder.configuration();});}
    void startOutput(std::function<void(Encoder::Output&&)> handler){use([&](auto& encoder){encoder.startOutput(std::move(handler));});}
    void check(){use([](auto& encoder){encoder.check();});}
    bool submit(ID3D11Texture2D* source,UINT64 timestamp,bool first,bool fresh){
        return use([&](auto& encoder){return encoder.submit(source,timestamp,first,fresh);});
    }
    void finish(){use([](auto& encoder){encoder.finish();});}
};
}
