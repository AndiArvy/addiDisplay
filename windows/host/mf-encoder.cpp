#include "mf-encoder.hpp"
#include "../common/hevc.hpp"
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mftransform.h>
#include <codecapi.h>
#include <strmif.h>
#include <cstring>

namespace addi {
namespace {
using Microsoft::WRL::ComPtr;
using Clock=std::chrono::steady_clock;
constexpr unsigned maxPending=4;

void mfcheck(HRESULT result,const char* operation){
    if(FAILED(result))throw std::runtime_error(std::string(operation)+" failed ("+std::to_string(result)+")");
}

struct MfRuntime {
    MfRuntime(){
        HMODULE module=LoadLibraryExW(L"mfplat.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
        if(!module)throw std::runtime_error("Media Foundation is unavailable. Install the Windows Media Feature Pack on Windows N");
        auto started=MFStartup(MF_VERSION,MFSTARTUP_LITE);
        FreeLibrary(module);
        mfcheck(started,"Start Media Foundation");
    }
    ~MfRuntime(){MFShutdown();}
};

struct Candidates {
    IMFActivate** entries=nullptr;
    UINT32 count=0;
    ~Candidates(){
        for(UINT32 i=0;i<count;++i)entries[i]->Release();
        CoTaskMemFree(entries);
    }
};

struct Activation {
    ComPtr<IMFActivate> source;
    ~Activation(){if(source)source->ShutdownObject();}
};
}

struct MfEncoder::State {
    MfRuntime runtime;
    Activation activation;
    ComPtr<IMFTransform> transform;
    ComPtr<IMFMediaEventGenerator> events;
    ComPtr<ICodecAPI> codec;
    ComPtr<IMFDXGIDeviceManager> manager;
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<ID3D11VideoDevice> videoDevice;
    ComPtr<ID3D11VideoContext> videoContext;
    ComPtr<ID3D11VideoProcessorEnumerator> processorModes;
    ComPtr<ID3D11VideoProcessor> processor;
    ComPtr<ID3D11Texture2D> latest,staging;
    ComPtr<ID3D11VideoProcessorInputView> inputView;
    ComPtr<ID3D11Query> copyDone;
    D3D11_TEXTURE2D_DESC nv12{};
    UINT width,height,fps,bitrate,inputRequests=0,primed=0;
    DWORD inputId=0,outputId=0;
    struct InFlight {UINT64 timestamp;bool fresh;Clock::time_point submitted;double copyMs;};
    std::deque<InFlight> pending;
    std::vector<Encoder::Output> startupFrames;
    std::vector<unsigned char> headers;
    std::function<void(Encoder::Output&&)> output;
    bool drained=false;

    State(ID3D11Device* d,LUID adapter,UINT w,UINT h,UINT rate,UINT bits)
        :device(d),width(w),height(h),fps(rate),bitrate(bits){
        device->GetImmediateContext(&context);
        ComPtr<ID3D11Multithread> multithread;
        if(SUCCEEDED(context.As(&multithread)))multithread->SetMultithreadProtected(TRUE);
        mfcheck(device.As(&videoDevice),"Get D3D11 video device");
        mfcheck(context.As(&videoContext),"Get D3D11 video context");
        createProcessor();

        ComPtr<IMFAttributes> filter;
        mfcheck(MFCreateAttributes(&filter,1),"Create HEVC encoder filter");
        mfcheck(filter->SetBlob(MFT_ENUM_ADAPTER_LUID,reinterpret_cast<UINT8*>(&adapter),sizeof(adapter)),"Select HEVC adapter");
        MFT_REGISTER_TYPE_INFO input{MFMediaType_Video,MFVideoFormat_NV12};
        MFT_REGISTER_TYPE_INFO encoded{MFMediaType_Video,MFVideoFormat_HEVC};
        Candidates candidates;
        mfcheck(MFTEnum2(MFT_CATEGORY_VIDEO_ENCODER,MFT_ENUM_FLAG_HARDWARE|MFT_ENUM_FLAG_SORTANDFILTER,
            &input,&encoded,filter.Get(),&candidates.entries,&candidates.count),"Enumerate hardware HEVC encoders");
        std::string failure="No hardware HEVC encoder registered for this GPU";
        for(UINT32 i=0;i<candidates.count;++i){
            try{
                activation.source=candidates.entries[i];
                open();
                prime();
                return;
            }catch(const std::exception& error){
                failure=error.what();
                activation.source->ShutdownObject();
                events.Reset();codec.Reset();transform.Reset();activation.source.Reset();
                manager.Reset();staging.Reset();
                pending.clear();startupFrames.clear();headers.clear();
                inputRequests=primed=0;
            }
        }
        throw std::runtime_error(failure);
    }

