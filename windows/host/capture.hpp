#pragma once
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <wrl/client.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>
#include <mutex>
#include <condition_variable>
#include <atomic>
#include <memory>
#include "../common/latest_frame.hpp"

class MonitorCapture {
    using Pool=winrt::Windows::Graphics::Capture::Direct3D11CaptureFramePool;
    using Frame=winrt::Windows::Graphics::Capture::Direct3D11CaptureFrame;
    Pool pool_{nullptr};
    winrt::Windows::Graphics::Capture::GraphicsCaptureSession session_{nullptr};
    struct State {
        addi::LatestFrame<Frame> latest;
        std::mutex mutex;
        std::condition_variable ready;
        std::atomic<bool> closing{false};
    };
    std::shared_ptr<State> state_=std::make_shared<State>();
    HMONITOR monitor_;
    winrt::Windows::Graphics::Capture::GraphicsCaptureItem item_{nullptr};
    winrt::event_token closed_{};
    winrt::event_token arrived_{};
    bool intervalSupported_=false;
    INT64 intervalTicks_=0;
public:
    MonitorCapture(ID3D11Device* device,HMONITOR monitor,INT64 intervalTicks=0):monitor_(monitor) {
        if(intervalTicks<0)throw std::invalid_argument("Negative capture interval");
        using namespace winrt::Windows::Graphics;
        Microsoft::WRL::ComPtr<IDXGIDevice> dxgi;winrt::check_hresult(device->QueryInterface(IID_PPV_ARGS(&dxgi)));
        winrt::com_ptr<IInspectable> inspectable;
        winrt::check_hresult(CreateDirect3D11DeviceFromDXGIDevice(dxgi.Get(),inspectable.put()));
        auto direct3d=inspectable.as<winrt::Windows::Graphics::DirectX::Direct3D11::IDirect3DDevice>();
        auto interop=winrt::get_activation_factory<Capture::GraphicsCaptureItem,IGraphicsCaptureItemInterop>();
        auto& item=item_;
        winrt::check_hresult(interop->CreateForMonitor(monitor,winrt::guid_of<Capture::GraphicsCaptureItem>(),winrt::put_abi(item)));
        pool_=Pool::CreateFreeThreaded(direct3d,winrt::Windows::Graphics::DirectX::DirectXPixelFormat::B8G8R8A8UIntNormalized,2,item.Size());
        arrived_=pool_.FrameArrived([state=state_](auto const& sender,auto const&){
            if(state->closing)return;
            try {
                {
                    std::lock_guard lock(state->mutex);
                    if(state->closing)return;
                    auto frame=sender.TryGetNextFrame();
                    if(!frame)return;
                    state->latest.publish(std::move(frame));
                }
                state->ready.notify_one();
            } catch(...) {state->closing=true;state->ready.notify_all();}
        });
        session_=pool_.CreateCaptureSession(item);
        session_.IsCursorCaptureEnabled(true);
        if(auto rate=session_.try_as<winrt::Windows::Graphics::Capture::IGraphicsCaptureSession5>()){
            intervalSupported_=true;
            // This is a throttle, not a requested output cadence. A period equal to
            // the target can skip compositor updates (e.g. 120 FPS on a 165 Hz PC).
            // Let capture deliver updates freely; the encoder loop paces the stream.
            rate.MinUpdateInterval(winrt::Windows::Foundation::TimeSpan{intervalTicks});
            intervalTicks_=rate.MinUpdateInterval().count();
        }
        closed_=item.Closed([state=state_](auto const&,auto const&){
            state->closing=true;
            state->ready.notify_all();
        });
        session_.StartCapture();
    }
    bool closed() const{return state_->closing;}
    bool matches(const std::wstring& name) const{
        MONITORINFOEXW info{};
        info.cbSize=sizeof(info);
        return !closed()&&GetMonitorInfoW(monitor_,&info)&&name==info.szDevice;
    }
    bool intervalSupported() const{return intervalSupported_;}
    INT64 intervalTicks() const{return intervalTicks_;}
    ~MonitorCapture(){
        state_->closing=true;
        item_.Closed(closed_);
        if(pool_)pool_.FrameArrived(arrived_);
        // A target removed by Windows can already be closed.
        try {if(session_)session_.Close();} catch(const winrt::hresult_error&){}
        try {if(pool_)pool_.Close();} catch(const winrt::hresult_error&){}
    }
    Frame next(std::chrono::milliseconds timeout){
        std::unique_lock lock(state_->mutex);state_->ready.wait_for(lock,timeout,[this]{return state_->latest||state_->closing;});
        if(state_->closing)return nullptr;
        return state_->latest.take();
    }
    std::int64_t ageUs() const{return state_->latest.ageUs();}
    unsigned retryCount() const{return state_->latest.retryCount();}
    void retryUnlessSuperseded(Frame& frame){
        std::lock_guard lock(state_->mutex);
        if(!state_->closing)state_->latest.retryUnlessSuperseded(frame);
    }
    static Microsoft::WRL::ComPtr<ID3D11Texture2D> texture(const Frame& frame){
        auto access=frame.Surface().as<Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess>();
        Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
        winrt::check_hresult(access->GetInterface(IID_PPV_ARGS(&texture)));return texture;
    }
};
