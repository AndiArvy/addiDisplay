// Nonvisual capture timing probe. Captures only our already-active virtual monitor;
// it neither changes display settings nor encodes, saves, or examines user pixels.
// --animate draws a known moving rectangle temporarily on that monitor only.
#include "../windows/host/capture.hpp"
#include "../windows/host/display.hpp"
#include <dxgi1_4.h>
#include <d3d11_1.h>
#include <dwmapi.h>
#include <iostream>
#include <iomanip>
#include <vector>
#include <optional>

using Microsoft::WRL::ComPtr;
class Animation {
    HWND window_=nullptr;
    ComPtr<IDXGISwapChain1> chain_;
    ComPtr<ID3D11RenderTargetView> target_;
    ComPtr<ID3D11DeviceContext1> context_;
    LONG width_=0,height_=0;
public:
    Animation(ID3D11Device* device,IDXGIFactory1* factory,HMONITOR monitor){
        MONITORINFO info{sizeof(info)};if(!GetMonitorInfoW(monitor,&info)||info.dwFlags&MONITORINFOF_PRIMARY)
            throw std::runtime_error("Animation requires our non-primary virtual monitor");
        width_=info.rcMonitor.right-info.rcMonitor.left;height_=info.rcMonitor.bottom-info.rcMonitor.top;
        WNDCLASSW type{};type.lpfnWndProc=DefWindowProcW;type.hInstance=GetModuleHandleW(nullptr);type.lpszClassName=L"addiCaptureTimingProbe";
        RegisterClassW(&type);
        window_=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE,type.lpszClassName,L"addiDisplay capture timing probe",WS_POPUP,
            info.rcMonitor.left,info.rcMonitor.top,width_,height_,nullptr,nullptr,type.hInstance,nullptr);
        if(!window_)throw std::runtime_error("Could not create temporary animation window");
        try {
            ComPtr<IDXGIFactory2> factory2;winrt::check_hresult(factory->QueryInterface(IID_PPV_ARGS(&factory2)));
            DXGI_SWAP_CHAIN_DESC1 desc{};desc.Width=width_;desc.Height=height_;desc.Format=DXGI_FORMAT_B8G8R8A8_UNORM;
            desc.SampleDesc.Count=1;desc.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;desc.BufferCount=2;
            desc.SwapEffect=DXGI_SWAP_EFFECT_FLIP_DISCARD;
            winrt::check_hresult(factory2->CreateSwapChainForHwnd(device,window_,&desc,nullptr,nullptr,&chain_));
            ComPtr<ID3D11Texture2D> back;winrt::check_hresult(chain_->GetBuffer(0,IID_PPV_ARGS(&back)));
            winrt::check_hresult(device->CreateRenderTargetView(back.Get(),nullptr,&target_));
            ComPtr<ID3D11DeviceContext> context;device->GetImmediateContext(&context);winrt::check_hresult(context.As(&context_));
            SetWindowPos(window_,HWND_TOPMOST,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_SHOWWINDOW);
        }catch(...){DestroyWindow(window_);window_=nullptr;throw;}
    }
    ~Animation(){if(window_)DestroyWindow(window_);}
    bool draw(double seconds){
        MSG message;while(PeekMessageW(&message,nullptr,0,0,PM_REMOVE)){TranslateMessage(&message);DispatchMessageW(&message);}
        float dark[]={0.035f,0.055f,0.08f,1},cyan[]={0.1f,0.65f,0.8f,1};
        context_->ClearRenderTargetView(target_.Get(),dark);
        LONG x=static_cast<LONG>(seconds*width_/2)%width_;
        D3D11_RECT rect{x,height_/3,std::min(width_,x+std::max(32L,width_/10)),height_*2/3};
        context_->ClearView(target_.Get(),cyan,&rect,1);
        auto hr=chain_->Present(0,DXGI_PRESENT_DO_NOT_WAIT);
        if(hr==DXGI_ERROR_WAS_STILL_DRAWING)return false;winrt::check_hresult(hr);return true;
    }
};
int main(int argc,char** argv){
    try {
        int seconds=6;std::optional<INT64> interval;bool animate=false;
        for(int i=1;i<argc;++i){std::string arg=argv[i];
            if(arg=="--seconds"&&i+1<argc)seconds=std::stoi(argv[++i]);
            else if(arg=="--interval-us"&&i+1<argc){auto us=std::stoll(argv[++i]);if(us<0||us>1000000)throw std::runtime_error("Interval must be 0..1000000 microseconds");interval=us*10;}
            else if(arg=="--animate")animate=true;
            else throw std::runtime_error("Usage: addi-capture-probe [--seconds N] [--interval-us N] [--animate]");
        }
        if(seconds<1||seconds>60)throw std::runtime_error("Probe duration must be 1..60 seconds");
        SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        auto topology=addi::Topology::query(QDC_ONLY_ACTIVE_PATHS);
        auto own=std::find_if(topology.paths.begin(),topology.paths.end(),addi::Topology::ownTarget);
        if(own==topology.paths.end())throw std::runtime_error("Start a display first; the probe does not activate monitors");
        auto name=addi::Topology::sourceName(*own);
        struct Search {std::wstring name;HMONITOR monitor=nullptr;} search{name};
        EnumDisplayMonitors(nullptr,nullptr,[](HMONITOR h,HDC,LPRECT,LPARAM data)->BOOL{
            auto& s=*reinterpret_cast<Search*>(data);MONITORINFOEXW info{};info.cbSize=sizeof(info);
            if(GetMonitorInfoW(h,&info)&&s.name==info.szDevice)s.monitor=h;return TRUE;
        },reinterpret_cast<LPARAM>(&search));
        if(!search.monitor)throw std::runtime_error("Virtual monitor not found");
        ComPtr<IDXGIFactory1> factory;winrt::check_hresult(CreateDXGIFactory1(IID_PPV_ARGS(&factory)));
        ComPtr<IDXGIAdapter1> gpu;
        for(UINT i=0;;++i){ComPtr<IDXGIAdapter1> next;if(factory->EnumAdapters1(i,&next)==DXGI_ERROR_NOT_FOUND)break;
            DXGI_ADAPTER_DESC1 desc{};next->GetDesc1(&desc);if(desc.VendorId==0x10de){gpu=next;break;}}
        if(!gpu)throw std::runtime_error("NVIDIA adapter not found");
        ComPtr<ID3D11Device> device;winrt::check_hresult(D3D11CreateDevice(gpu.Get(),D3D_DRIVER_TYPE_UNKNOWN,nullptr,
            D3D11_CREATE_DEVICE_BGRA_SUPPORT,nullptr,0,D3D11_SDK_VERSION,&device,nullptr,nullptr));
        double hz=double(own->targetInfo.refreshRate.Numerator)/own->targetInfo.refreshRate.Denominator;
        DWM_TIMING_INFO dwm{};dwm.cbSize=sizeof(dwm);bool dwmOk=SUCCEEDED(DwmGetCompositionTimingInfo(nullptr,&dwm));
        MonitorCapture capture(device.Get(),search.monitor,interval.value_or(0));
        std::unique_ptr<Animation> animation;if(animate)animation=std::make_unique<Animation>(device.Get(),factory.Get(),search.monitor);
        auto start=std::chrono::steady_clock::now(),nextDraw=start;UINT64 frames=0,presented=0;INT64 previous=0;
        std::vector<double> gaps;
        while(std::chrono::steady_clock::now()-start<std::chrono::seconds(seconds)){
            if(animation){
                auto now=std::chrono::steady_clock::now();if(now>=nextDraw){
                    if(animation->draw(std::chrono::duration<double>(now-start).count()))++presented;
                    nextDraw=now+std::chrono::microseconds(static_cast<INT64>(500000/hz));
                }
            }
            auto frame=capture.next(std::chrono::milliseconds(animation?1:100));if(!frame)continue;
            auto stamp=frame.SystemRelativeTime().count();if(previous&&stamp>previous)gaps.push_back((stamp-previous)/10000.0);
            previous=stamp;++frames;frame.Close();
        }
        double elapsed=std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count();
        std::sort(gaps.begin(),gaps.end());
        auto percentile=[&](double p){return gaps.empty()?0.0:gaps[static_cast<size_t>((gaps.size()-1)*p)];};
        std::cout<<std::fixed<<std::setprecision(3)<<"{\"displayHz\":"<<hz
            <<",\"intervalSupported\":"<<(capture.intervalSupported()?"true":"false")
            <<",\"intervalUs\":"<<capture.intervalTicks()/10.0<<",\"frames\":"<<frames
            <<",\"elapsedSeconds\":"<<elapsed<<",\"captureFps\":"<<frames/elapsed
            <<",\"animationPresentFps\":"<<presented/elapsed
            <<",\"timestampGapMedianMs\":"<<percentile(0.5)<<",\"timestampGapP95Ms\":"<<percentile(0.95)
            <<",\"globalDwmComposeHz\":"<<(dwmOk&&dwm.rateCompose.uiDenominator?double(dwm.rateCompose.uiNumerator)/dwm.rateCompose.uiDenominator:0)
            <<"}"<<std::endl;
        return 0;
    }catch(const winrt::hresult_error& e){std::cerr<<winrt::to_string(e.message())<<'\n';return 1;}
    catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