    void createProcessor(){
        D3D11_TEXTURE2D_DESC rgb{};
        rgb.Width=width;rgb.Height=height;rgb.ArraySize=rgb.MipLevels=rgb.SampleDesc.Count=1;
        rgb.Format=DXGI_FORMAT_B8G8R8A8_UNORM;
        rgb.BindFlags=D3D11_BIND_RENDER_TARGET;
        mfcheck(device->CreateTexture2D(&rgb,nullptr,&latest),"Create HEVC capture texture");
        D3D11_VIDEO_PROCESSOR_CONTENT_DESC modes{};
        modes.InputWidth=modes.OutputWidth=width;
        modes.InputHeight=modes.OutputHeight=height;
        modes.InputFrameRate=modes.OutputFrameRate={fps,1};
        modes.InputFrameFormat=D3D11_VIDEO_FRAME_FORMAT_PROGRESSIVE;
        modes.Usage=D3D11_VIDEO_USAGE_PLAYBACK_NORMAL;
        mfcheck(videoDevice->CreateVideoProcessorEnumerator(&modes,&processorModes),"Create HEVC colour converter");
        UINT rgbSupport=0,nv12Support=0;
        mfcheck(processorModes->CheckVideoProcessorFormat(rgb.Format,&rgbSupport),"Check RGB conversion support");
        mfcheck(processorModes->CheckVideoProcessorFormat(DXGI_FORMAT_NV12,&nv12Support),"Check NV12 conversion support");
        if(!(rgbSupport&D3D11_VIDEO_PROCESSOR_FORMAT_SUPPORT_INPUT)||!(nv12Support&D3D11_VIDEO_PROCESSOR_FORMAT_SUPPORT_OUTPUT))
            throw std::runtime_error("GPU does not support RGB to NV12 video conversion");
        mfcheck(videoDevice->CreateVideoProcessor(processorModes.Get(),0,&processor),"Start HEVC colour converter");
        D3D11_VIDEO_PROCESSOR_INPUT_VIEW_DESC view{};
        view.ViewDimension=D3D11_VPIV_DIMENSION_TEXTURE2D;
        mfcheck(videoDevice->CreateVideoProcessorInputView(latest.Get(),processorModes.Get(),&view,&inputView),"Create HEVC converter input");
        D3D11_VIDEO_PROCESSOR_COLOR_SPACE inputSpace{},outputSpace{};
        outputSpace.YCbCr_Matrix=1;
        outputSpace.Nominal_Range=D3D11_VIDEO_PROCESSOR_NOMINAL_RANGE_16_235;
        videoContext->VideoProcessorSetStreamColorSpace(processor.Get(),0,&inputSpace);
        videoContext->VideoProcessorSetOutputColorSpace(processor.Get(),&outputSpace);
        nv12=rgb;
        nv12.Format=DXGI_FORMAT_NV12;
        D3D11_QUERY_DESC query{D3D11_QUERY_EVENT,0};
        mfcheck(device->CreateQuery(&query,&copyDone),"Create HEVC GPU query");
    }

    bool setUnsigned(const GUID& setting,UINT value){
        VARIANT number{};
        number.vt=VT_UI4;
        number.ulVal=value;
        return codec&&codec->SetValue(&setting,&number)==S_OK;
    }

    ComPtr<IMFMediaType> type(const GUID& format){
        ComPtr<IMFMediaType> result;
        mfcheck(MFCreateMediaType(&result),"Create HEVC media type");
        mfcheck(result->SetGUID(MF_MT_MAJOR_TYPE,MFMediaType_Video),"Set video media type");
        mfcheck(result->SetGUID(MF_MT_SUBTYPE,format),"Set video format");
        mfcheck(MFSetAttributeSize(result.Get(),MF_MT_FRAME_SIZE,width,height),"Set video size");
        mfcheck(MFSetAttributeRatio(result.Get(),MF_MT_FRAME_RATE,fps,1),"Set video frame rate");
        mfcheck(MFSetAttributeRatio(result.Get(),MF_MT_PIXEL_ASPECT_RATIO,1,1),"Set pixel aspect ratio");
        mfcheck(result->SetUINT32(MF_MT_INTERLACE_MODE,MFVideoInterlace_Progressive),"Set progressive video");
        mfcheck(result->SetUINT32(MF_MT_VIDEO_NOMINAL_RANGE,MFNominalRange_16_235),"Set video nominal range");
        mfcheck(result->SetUINT32(MF_MT_YUV_MATRIX,MFVideoTransferMatrix_BT709),"Set video colour matrix");
        return result;
    }

