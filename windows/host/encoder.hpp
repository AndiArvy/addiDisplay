#pragma once
#include <windows.h>
#include <d3d11.h>
#include <d3d11_4.h>
#include <wrl/client.h>
#include <nvEncodeAPI.h>
#include <array>
#include <vector>
#include <deque>
#include <algorithm>
#include <stdexcept>
#include <string>
#include <chrono>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <functional>
#include <exception>

namespace addi {
inline void nvcheck(NVENCSTATUS status,const char* where) {
    if(status!=NV_ENC_SUCCESS)throw std::runtime_error(std::string(where)+": NVENC status "+std::to_string(status));
}
class Encoder {
    using Clock=std::chrono::steady_clock;
public:
    struct Timings {double copyMs=0,mapMs=0,submitMs=0,outputQueueMs=0,waitMs=0,lockMs=0,readMs=0,unmapMs=0;};
    struct Output {
        std::vector<unsigned char> bytes;
        UINT64 timestamp=0;
        bool keyframe=false;
        UINT averageQp=0;
        bool fresh=false;
        double submitMs=0,latencyMs=0;
        Timings timings;
    };
    Timings timings;
private:
    struct Slot {
        Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
        Microsoft::WRL::ComPtr<ID3D11Query> copied;
        NV_ENC_REGISTERED_PTR registered=nullptr;
        NV_ENC_INPUT_PTR mapped=nullptr;
        NV_ENC_OUTPUT_PTR output=nullptr;
        HANDLE event=nullptr;
        bool eventRegistered=false,occupied=false;
        UINT64 timestamp=0;
        bool fresh=false;
        UINT64 imageVersion=0;
        Clock::time_point submitted,submitEnd;
        Timings timings;
    };
    HMODULE module_=nullptr;
    NV_ENCODE_API_FUNCTION_LIST api_{};
    NV_ENC_CONFIG config_{};
    NV_ENC_INITIALIZE_PARAMS init_{};
    void* session_=nullptr;
    bool initialized_=false,asynchronous_=false,closing_=false;
    HANDLE eosEvent_=nullptr;
    bool eosRegistered_=false;
    UINT64 submittedCount_=0,imageVersion_=0;
    std::array<Slot,4> slots_;
    UINT slotCount_=1;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> latest_;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> context_;
    UINT width_,height_,fps_,bitrate_;
    int multiPass_=0;
    std::mutex mutex_;
    std::condition_variable ready_;
    std::deque<UINT> pending_;
    std::thread worker_;
    std::exception_ptr failure_;
    std::function<void(Output&&)> handler_;

