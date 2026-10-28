#pragma once
#include <windows.h>
#include <d3d11.h>
#include <wrl/client.h>
#include <nvEncodeAPI.h>
#include <vector>
#include <stdexcept>
#include <string>

namespace addi {
inline void nvcheck(NVENCSTATUS status,const char* where) {
    if(status!=NV_ENC_SUCCESS)throw std::runtime_error(std::string(where)+": NVENC status "+std::to_string(status));
}
class Encoder {
    HMODULE module_=nullptr;
    NV_ENCODE_API_FUNCTION_LIST api_{};
    void* session_=nullptr;
    NV_ENC_REGISTERED_PTR registered_=nullptr;
    NV_ENC_OUTPUT_PTR output_=nullptr;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> texture_;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> context_;
    UINT width_,height_,fps_;
public:
    Encoder(ID3D11Device* device,UINT width,UINT height,UINT fps):width_(width),height_(height),fps_(fps) {
        try {
            module_=LoadLibraryW(L"nvEncodeAPI64.dll");
            if(!module_)throw std::runtime_error("NVENC DLL unavailable");
            auto create=reinterpret_cast<NVENCSTATUS(NVENCAPI*)(NV_ENCODE_API_FUNCTION_LIST*)>(GetProcAddress(module_,"NvEncodeAPICreateInstance"));
            if(!create)throw std::runtime_error("NVENC entry point unavailable");
            api_.version=NV_ENCODE_API_FUNCTION_LIST_VER;nvcheck(create(&api_),"Create API");
            NV_ENC_OPEN_ENCODE_SESSION_EX_PARAMS open{};open.version=NV_ENC_OPEN_ENCODE_SESSION_EX_PARAMS_VER;
            open.device=device;open.deviceType=NV_ENC_DEVICE_TYPE_DIRECTX;open.apiVersion=NVENCAPI_VERSION;
            nvcheck(api_.nvEncOpenEncodeSessionEx(&open,&session_),"Open session");
            NV_ENC_PRESET_CONFIG preset{};preset.version=NV_ENC_PRESET_CONFIG_VER;preset.presetCfg.version=NV_ENC_CONFIG_VER;
            nvcheck(api_.nvEncGetEncodePresetConfigEx(session_,NV_ENC_CODEC_HEVC_GUID,NV_ENC_PRESET_P3_GUID,
                NV_ENC_TUNING_INFO_ULTRA_LOW_LATENCY,&preset),"HEVC preset");
            auto config=preset.presetCfg;
            config.profileGUID=NV_ENC_HEVC_PROFILE_MAIN_GUID;config.gopLength=fps*2;config.frameIntervalP=1;
            config.rcParams.rateControlMode=NV_ENC_PARAMS_RC_CBR;
            config.rcParams.averageBitRate=(width>2000?40000000:24000000);
            config.rcParams.maxBitRate=config.rcParams.averageBitRate;
            config.rcParams.vbvBufferSize=config.rcParams.averageBitRate/fps;
            config.rcParams.vbvInitialDelay=config.rcParams.vbvBufferSize;
            config.rcParams.enableLookahead=0;
            config.encodeCodecConfig.hevcConfig.repeatSPSPPS=1;
            config.encodeCodecConfig.hevcConfig.idrPeriod=config.gopLength;
            NV_ENC_INITIALIZE_PARAMS init{};init.version=NV_ENC_INITIALIZE_PARAMS_VER;
            init.encodeGUID=NV_ENC_CODEC_HEVC_GUID;init.presetGUID=NV_ENC_PRESET_P3_GUID;
            init.encodeWidth=width;init.encodeHeight=height;init.darWidth=width;init.darHeight=height;
            init.frameRateNum=fps;init.frameRateDen=1;init.enablePTD=1;init.encodeConfig=&config;
            init.tuningInfo=NV_ENC_TUNING_INFO_ULTRA_LOW_LATENCY;
            init.maxEncodeWidth=width;init.maxEncodeHeight=height;
            nvcheck(api_.nvEncInitializeEncoder(session_,&init),"Initialize HEVC");
            D3D11_TEXTURE2D_DESC desc{};desc.Width=width;desc.Height=height;desc.MipLevels=1;desc.ArraySize=1;
            desc.Format=DXGI_FORMAT_B8G8R8A8_UNORM;desc.SampleDesc.Count=1;
            desc.Usage=D3D11_USAGE_DEFAULT;desc.BindFlags=D3D11_BIND_RENDER_TARGET;
            if(FAILED(device->CreateTexture2D(&desc,nullptr,&texture_)))throw std::runtime_error("Create encode texture failed");
            device->GetImmediateContext(&context_);
            NV_ENC_REGISTER_RESOURCE resource{};resource.version=NV_ENC_REGISTER_RESOURCE_VER;
            resource.resourceType=NV_ENC_INPUT_RESOURCE_TYPE_DIRECTX;resource.resourceToRegister=texture_.Get();
            resource.width=width;resource.height=height;resource.bufferFormat=NV_ENC_BUFFER_FORMAT_ARGB;
            resource.bufferUsage=NV_ENC_INPUT_IMAGE;
            nvcheck(api_.nvEncRegisterResource(session_,&resource),"Register texture");registered_=resource.registeredResource;
            NV_ENC_CREATE_BITSTREAM_BUFFER bits{};bits.version=NV_ENC_CREATE_BITSTREAM_BUFFER_VER;
            nvcheck(api_.nvEncCreateBitstreamBuffer(session_,&bits),"Create bitstream");output_=bits.bitstreamBuffer;
        } catch(...) { close();throw; }
    }
    Encoder(const Encoder&)=delete;
    Encoder& operator=(const Encoder&)=delete;
    ~Encoder(){close();}
    void close() noexcept {
        if(session_){
            if(output_)api_.nvEncDestroyBitstreamBuffer(session_,output_);
            if(registered_)api_.nvEncUnregisterResource(session_,registered_);
            api_.nvEncDestroyEncoder(session_);session_=nullptr;
        }
        output_=nullptr;registered_=nullptr;
        if(module_){FreeLibrary(module_);module_=nullptr;}
    }
    ID3D11Texture2D* texture() const{return texture_.Get();}
    std::vector<unsigned char> configuration() {
        std::vector<unsigned char> data(16384);UINT length=0;
        NV_ENC_SEQUENCE_PARAM_PAYLOAD payload{};payload.version=NV_ENC_SEQUENCE_PARAM_PAYLOAD_VER;
        payload.spsppsBuffer=data.data();payload.inBufferSize=static_cast<UINT>(data.size());payload.outSPSPPSPayloadSize=&length;
        nvcheck(api_.nvEncGetSequenceParams(session_,&payload),"Get HEVC headers");
        data.resize(length);return data;
    }
    std::vector<unsigned char> encode(ID3D11Texture2D* source,UINT64 timestamp,bool first) {
        if(source){
            D3D11_TEXTURE2D_DESC desc{};source->GetDesc(&desc);
            if(desc.Width!=width_||desc.Height!=height_||desc.Format!=DXGI_FORMAT_B8G8R8A8_UNORM)
                throw std::runtime_error("Capture dimensions/format changed; reconnect required");
            context_->CopyResource(texture_.Get(),source);
        }
        context_->Flush();
        NV_ENC_MAP_INPUT_RESOURCE map{};map.version=NV_ENC_MAP_INPUT_RESOURCE_VER;map.registeredResource=registered_;
        nvcheck(api_.nvEncMapInputResource(session_,&map),"Map texture");
        try {
            NV_ENC_PIC_PARAMS pic{};pic.version=NV_ENC_PIC_PARAMS_VER;pic.inputBuffer=map.mappedResource;
            pic.bufferFmt=map.mappedBufferFmt;pic.inputWidth=width_;pic.inputHeight=height_;pic.outputBitstream=output_;
            pic.pictureStruct=NV_ENC_PIC_STRUCT_FRAME;pic.inputTimeStamp=timestamp;
            if(first)pic.encodePicFlags=NV_ENC_PIC_FLAG_FORCEIDR|NV_ENC_PIC_FLAG_OUTPUT_SPSPPS;
            nvcheck(api_.nvEncEncodePicture(session_,&pic),"Encode frame");
            NV_ENC_LOCK_BITSTREAM lock{};lock.version=NV_ENC_LOCK_BITSTREAM_VER;lock.outputBitstream=output_;
            nvcheck(api_.nvEncLockBitstream(session_,&lock),"Lock bitstream");
            std::vector<unsigned char> result;
            try { auto* begin=static_cast<unsigned char*>(lock.bitstreamBufferPtr);result.assign(begin,begin+lock.bitstreamSizeInBytes); }
            catch(...) {api_.nvEncUnlockBitstream(session_,output_);throw;}
            nvcheck(api_.nvEncUnlockBitstream(session_,output_),"Unlock bitstream");
            nvcheck(api_.nvEncUnmapInputResource(session_,map.mappedResource),"Unmap texture");
            return result;
        } catch(...) {api_.nvEncUnmapInputResource(session_,map.mappedResource);throw;}
    }
};
}