    void open(){
        mfcheck(activation.source->ActivateObject(IID_PPV_ARGS(&transform)),"Activate hardware HEVC encoder");
        ComPtr<IMFAttributes> attributes;
        mfcheck(transform->GetAttributes(&attributes),"Read HEVC encoder capabilities");
        mfcheck(attributes->SetUINT32(MF_TRANSFORM_ASYNC_UNLOCK,TRUE),"Enable asynchronous HEVC encoder");
        mfcheck(transform.As(&events),"Get HEVC encoder events");
        const auto ids=transform->GetStreamIDs(1,&inputId,1,&outputId);
        if(ids==E_NOTIMPL)inputId=outputId=0;
        else mfcheck(ids,"Read HEVC stream IDs");
        transform.As(&codec);
        attributes->SetUINT32(MF_LOW_LATENCY,TRUE);
        if(codec){
            VARIANT lowLatency{};
            lowLatency.vt=VT_BOOL;lowLatency.boolVal=VARIANT_TRUE;
            codec->SetValue(&CODECAPI_AVLowLatencyMode,&lowLatency);
            setUnsigned(CODECAPI_AVEncCommonRateControlMode,eAVEncCommonRateControlMode_CBR);
            setUnsigned(CODECAPI_AVEncMPVDefaultBPictureCount,0);
            setUnsigned(CODECAPI_AVEncVideoTemporalLayerCount,1);
            setUnsigned(CODECAPI_AVEncCommonMeanBitRate,bitrate);
        }
        if(MFGetAttributeUINT32(attributes.Get(),MF_SA_D3D11_AWARE,FALSE)){
            UINT resetToken=0;
            ComPtr<IMFDXGIDeviceManager> available;
            mfcheck(MFCreateDXGIDeviceManager(&resetToken,&available),"Create HEVC DXGI manager");
            mfcheck(available->ResetDevice(device.Get(),resetToken),"Set HEVC DXGI device");
            if(SUCCEEDED(transform->ProcessMessage(MFT_MESSAGE_SET_D3D_MANAGER,reinterpret_cast<ULONG_PTR>(available.Get()))))
                manager=available;
        }
        if(!manager){
            auto desc=nv12;
            desc.Usage=D3D11_USAGE_STAGING;desc.BindFlags=0;desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
            mfcheck(device->CreateTexture2D(&desc,nullptr,&staging),"Create NV12 readback texture");
        }
        auto encoded=type(MFVideoFormat_HEVC);
        mfcheck(encoded->SetUINT32(MF_MT_AVG_BITRATE,bitrate),"Set HEVC target bitrate");
        mfcheck(encoded->SetUINT32(MF_MT_MPEG2_PROFILE,eAVEncH265VProfile_Main_420_8),"Set HEVC Main profile");
        mfcheck(transform->SetOutputType(outputId,encoded.Get(),0),"Select HEVC output format");
        auto raw=type(MFVideoFormat_NV12);
        mfcheck(raw->SetUINT32(MF_MT_DEFAULT_STRIDE,width),"Set NV12 stride");
        mfcheck(raw->SetUINT32(MF_MT_SAMPLE_SIZE,width*height*3/2),"Set NV12 buffer size");
        mfcheck(transform->SetInputType(inputId,raw.Get(),0),"Select HEVC NV12 input");
        mfcheck(transform->ProcessMessage(MFT_MESSAGE_NOTIFY_BEGIN_STREAMING,0),"Begin hardware HEVC stream");
        mfcheck(transform->ProcessMessage(MFT_MESSAGE_NOTIFY_START_OF_STREAM,0),"Start hardware HEVC stream");
    }

