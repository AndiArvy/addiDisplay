#include <winsock2.h>
#include <ws2tcpip.h>
#include "encoder.hpp"
#include "capture.hpp"
#include "display.hpp"
#include "../common/protocol.hpp"
#include "../common/modes.hpp"
#include <dxgi1_4.h>
#include <chrono>
#include <thread>
#include <fstream>
#include <iostream>
#include <memory>
#include <atomic>

using Microsoft::WRL::ComPtr;
using Clock=std::chrono::steady_clock;
std::atomic<bool> stopping=false;
BOOL WINAPI stopHandler(DWORD){stopping=true;return TRUE;}
struct Socket {
    SOCKET value=INVALID_SOCKET;
    explicit Socket(SOCKET s):value(s){}
    ~Socket(){if(value!=INVALID_SOCKET)closesocket(value);}
    Socket(const Socket&)=delete;
};
void receive(SOCKET s,std::span<unsigned char> bytes){
    while(!bytes.empty()){
        int n=recv(s,reinterpret_cast<char*>(bytes.data()),static_cast<int>(bytes.size()),0);
        if(n<=0)throw std::runtime_error("USB client disconnected or handshake timed out");
        bytes=bytes.subspan(n);
    }
}
void sendBytes(SOCKET s,std::span<const unsigned char> bytes){
    while(!bytes.empty()){
        int n=send(s,reinterpret_cast<const char*>(bytes.data()),static_cast<int>(bytes.size()),0);
        if(n<=0)throw std::runtime_error("USB video send stalled/disconnected");
        bytes=bytes.subspan(n);
    }
}
void sendPacket(SOCKET s,addi::Type type,std::span<const unsigned char> payload,UINT64 session,UINT sequence,UINT64 pts){
    if(payload.size()>addi::max_payload)throw std::runtime_error("Encoded frame exceeds protocol limit");
    auto header=addi::encode({type,static_cast<UINT>(payload.size()),session,sequence,1,pts});
    sendBytes(s,header);sendBytes(s,payload);
}
std::wstring findDisplay(bool print){
    std::wstring found;
    for(DWORD i=0;;++i){
        DISPLAY_DEVICEW adapter{};adapter.cb=sizeof(adapter);
        if(!EnumDisplayDevicesW(nullptr,i,&adapter,0))break;
        if(print)std::wcout<<adapter.DeviceName<<L" | "<<adapter.DeviceString<<L" | flags="<<adapter.StateFlags<<L'\n';
        if(std::wstring(adapter.DeviceString).find(L"addiDisplay")!=std::wstring::npos ||
            std::wstring(adapter.DeviceString).find(L"AddiDisplay")!=std::wstring::npos)found=adapter.DeviceName;
    }
    return found;
}
HMONITOR configureDisplay(std::wstring& name,UINT width,UINT height,UINT fps){
    if(name.empty())throw std::runtime_error("addiDisplay virtual monitor is not installed/started. No physical display will be captured.");
    LONG right=0;
    for(DWORD i=0;;++i){
        DISPLAY_DEVICEW d{};d.cb=sizeof(d);if(!EnumDisplayDevicesW(nullptr,i,&d,0))break;
        if(name==d.DeviceName || !(d.StateFlags&DISPLAY_DEVICE_ATTACHED_TO_DESKTOP))continue;
        DEVMODEW m{};m.dmSize=sizeof(m);
        if(EnumDisplaySettingsW(d.DeviceName,ENUM_CURRENT_SETTINGS,&m))right=std::max(right,m.dmPosition.x+static_cast<LONG>(m.dmPelsWidth));
    }
    name=addi::extendMonitor(width,height,fps,right);
    struct Search{std::wstring name;HMONITOR monitor=nullptr;} search{name};
    for(int attempt=0;attempt<30&&!search.monitor;++attempt){
        EnumDisplayMonitors(nullptr,nullptr,[](HMONITOR h,HDC,LPRECT,LPARAM data)->BOOL{
            auto* s=reinterpret_cast<Search*>(data);MONITORINFOEXW info{};info.cbSize=sizeof(info);
            if(GetMonitorInfoW(h,&info)&&s->name==info.szDevice)s->monitor=h;return TRUE;
        },reinterpret_cast<LPARAM>(&search));
        if(!search.monitor)std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    if(!search.monitor)throw std::runtime_error("Virtual monitor did not become active");
    return search.monitor;
}
struct DetachOnExit {
    std::wstring name;
    ~DetachOnExit(){if(!name.empty()){
        addi::detachMonitor();
    }}
};
int main(int argc,char** argv){
    try {
        std::string token;bool pattern=false,list=false;int seconds=0;
        for(int i=1;i<argc;++i){std::string a=argv[i];
            if(a=="--token"&&i+1<argc)token=argv[++i];
            else if(a=="--seconds"&&i+1<argc)seconds=std::stoi(argv[++i]);
            else if(a=="--test-pattern")pattern=true;
            else if(a=="--list")list=true;
            else throw std::runtime_error("Usage: addi-host --token <32 hex chars> [--test-pattern] [--seconds N] | --list");
        }
        SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        if(list){findDisplay(true);
            auto t=addi::Topology::query(QDC_ALL_PATHS);
            for(const auto& p:t.paths){
                if(!p.targetInfo.targetAvailable)continue;
                DISPLAYCONFIG_ADAPTER_NAME a{};a.header.type=DISPLAYCONFIG_DEVICE_INFO_GET_ADAPTER_NAME;
                a.header.size=sizeof(a);a.header.adapterId=p.targetInfo.adapterId;DisplayConfigGetDeviceInfo(&a.header);
                DISPLAYCONFIG_TARGET_DEVICE_NAME target{};target.header.type=DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME;
                target.header.size=sizeof(target);target.header.adapterId=p.targetInfo.adapterId;target.header.id=p.targetInfo.id;
                DisplayConfigGetDeviceInfo(&target.header);
                std::wcout<<L"monitor "<<target.monitorDevicePath<<L" name="<<target.monitorFriendlyDeviceName<<L'\n';
                std::wcout<<L"path "<<addi::Topology::sourceName(p)<<L" source="<<p.sourceInfo.id<<L" target="<<p.targetInfo.id
                    <<L" available="<<p.targetInfo.targetAvailable<<L" flags="<<p.flags<<L" adapter="<<a.adapterDevicePath<<L'\n';
            }return 0;}
        if(token.size()!=32||token.find_first_not_of("0123456789abcdefABCDEF")!=std::string::npos)
            throw std::runtime_error("A 32-character session token is required");
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        WSADATA data{};if(WSAStartup(MAKEWORD(2,2),&data))throw std::runtime_error("Winsock startup failed");
        SetConsoleCtrlHandler(stopHandler,TRUE);
        HANDLE stopEvent=CreateEventW(nullptr,TRUE,FALSE,(L"Local\\addiDisplayStop-"+std::to_wstring(GetCurrentProcessId())).c_str());
        if(!stopEvent)throw std::runtime_error("Cannot create stop event");
        std::jthread stopWatcher([stopEvent](std::stop_token stop){
            while(!stop.stop_requested()&&!stopping){
                if(WaitForSingleObject(stopEvent,200)==WAIT_OBJECT_0){stopping=true;break;}
            }
            CloseHandle(stopEvent);
        });
        Socket listener(socket(AF_INET,SOCK_STREAM,IPPROTO_TCP));
        BOOL exclusive=TRUE;setsockopt(listener.value,SOL_SOCKET,SO_EXCLUSIVEADDRUSE,reinterpret_cast<char*>(&exclusive),sizeof(exclusive));
        sockaddr_in address{};address.sin_family=AF_INET;address.sin_addr.s_addr=htonl(INADDR_LOOPBACK);address.sin_port=htons(27183);
        if(bind(listener.value,reinterpret_cast<sockaddr*>(&address),sizeof(address))||listen(listener.value,1))throw std::runtime_error("Port 27183 already in use");
        std::cout<<"Listening on loopback:27183; source="<<(pattern?"TEST PATTERN":"addiDisplay extended desktop")<<std::endl;
        auto hostStart=Clock::now();
        while(!stopping){
            if(seconds>0&&Clock::now()-hostStart>std::chrono::seconds(seconds))break;
            fd_set readable;FD_ZERO(&readable);FD_SET(listener.value,&readable);timeval timeout{0,250000};
            if(select(0,&readable,nullptr,nullptr,&timeout)<=0)continue;
            Socket client(accept(listener.value,nullptr,nullptr));
            if(client.value==INVALID_SOCKET)continue;
            bool paired=false;
            auto reportError=[&](std::string message){
                std::cerr<<"Session: "<<message<<std::endl;
                if(paired)try{message.resize(std::min<size_t>(message.size(),1024));
                    sendPacket(client.value,addi::Type::error,{reinterpret_cast<const unsigned char*>(message.data()),message.size()},0,0,0);
                }catch(...){}
            };
            try {
                DWORD sendTimeout=1500,readTimeout=5000;BOOL noDelay=TRUE;
                setsockopt(client.value,SOL_SOCKET,SO_SNDTIMEO,reinterpret_cast<char*>(&sendTimeout),sizeof(sendTimeout));
                setsockopt(client.value,SOL_SOCKET,SO_RCVTIMEO,reinterpret_cast<char*>(&readTimeout),sizeof(readTimeout));
                setsockopt(client.value,IPPROTO_TCP,TCP_NODELAY,reinterpret_cast<char*>(&noDelay),sizeof(noDelay));
                std::array<unsigned char,addi::header_size> wire{};receive(client.value,wire);auto hello=addi::decode(wire);
                if(hello.type!=addi::Type::hello||hello.payload_size!=48||hello.session!=0)throw std::runtime_error("Invalid hello");
                std::array<unsigned char,48> body{};receive(client.value,body);
                unsigned mismatch=0;for(int i=0;i<32;++i)mismatch|=body[i]^static_cast<unsigned char>(token[i]);
                if(mismatch)throw std::runtime_error("Pairing token mismatch");
                paired=true;
                auto requested=addi::requestedMode(std::span(body).subspan(32));
                UINT width=requested.width,height=requested.height,fps=requested.fps;
                if(!pattern)addi::configureDriver(requested.nativeWidth,requested.nativeHeight);
                ComPtr<IDXGIFactory1> factory;winrt::check_hresult(CreateDXGIFactory1(IID_PPV_ARGS(&factory)));
                ComPtr<IDXGIAdapter1> gpu;
                for(UINT i=0;;++i){ComPtr<IDXGIAdapter1> next;if(factory->EnumAdapters1(i,&next)==DXGI_ERROR_NOT_FOUND)break;
                    DXGI_ADAPTER_DESC1 desc{};next->GetDesc1(&desc);if(desc.VendorId==0x10de){gpu=next;break;}}
                if(!gpu)throw std::runtime_error("NVIDIA encoder adapter unavailable");
                ComPtr<ID3D11Device> device;ComPtr<ID3D11DeviceContext> context;
                winrt::check_hresult(D3D11CreateDevice(gpu.Get(),D3D_DRIVER_TYPE_UNKNOWN,nullptr,D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                    nullptr,0,D3D11_SDK_VERSION,&device,nullptr,&context));
                addi::Encoder encoder(device.Get(),width,height,fps);
                DetachOnExit detach;std::unique_ptr<MonitorCapture> capture;
                ComPtr<ID3D11RenderTargetView> rtv;
                if(pattern)winrt::check_hresult(device->CreateRenderTargetView(encoder.texture(),nullptr,&rtv));
                else {for(int retry=0;retry<30&&detach.name.empty();++retry){detach.name=findDisplay(false);
                    if(detach.name.empty())std::this_thread::sleep_for(std::chrono::milliseconds(100));}
                    capture=std::make_unique<MonitorCapture>(device.Get(),configureDisplay(detach.name,width,height,fps),fps);}
                auto csd=encoder.configuration();std::vector<unsigned char> config(20+csd.size());
                addi::put(config,0,1,4);addi::put(config,4,width,4);addi::put(config,8,height,4);addi::put(config,12,fps,4);addi::put(config,16,csd.size(),4);
                std::copy(csd.begin(),csd.end(),config.begin()+20);
                UINT64 session=GetTickCount64();UINT sequence=1;
                sendPacket(client.value,addi::Type::config,config,session,sequence++,0);
                std::cout<<"Connected: "<<width<<'x'<<height<<" @ "<<fps<<" HEVC"<<std::endl;
                UINT64 frames=0,bytes=0,captured=0;auto start=Clock::now(),nextFrame=start,lastReport=start;
                while(!stopping){
                    if(seconds>0&&Clock::now()-hostStart>std::chrono::seconds(seconds))break;
                    std::this_thread::sleep_until(nextFrame);
                    auto now=Clock::now();nextFrame=std::max(nextFrame+std::chrono::microseconds(1000000/fps),now);
                    winrt::Windows::Graphics::Capture::Direct3D11CaptureFrame frame{nullptr};ComPtr<ID3D11Texture2D> texture;
                    if(pattern){
                        float color[]={float((frames%fps))/fps,0.15f,float((frames/(fps*2))%2)*0.7f,1};
                        context->ClearRenderTargetView(rtv.Get(),color);
                    }else{
                        frame=capture->next(std::chrono::milliseconds(frames?0:100));
                        if(frame){texture=MonitorCapture::texture(frame);++captured;}
                        else if(!frames){if(Clock::now()-start>std::chrono::seconds(10))throw std::runtime_error("No desktop frames captured");continue;}
                    }
                    UINT64 pts=std::chrono::duration_cast<std::chrono::microseconds>(Clock::now()-start).count();
                    auto encoded=encoder.encode(texture.Get(),pts,frames==0);
                    if(frame)frame.Close();
                    sendPacket(client.value,addi::Type::video,encoded,session,sequence++,pts);++frames;bytes+=encoded.size();
                    if(Clock::now()-lastReport>std::chrono::seconds(3)){
                        double elapsed=std::chrono::duration<double>(Clock::now()-start).count();
                        std::cout<<"frames="<<frames<<" avg_fps="<<frames/elapsed<<" captured_fps="<<captured/elapsed<<" Mbps="<<bytes*8/elapsed/1e6<<std::endl;lastReport=Clock::now();
                    }
                }
            }catch(const winrt::hresult_error& e){reportError(winrt::to_string(e.message()));}
            catch(const std::exception& e){reportError(e.what());}
        }
        return 0;
    }catch(const winrt::hresult_error& e){std::cerr<<winrt::to_string(e.message())<<'\n';return 1;}
    catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