    void submitSlot(Slot& slot,ID3D11Texture2D* source,UINT64 timestamp,bool first,bool fresh){
        slot.timings={};slot.submitted=Clock::now();auto mark=slot.submitted;
        auto lap=[&]{auto now=Clock::now();double ms=std::chrono::duration<double,std::milli>(now-mark).count();mark=now;return ms;};
        if(source){
            D3D11_TEXTURE2D_DESC desc{};source->GetDesc(&desc);
            if(desc.Width!=width_||desc.Height!=height_||desc.Format!=DXGI_FORMAT_B8G8R8A8_UNORM)
                throw std::runtime_error("Capture dimensions/format changed; reconnect required");
            context_->CopyResource(latest_.Get(),source);
        }
        // A free slot is already unmapped. Reuse its pixels only for an
        // unchanged desktop. Pattern draws and serial probes can write latest_
        // directly, without supplying a capture texture.
        if(source||fresh||first||!worker_.joinable())++imageVersion_;
        if(!imageVersion_||slot.imageVersion!=imageVersion_){
            context_->CopyResource(slot.texture.Get(),latest_.Get());
            context_->End(slot.copied.Get());context_->Flush();
            // Complete the GPU copy before the caller releases a WGC pool frame.
            // Only this submission thread uses the application's immediate context.
            while(true){
                auto hr=context_->GetData(slot.copied.Get(),nullptr,0,D3D11_ASYNC_GETDATA_DONOTFLUSH);
                if(hr==S_OK)break;
                if(FAILED(hr))throw std::runtime_error("Capture GPU copy failed");
                if(Clock::now()-slot.submitted>std::chrono::seconds(2))throw std::runtime_error("Capture GPU copy timed out");
                SwitchToThread();
            }
            slot.imageVersion=imageVersion_;
        }
        slot.timings.copyMs=lap();
        NV_ENC_MAP_INPUT_RESOURCE map{};map.version=NV_ENC_MAP_INPUT_RESOURCE_VER;map.registeredResource=slot.registered;
        nvcheck(api_.nvEncMapInputResource(session_,&map),"Map texture");slot.mapped=map.mappedResource;
        slot.timings.mapMs=lap();
        slot.timestamp=timestamp;slot.fresh=fresh;
        NV_ENC_PIC_PARAMS pic{};pic.version=NV_ENC_PIC_PARAMS_VER;pic.inputBuffer=slot.mapped;
        pic.bufferFmt=map.mappedBufferFmt;pic.inputWidth=width_;pic.inputHeight=height_;pic.outputBitstream=slot.output;
        pic.pictureStruct=NV_ENC_PIC_STRUCT_FRAME;pic.inputTimeStamp=timestamp;pic.inputDuration=1000000/fps_;
        pic.completionEvent=slot.event;
        if(first)pic.encodePicFlags=NV_ENC_PIC_FLAG_FORCEIDR|NV_ENC_PIC_FLAG_OUTPUT_SPSPPS;
        nvcheck(api_.nvEncEncodePicture(session_,&pic),"Encode frame");++submittedCount_;slot.timings.submitMs=lap();
        slot.submitEnd=mark;
    }
    Output readSlot(Slot& slot){
        auto mark=Clock::now();
        // The output worker also sends the previous frame. GPU execution can
        // overlap this interval, so it is not a hardware completion timestamp.
        slot.timings.outputQueueMs=std::chrono::duration<double,std::milli>(mark-slot.submitEnd).count();
        if(slot.event&&WaitForSingleObject(slot.event,5000)!=WAIT_OBJECT_0)throw std::runtime_error("Encoder completion timed out");
        auto now=Clock::now();slot.timings.waitMs=std::chrono::duration<double,std::milli>(now-mark).count();mark=now;
        NV_ENC_LOCK_BITSTREAM lock{};lock.version=NV_ENC_LOCK_BITSTREAM_VER;lock.outputBitstream=slot.output;
        // The event has signalled. NVIDIA recommends this flag combination for DirectX.
        lock.doNotWait=0;
        nvcheck(api_.nvEncLockBitstream(session_,&lock),"Lock bitstream");
        now=Clock::now();slot.timings.lockMs=std::chrono::duration<double,std::milli>(now-mark).count();mark=now;
        Output result;result.timestamp=slot.timestamp;result.fresh=slot.fresh;
        result.keyframe=lock.pictureType==NV_ENC_PIC_TYPE_IDR||lock.pictureType==NV_ENC_PIC_TYPE_I;
        result.averageQp=lock.frameAvgQP;
        try {
            auto* begin=static_cast<unsigned char*>(lock.bitstreamBufferPtr);result.bytes.assign(begin,begin+lock.bitstreamSizeInBytes);
        }catch(...){api_.nvEncUnlockBitstream(session_,slot.output);throw;}
        nvcheck(api_.nvEncUnlockBitstream(session_,slot.output),"Unlock bitstream");
        now=Clock::now();slot.timings.readMs=std::chrono::duration<double,std::milli>(now-mark).count();mark=now;
        nvcheck(api_.nvEncUnmapInputResource(session_,slot.mapped),"Unmap texture");slot.mapped=nullptr;
        now=Clock::now();slot.timings.unmapMs=std::chrono::duration<double,std::milli>(now-mark).count();
        result.timings=slot.timings;
        result.submitMs=slot.timings.copyMs+slot.timings.mapMs+slot.timings.submitMs;
        result.latencyMs=std::chrono::duration<double,std::milli>(now-slot.submitted).count();
        return result;
    }
    void outputLoop() noexcept {
        try {
            while(true){
                UINT index;
                {std::unique_lock lock(mutex_);ready_.wait(lock,[&]{return closing_||!pending_.empty();});
                    if(pending_.empty())return;index=pending_.front();pending_.pop_front();}
                auto result=readSlot(slots_[index]);
                {std::lock_guard lock(mutex_);slots_[index].occupied=false;}ready_.notify_all();
                handler_(std::move(result));
            }
        }catch(...){std::lock_guard lock(mutex_);failure_=std::current_exception();ready_.notify_all();}
    }
public:
    Encoder(ID3D11Device* device,UINT width,UINT height,UINT fps,bool asynchronous=false,bool fastPreset=false,bool singlePass=false,UINT bitrate=0,UINT gopLength=NVENC_INFINITE_GOPLENGTH)
        :asynchronous_(asynchronous),slotCount_(asynchronous?4:1),width_(width),height_(height),fps_(fps),bitrate_(bitrate?bitrate:(width>2000?40000000u:24000000u)){
        if(bitrate_<3000000u||bitrate_>120000000u)throw std::invalid_argument("Encoder bitrate must be between 3 and 120 Mbps");
        try {
            module_=LoadLibraryW(L"nvEncodeAPI64.dll");if(!module_)throw std::runtime_error("NVENC DLL unavailable");
            auto create=reinterpret_cast<NVENCSTATUS(NVENCAPI*)(NV_ENCODE_API_FUNCTION_LIST*)>(GetProcAddress(module_,"NvEncodeAPICreateInstance"));
            if(!create)throw std::runtime_error("NVENC entry point unavailable");
            api_.version=NV_ENCODE_API_FUNCTION_LIST_VER;nvcheck(create(&api_),"Create API");
            NV_ENC_OPEN_ENCODE_SESSION_EX_PARAMS open{};open.version=NV_ENC_OPEN_ENCODE_SESSION_EX_PARAMS_VER;
            open.device=device;open.deviceType=NV_ENC_DEVICE_TYPE_DIRECTX;open.apiVersion=NVENCAPI_VERSION;
            nvcheck(api_.nvEncOpenEncodeSessionEx(&open,&session_),"Open session");
            auto presetId=fastPreset?NV_ENC_PRESET_P1_GUID:NV_ENC_PRESET_P3_GUID;
            NV_ENC_PRESET_CONFIG preset{};preset.version=NV_ENC_PRESET_CONFIG_VER;preset.presetCfg.version=NV_ENC_CONFIG_VER;
            nvcheck(api_.nvEncGetEncodePresetConfigEx(session_,NV_ENC_CODEC_HEVC_GUID,presetId,NV_ENC_TUNING_INFO_ULTRA_LOW_LATENCY,&preset),"HEVC preset");
            // All current transports deliver every compressed reference frame or
            // reconnect with a new encoder. Periodic IDRs spend a single-frame
            // VBV budget on a full image and cause recurring quality pulses.
            config_=preset.presetCfg;
            auto& config=config_;
            config.profileGUID=NV_ENC_HEVC_PROFILE_MAIN_GUID;config.gopLength=gopLength;config.frameIntervalP=1;
            config.rcParams.rateControlMode=NV_ENC_PARAMS_RC_CBR;
            config.rcParams.averageBitRate=bitrate_;config.rcParams.maxBitRate=bitrate_;
            config.rcParams.vbvBufferSize=config.rcParams.averageBitRate/fps;config.rcParams.vbvInitialDelay=config.rcParams.vbvBufferSize;
            config.rcParams.enableLookahead=0;config.rcParams.zeroReorderDelay=1;
            if(fastPreset||singlePass)config.rcParams.multiPass=NV_ENC_MULTI_PASS_DISABLED;
            multiPass_=config.rcParams.multiPass;
            config.encodeCodecConfig.hevcConfig.repeatSPSPPS=1;config.encodeCodecConfig.hevcConfig.idrPeriod=config.gopLength;
            auto& init=init_;init.version=NV_ENC_INITIALIZE_PARAMS_VER;
            init.encodeGUID=NV_ENC_CODEC_HEVC_GUID;init.presetGUID=presetId;init.encodeWidth=width;init.encodeHeight=height;
            init.darWidth=width;init.darHeight=height;init.frameRateNum=fps;init.frameRateDen=1;
            init.enablePTD=1;init.enableEncodeAsync=asynchronous?1:0;init.encodeConfig=&config;
            init.tuningInfo=NV_ENC_TUNING_INFO_ULTRA_LOW_LATENCY;init.maxEncodeWidth=width;init.maxEncodeHeight=height;
            nvcheck(api_.nvEncInitializeEncoder(session_,&init),"Initialize HEVC");initialized_=true;
            if(asynchronous){
                eosEvent_=CreateEventW(nullptr,FALSE,FALSE,nullptr);if(!eosEvent_)throw std::runtime_error("Create flush event failed");
                NV_ENC_EVENT_PARAMS event{};event.version=NV_ENC_EVENT_PARAMS_VER;event.completionEvent=eosEvent_;
                nvcheck(api_.nvEncRegisterAsyncEvent(session_,&event),"Register flush event");eosRegistered_=true;
            }
            device->GetImmediateContext(&context_);
            Microsoft::WRL::ComPtr<ID3D11Multithread> multithread;
            if(SUCCEEDED(context_.As(&multithread)))multithread->SetMultithreadProtected(TRUE);
            D3D11_TEXTURE2D_DESC desc{};desc.Width=width;desc.Height=height;desc.MipLevels=1;desc.ArraySize=1;
            desc.Format=DXGI_FORMAT_B8G8R8A8_UNORM;desc.SampleDesc.Count=1;desc.Usage=D3D11_USAGE_DEFAULT;desc.BindFlags=D3D11_BIND_RENDER_TARGET;
            if(FAILED(device->CreateTexture2D(&desc,nullptr,&latest_)))throw std::runtime_error("Create latest texture failed");
            for(UINT i=0;i<slotCount_;++i){auto& slot=slots_[i];
                if(FAILED(device->CreateTexture2D(&desc,nullptr,&slot.texture)))throw std::runtime_error("Create encode texture failed");
                D3D11_QUERY_DESC query{D3D11_QUERY_EVENT,0};if(FAILED(device->CreateQuery(&query,&slot.copied)))throw std::runtime_error("Create GPU-copy query failed");
                NV_ENC_REGISTER_RESOURCE resource{};resource.version=NV_ENC_REGISTER_RESOURCE_VER;
                resource.resourceType=NV_ENC_INPUT_RESOURCE_TYPE_DIRECTX;resource.resourceToRegister=slot.texture.Get();
                resource.width=width;resource.height=height;resource.bufferFormat=NV_ENC_BUFFER_FORMAT_ARGB;resource.bufferUsage=NV_ENC_INPUT_IMAGE;
                nvcheck(api_.nvEncRegisterResource(session_,&resource),"Register texture");slot.registered=resource.registeredResource;
                NV_ENC_CREATE_BITSTREAM_BUFFER bits{};bits.version=NV_ENC_CREATE_BITSTREAM_BUFFER_VER;
                nvcheck(api_.nvEncCreateBitstreamBuffer(session_,&bits),"Create bitstream");slot.output=bits.bitstreamBuffer;
                if(asynchronous){
                    slot.event=CreateEventW(nullptr,FALSE,FALSE,nullptr);if(!slot.event)throw std::runtime_error("Create completion event failed");
                    NV_ENC_EVENT_PARAMS event{};event.version=NV_ENC_EVENT_PARAMS_VER;event.completionEvent=slot.event;
                    nvcheck(api_.nvEncRegisterAsyncEvent(session_,&event),"Register completion event");slot.eventRegistered=true;
                }
            }
        }catch(...){close();throw;}
    }
    Encoder(const Encoder&)=delete;
    Encoder& operator=(const Encoder&)=delete;
    ~Encoder(){close();}
    ID3D11Texture2D* texture() const{return latest_.Get();}
    // Keep all four registered buffers, but admit at most two raw frames
    // behind a synchronous USB write. Never discard an encoded reference.
    void limitUsbQueue(){
        if(!asynchronous_||worker_.joinable()||submittedCount_)throw std::logic_error("Set USB queue before submission");
        slotCount_=2;
    }
    UINT capacity() const{return slotCount_;}
    UINT queued(){
        std::lock_guard lock(mutex_);
        return static_cast<UINT>(std::count_if(slots_.begin(),slots_.begin()+slotCount_,[](const Slot& s){return s.occupied;}));
    }
    int multiPass() const{return multiPass_;}
    UINT bitrate() const{return bitrate_;}
    bool setBitrate(UINT bitrate){
        auto config=config_;
        config.rcParams.averageBitRate=bitrate;config.rcParams.maxBitRate=bitrate;
        config.rcParams.vbvBufferSize=bitrate/fps_;config.rcParams.vbvInitialDelay=config.rcParams.vbvBufferSize;
        NV_ENC_RECONFIGURE_PARAMS change{};
        change.version=NV_ENC_RECONFIGURE_PARAMS_VER;
        change.reInitEncodeParams=init_;
        change.reInitEncodeParams.encodeConfig=&config;
        if(api_.nvEncReconfigureEncoder(session_,&change)!=NV_ENC_SUCCESS)return false;
        config_=config;
        bitrate_=bitrate;
        return true;
    }
    std::vector<unsigned char> configuration(){
        std::vector<unsigned char> data(16384);UINT length=0;NV_ENC_SEQUENCE_PARAM_PAYLOAD payload{};payload.version=NV_ENC_SEQUENCE_PARAM_PAYLOAD_VER;
        payload.spsppsBuffer=data.data();payload.inBufferSize=static_cast<UINT>(data.size());payload.outSPSPPSPayloadSize=&length;
        nvcheck(api_.nvEncGetSequenceParams(session_,&payload),"Get HEVC headers");data.resize(length);return data;
    }
    void startOutput(std::function<void(Output&&)> handler){
        if(!asynchronous_||worker_.joinable()||!handler)throw std::logic_error("Invalid asynchronous output setup");
        handler_=std::move(handler);worker_=std::thread([this]{outputLoop();});
    }
    void check(){std::lock_guard lock(mutex_);if(failure_)std::rethrow_exception(failure_);}
    bool waitForSpace(std::chrono::milliseconds timeout){
        std::unique_lock lock(mutex_);
        ready_.wait_for(lock,timeout,[&]{return failure_||closing_||std::any_of(slots_.begin(),slots_.begin()+slotCount_,[](auto& s){return !s.occupied;});});
        if(failure_)std::rethrow_exception(failure_);
        return !closing_&&std::any_of(slots_.begin(),slots_.begin()+slotCount_,[](auto& s){return !s.occupied;});
    }
    bool submit(ID3D11Texture2D* source,UINT64 timestamp,bool first,bool fresh){
        if(!worker_.joinable())throw std::logic_error("Asynchronous output thread not started");
        UINT index=slotCount_;
        {std::lock_guard lock(mutex_);if(failure_)std::rethrow_exception(failure_);if(closing_)throw std::runtime_error("Encoder closing");
            for(UINT i=0;i<slotCount_;++i)if(!slots_[i].occupied){index=i;slots_[i].occupied=true;break;}}
        if(index==slotCount_)return false;
        try {submitSlot(slots_[index],source,timestamp,first,fresh);}
        catch(...){std::lock_guard lock(mutex_);slots_[index].occupied=false;throw;}
        {std::lock_guard lock(mutex_);pending_.push_back(index);}ready_.notify_all();return true;
    }
    // Retained for the isolated serial/event-wait benchmark, not the live pipeline.
    std::vector<unsigned char> encode(ID3D11Texture2D* source,UINT64 timestamp,bool first){
        if(worker_.joinable())throw std::logic_error("Cannot serial-encode while output thread runs");
        submitSlot(slots_[0],source,timestamp,first,source!=nullptr);auto result=readSlot(slots_[0]);timings=result.timings;return std::move(result.bytes);
    }
    void finish(){
        std::exception_ptr flushError;
        if(initialized_&&submittedCount_){
            NV_ENC_PIC_PARAMS eos{};eos.version=NV_ENC_PIC_PARAMS_VER;eos.encodePicFlags=NV_ENC_PIC_FLAG_EOS;
            eos.completionEvent=eosEvent_;
            auto status=api_.nvEncEncodePicture(session_,&eos);initialized_=false;
            if(status!=NV_ENC_SUCCESS)try {nvcheck(status,"Flush encoder");}catch(...){flushError=std::current_exception();}
        }
        {std::lock_guard lock(mutex_);closing_=true;}ready_.notify_all();
        if(worker_.joinable())worker_.join();check();
        if(flushError)std::rethrow_exception(flushError);
        if(eosEvent_&&submittedCount_&&WaitForSingleObject(eosEvent_,5000)!=WAIT_OBJECT_0)throw std::runtime_error("Encoder flush timed out");
        submittedCount_=0;initialized_=false;
    }
    void close() noexcept {
        try {finish();}catch(...){}
        if(session_){
            for(auto& slot:slots_){
                if(slot.mapped){if(slot.event&&slot.occupied)WaitForSingleObject(slot.event,5000);api_.nvEncUnmapInputResource(session_,slot.mapped);slot.mapped=nullptr;}
                if(slot.eventRegistered){NV_ENC_EVENT_PARAMS event{};event.version=NV_ENC_EVENT_PARAMS_VER;event.completionEvent=slot.event;api_.nvEncUnregisterAsyncEvent(session_,&event);slot.eventRegistered=false;}
                if(slot.output){api_.nvEncDestroyBitstreamBuffer(session_,slot.output);slot.output=nullptr;}
                if(slot.registered){api_.nvEncUnregisterResource(session_,slot.registered);slot.registered=nullptr;}
            }
            if(eosRegistered_){NV_ENC_EVENT_PARAMS event{};event.version=NV_ENC_EVENT_PARAMS_VER;event.completionEvent=eosEvent_;api_.nvEncUnregisterAsyncEvent(session_,&event);eosRegistered_=false;}
            api_.nvEncDestroyEncoder(session_);session_=nullptr;
        }
        for(auto& slot:slots_)if(slot.event){CloseHandle(slot.event);slot.event=nullptr;}
        if(eosEvent_){CloseHandle(eosEvent_);eosEvent_=nullptr;}
        if(module_){FreeLibrary(module_);module_=nullptr;}
    }
};
}