    ComPtr<IMFMediaBuffer> convert(){
        ComPtr<ID3D11Texture2D> target;
        mfcheck(device->CreateTexture2D(&nv12,nullptr,&target),"Create HEVC NV12 frame");
        D3D11_VIDEO_PROCESSOR_OUTPUT_VIEW_DESC view{};
        view.ViewDimension=D3D11_VPOV_DIMENSION_TEXTURE2D;
        ComPtr<ID3D11VideoProcessorOutputView> targetView;
        mfcheck(videoDevice->CreateVideoProcessorOutputView(target.Get(),processorModes.Get(),&view,&targetView),"Create HEVC converter output");
        D3D11_VIDEO_PROCESSOR_STREAM stream{};
        stream.Enable=TRUE;stream.pInputSurface=inputView.Get();
        mfcheck(videoContext->VideoProcessorBlt(processor.Get(),targetView.Get(),0,1,&stream),"Convert frame to NV12");
        ComPtr<IMFMediaBuffer> buffer;
        if(manager){
            context->End(copyDone.Get());context->Flush();
            auto deadline=Clock::now()+std::chrono::seconds(2);
            while(true){
                auto ready=context->GetData(copyDone.Get(),nullptr,0,D3D11_ASYNC_GETDATA_DONOTFLUSH);
                mfcheck(ready,"Complete HEVC GPU copy");
                if(ready==S_OK)break;
                if(Clock::now()>=deadline)throw std::runtime_error("HEVC GPU copy timed out");
                SwitchToThread();
            }
            mfcheck(MFCreateDXGISurfaceBuffer(__uuidof(ID3D11Texture2D),target.Get(),0,FALSE,&buffer),"Wrap HEVC GPU frame");
            ComPtr<IMF2DBuffer> image;
            DWORD length=0;
            mfcheck(buffer.As(&image),"Read HEVC GPU frame layout");
            mfcheck(image->GetContiguousLength(&length),"Read HEVC GPU frame length");
            mfcheck(buffer->SetCurrentLength(length),"Set HEVC GPU frame length");
        }else{
            context->CopyResource(staging.Get(),target.Get());
            auto size=width*height*3/2;
            mfcheck(MFCreateMemoryBuffer(size,&buffer),"Allocate HEVC NV12 sample");
            BYTE* destination=nullptr;
            mfcheck(buffer->Lock(&destination,nullptr,nullptr),"Lock HEVC NV12 sample");
            D3D11_MAPPED_SUBRESOURCE mapped{};
            auto result=context->Map(staging.Get(),0,D3D11_MAP_READ,0,&mapped);
            if(SUCCEEDED(result)){
                const auto* row=static_cast<const BYTE*>(mapped.pData);
                for(UINT y=0;y<height+height/2;++y)
                    std::memcpy(destination+size_t(y)*width,row+size_t(y)*mapped.RowPitch,width);
                context->Unmap(staging.Get(),0);
            }
            buffer->Unlock();
            mfcheck(result,"Read back HEVC NV12 frame");
            mfcheck(buffer->SetCurrentLength(size),"Set NV12 sample length");
        }
        return buffer;
    }

    void submitInput(ID3D11Texture2D* source,UINT64 timestamp,bool fresh){
        auto started=Clock::now();
        if(source){
            D3D11_TEXTURE2D_DESC description{};
            source->GetDesc(&description);
            if(description.Width!=width||description.Height!=height||description.Format!=DXGI_FORMAT_B8G8R8A8_UNORM)
                throw std::runtime_error("Capture dimensions/format changed; reconnect required");
            context->CopyResource(latest.Get(),source);
        }
        auto buffer=convert();
        ComPtr<IMFSample> sample;
        mfcheck(MFCreateSample(&sample),"Create hardware HEVC sample");
        mfcheck(sample->AddBuffer(buffer.Get()),"Attach hardware HEVC input");
        mfcheck(sample->SetSampleTime(timestamp*10),"Set HEVC input timestamp");
        mfcheck(sample->SetSampleDuration(10000000/fps),"Set HEVC input duration");
        mfcheck(transform->ProcessInput(inputId,sample.Get(),0),"Submit hardware HEVC frame");
        --inputRequests;
        pending.push_back({timestamp,fresh,started,std::chrono::duration<double,std::milli>(Clock::now()-started).count()});
    }

    void readOutput(){
        for(int attempt=0;attempt<2;++attempt){
            MFT_OUTPUT_STREAM_INFO info{};
            mfcheck(transform->GetOutputStreamInfo(outputId,&info),"Read HEVC output requirements");
            ComPtr<IMFSample> supplied;
            if(!(info.dwFlags&(MFT_OUTPUT_STREAM_PROVIDES_SAMPLES|MFT_OUTPUT_STREAM_CAN_PROVIDE_SAMPLES))){
                ComPtr<IMFMediaBuffer> buffer;
                if(!info.cbSize)throw std::runtime_error("HEVC encoder returned an empty output capacity");
                mfcheck(MFCreateAlignedMemoryBuffer(info.cbSize,info.cbAlignment?info.cbAlignment-1:0,&buffer),"Allocate HEVC output buffer");
                mfcheck(MFCreateSample(&supplied),"Create HEVC output sample");
                mfcheck(supplied->AddBuffer(buffer.Get()),"Attach HEVC output buffer");
            }
            MFT_OUTPUT_DATA_BUFFER data{};
            data.dwStreamID=outputId;data.pSample=supplied.Get();
            DWORD status=0;
            auto result=transform->ProcessOutput(0,1,&data,&status);
            ComPtr<IMFCollection> outputEvents;
            outputEvents.Attach(data.pEvents);
            if(data.pSample&&data.pSample!=supplied.Get())supplied.Attach(data.pSample);
            if(result==MF_E_TRANSFORM_STREAM_CHANGE){
                ComPtr<IMFMediaType> updated;
                mfcheck(transform->GetOutputAvailableType(outputId,0,&updated),"Read updated HEVC output type");
                GUID format{};
                UINT32 w=0,h=0;
                if(FAILED(updated->GetGUID(MF_MT_SUBTYPE,&format))||format!=MFVideoFormat_HEVC||
                    FAILED(MFGetAttributeSize(updated.Get(),MF_MT_FRAME_SIZE,&w,&h))||w!=width||h!=height)
                    throw std::runtime_error("Hardware HEVC encoder changed stream format");
                mfcheck(transform->SetOutputType(outputId,updated.Get(),0),"Accept HEVC format update");
                continue;
            }
            mfcheck(result,"Read hardware HEVC output");
            if(data.pSample)emit(supplied.Get());
            return;
        }
        throw std::runtime_error("Hardware HEVC output format did not settle");
    }

    void emit(IMFSample* sample){
        LONGLONG sampleTime=0;
        mfcheck(sample->GetSampleTime(&sampleTime),"Read HEVC timestamp");
        if(pending.empty()||sampleTime<0||UINT64(sampleTime)!=pending.front().timestamp*10)
            throw std::runtime_error("Hardware HEVC encoder reordered or discarded a low-latency frame");
        auto frame=pending.front();
        pending.pop_front();
        ComPtr<IMFMediaBuffer> buffer;
        mfcheck(sample->ConvertToContiguousBuffer(&buffer),"Read HEVC bitstream buffer");
        BYTE* bytes=nullptr;DWORD length=0;
        mfcheck(buffer->Lock(&bytes,nullptr,&length),"Lock HEVC bitstream buffer");
        Encoder::Output result;
        try{if(length)result.bytes.assign(bytes,bytes+length);}
        catch(...){buffer->Unlock();throw;}
        buffer->Unlock();
        if(result.bytes.size()<5)throw std::runtime_error("Hardware HEVC encoder produced an empty frame");
        result.timestamp=frame.timestamp;result.fresh=frame.fresh;
        result.keyframe=MFGetAttributeUINT32(sample,MFSampleExtension_CleanPoint,FALSE)!=FALSE;
        result.timings.copyMs=frame.copyMs;result.submitMs=frame.copyMs;
        result.latencyMs=std::chrono::duration<double,std::milli>(Clock::now()-frame.submitted).count();
        if(output)output(std::move(result));
        else startupFrames.push_back(std::move(result));
    }

    void pump(){
        for(unsigned i=0;i<32;++i){
            ComPtr<IMFMediaEvent> event;
            auto result=events->GetEvent(MF_EVENT_FLAG_NO_WAIT,&event);
            if(result==MF_E_NO_EVENTS_AVAILABLE)return;
            mfcheck(result,"Read hardware HEVC event");
            HRESULT status=S_OK;
            mfcheck(event->GetStatus(&status),"Read HEVC event status");
            mfcheck(status,"Hardware HEVC event");
            MediaEventType kind=MEUnknown;
            mfcheck(event->GetType(&kind),"Read HEVC event type");
            if(kind==METransformNeedInput)++inputRequests;
            else if(kind==METransformHaveOutput)readOutput();
            else if(kind==METransformDrainComplete)drained=true;
        }
    }

    void prime(){
        ComPtr<ID3D11RenderTargetView> view;
        mfcheck(device->CreateRenderTargetView(latest.Get(),nullptr,&view),"Create HEVC initialization frame");
        const float black[]{0,0,0,1};
        context->ClearRenderTargetView(view.Get(),black);
        auto deadline=Clock::now()+std::chrono::seconds(2);
        while(startupFrames.empty()&&Clock::now()<deadline){
            pump();
            if(!startupFrames.empty())break;
            if(inputRequests&&primed<maxPending){
                submitInput(nullptr,UINT64(primed)*1000000/fps,false);
                ++primed;
            }else std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        if(startupFrames.empty())throw std::runtime_error("Hardware HEVC encoder did not start within the low-latency frame budget");
        auto frame=readHevcAnnexB(startupFrames.front().bytes);
        if(!frame.annexB||!frame.randomAccess)
            throw std::runtime_error("Hardware HEVC encoder did not start with an Annex B recovery frame");
        startupFrames.front().keyframe=true;
        headers=frame.configuration();
        if(headers.empty()){
            ComPtr<IMFMediaType> current;
            mfcheck(transform->GetOutputCurrentType(outputId,&current),"Read HEVC output type");
            UINT32 length=0;
            if(SUCCEEDED(current->GetBlobSize(MF_MT_MPEG_SEQUENCE_HEADER,&length))&&length&&length<=65536){
                std::vector<unsigned char> bytes(length);
                mfcheck(current->GetBlob(MF_MT_MPEG_SEQUENCE_HEADER,bytes.data(),length,nullptr),"Read HEVC parameter sets");
                headers=readHevcAnnexB(bytes).configuration();
            }
        }
        if(headers.empty())throw std::runtime_error("Hardware HEVC encoder did not provide VPS, SPS, and PPS");
    }
};

MfEncoder::MfEncoder(ID3D11Device* device,LUID adapter,UINT width,UINT height,UINT fps,UINT bitrate)
    :state_(std::make_unique<State>(device,adapter,width,height,fps,bitrate)){}
MfEncoder::~MfEncoder()=default;
ID3D11Texture2D* MfEncoder::texture() const{return state_->latest.Get();}
UINT MfEncoder::capacity() const{return maxPending;}
UINT MfEncoder::queued() const{return static_cast<UINT>(state_->pending.size());}
UINT MfEncoder::bitrate() const{return state_->bitrate;}
bool MfEncoder::setBitrate(UINT bitrate){
    // HEVC transforms can implement SetValue without implementing IsModifiable.
    if(!state_->setUnsigned(CODECAPI_AVEncCommonMeanBitRate,bitrate))return false;
    state_->bitrate=bitrate;
    return true;
}
std::vector<unsigned char> MfEncoder::configuration() const{return state_->headers;}
void MfEncoder::startOutput(std::function<void(Encoder::Output&&)> handler){
    state_->output=std::move(handler);
    for(auto& frame:state_->startupFrames)state_->output(std::move(frame));
    state_->startupFrames.clear();
}
bool MfEncoder::submit(ID3D11Texture2D* source,UINT64 timestamp,bool,bool fresh){
    state_->pump();
    if(!state_->inputRequests||state_->pending.size()>=maxPending){
        if(!state_->pending.empty()&&Clock::now()-state_->pending.front().submitted>std::chrono::seconds(2))
            throw std::runtime_error("Hardware HEVC encoder stopped producing frames");
        return false;
    }
    auto slot=(timestamp*state_->fps+500000)/1000000;
    state_->submitInput(source,(slot+state_->primed)*1000000/state_->fps,fresh);
    state_->pump();
    return true;
}
void MfEncoder::finish(){
    mfcheck(state_->transform->ProcessMessage(MFT_MESSAGE_NOTIFY_END_OF_STREAM,state_->inputId),"End hardware HEVC input");
    mfcheck(state_->transform->ProcessMessage(MFT_MESSAGE_COMMAND_DRAIN,0),"Drain hardware HEVC stream");
    auto deadline=Clock::now()+std::chrono::seconds(2);
    while(!state_->drained){
        state_->pump();
        if(Clock::now()>=deadline)throw std::runtime_error("Hardware HEVC drain timed out");
        if(!state_->drained)std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    state_->transform->ProcessMessage(MFT_MESSAGE_NOTIFY_END_STREAMING,0);
}
}
