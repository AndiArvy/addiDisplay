// SPDX-FileCopyrightText: 2026 AndiArvy
// SPDX-License-Identifier: GPL-3.0-only
// See LICENSE and NOTICE for the license and attribution terms.

#include <winsock2.h>
#include <ws2tcpip.h>
#include "stream-encoder.hpp"
#include "capture.hpp"
#include "../common/quality.hpp"
#include "../common/frame_timeline.hpp"
#include "../common/display_recovery.hpp"
#include "../common/stream_health.hpp"
#include "display.hpp"
#include "pacing.hpp"
#include "transport.hpp"
#include "usb-speed.hpp"
#include "software-touch.hpp"
#include "pointer-touch.hpp"
#include "../common/protocol.hpp"
#include "../common/display-controls.hpp"
#include <dxgi1_4.h>
#include <chrono>
#include <thread>
#include <fstream>
#include <iostream>
#include <memory>
#include <atomic>
#include <charconv>
#include <sstream>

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
void receive(Channel& channel,std::span<unsigned char> bytes){channel.receive(bytes);}
void sendPacket(Channel& channel,addi::Type type,std::span<const unsigned char> payload,UINT64 session,UINT sequence,UINT64 pts){
    if(payload.size()>addi::max_payload)throw std::runtime_error("Encoded frame exceeds protocol limit");
    auto header=addi::encode({type,static_cast<UINT>(payload.size()),session,sequence,1,pts});
    if(channel.usb){channel.send(header);channel.send(payload);}
    else{
        // Submit one TCP frame instead of splitting each header into a tiny TLS
        // record/packet at the relay. USB retains its existing transfer framing.
        auto& packet=channel.sendBuffer;
        packet.clear();packet.reserve(header.size()+payload.size());
        packet.insert(packet.end(),header.begin(),header.end());packet.insert(packet.end(),payload.begin(),payload.end());
        channel.send(packet);
    }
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
HMONITOR currentMonitor(const std::wstring& name){
    struct Search{std::wstring name;HMONITOR monitor=nullptr;} search{name};
    EnumDisplayMonitors(nullptr,nullptr,[](HMONITOR h,HDC,LPRECT,LPARAM data)->BOOL{
        auto* s=reinterpret_cast<Search*>(data);MONITORINFOEXW info{};info.cbSize=sizeof(info);
        if(GetMonitorInfoW(h,&info)&&s->name==info.szDevice)s->monitor=h;return TRUE;
    },reinterpret_cast<LPARAM>(&search));
    return search.monitor;
}
std::unique_ptr<MonitorCapture> startMonitorCapture(ID3D11Device* device,const std::wstring& name,UINT width,UINT height,UINT fps,int attempts=30){
    // SetDisplayConfig completes before the compositor's capture target always
    // settles. Re-enumerate on every attempt; HMONITOR can change with the mode.
    for(int attempt=0;attempt<attempts&&!stopping;++attempt){
        auto monitor=currentMonitor(name);DEVMODEW mode{};mode.dmSize=sizeof(mode);
        if(monitor&&EnumDisplaySettingsW(name.c_str(),ENUM_CURRENT_SETTINGS,&mode)&&
           mode.dmPelsWidth==width&&mode.dmPelsHeight==height&&mode.dmDisplayFrequency==fps){
            try{return std::make_unique<MonitorCapture>(device,monitor);}
            catch(const winrt::hresult_error& error){
                if(attempt+1==attempts)throw;
                std::cout<<"Capture startup retry="<<(attempt+1)<<" hresult=0x"<<std::hex
                    <<static_cast<unsigned long>(error.code().value)<<std::dec<<std::endl;
            }
        }
        if(attempt+1<attempts)std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    throw std::runtime_error("Virtual monitor did not become ready for the requested mode");
}
struct DetachOnExit {
    std::wstring name;
    bool saved=false;
    ~DetachOnExit(){if(!name.empty()){
        addi::detachMonitor(saved);
    }}
};
unsigned parseQualityOption(std::string_view value,unsigned minimum,unsigned maximum,std::string_view option){
    unsigned number=0;
    const auto end=value.data()+value.size();
    const auto result=std::from_chars(value.data(),end,number);
    if(result.ec!=std::errc{}||result.ptr!=end||number<minimum||number>maximum)
        throw std::invalid_argument(std::string(option)+" must be a whole number between "+std::to_string(minimum)+" and "+std::to_string(maximum));
    return number;
}
int main(int argc,char** argv){
    try {
        std::string streaming="legacy",placement="right";
        std::string token,usbPath,resolution="native",quality="balanced",preferredEncoder="auto";
        bool temporary=false,pattern=false,list=false,directUsb=false,usbList=false,controlledTcp=false,usbAuto=false,pointerTouch=false,softwareTouch=false,touchStatus=false,encoderCheck=false,displayStatus=false;
        int seconds=0,targetFps=120,port=27183;
        unsigned manual=0,qualityPercent=0,maxBandwidth=0,latency=0;
        bool eco=false,liveTouch=false,pointerDefault=false,sharedControls=false;
        unsigned selectedPreset=0,rejectedRates=0,savedCap=120,savedManual=40;
        for(int i=1;i<argc;++i){std::string a=argv[i];
            if(a=="--token"&&i+1<argc)token=argv[++i];
            else if(a=="--seconds"&&i+1<argc)seconds=std::stoi(argv[++i]);
            else if(a=="--test-pattern")pattern=true;
            else if(a=="--temporary-mode")temporary=true;
            else if(a=="--list")list=true;
            else if(a=="--usb")directUsb=true;
            else if(a=="--usb-list")usbList=true;
            else if(a=="--usb-auto")usbAuto=true;
            else if(a=="--usb-path"&&i+1<argc)usbPath=argv[++i];
            else if(a=="--resolution"&&i+1<argc)resolution=argv[++i];
            else if(a=="--fps"&&i+1<argc)targetFps=std::stoi(argv[++i]);
            else if(a=="--streaming-quality"&&i+1<argc)streaming=argv[++i];
            else if(a=="--target-mbps"&&i+1<argc)manual=parseQualityOption(argv[++i],3,120,a);
            else if(a=="--placement"&&i+1<argc)placement=argv[++i];
            else if(a=="--quality"&&i+1<argc)quality=argv[++i];
            else if(a=="--live-touch")liveTouch=true;
            else if(a=="--eco")eco=true;
            else if(a=="--pointer-default")pointerDefault=true;
            else if(a=="--quick-preset"&&i+1<argc){
                selectedPreset=parseQualityOption(argv[++i],0,6,a);
                sharedControls=true;
            }
            else if(a=="--rejected-rates"&&i+1<argc)rejectedRates=parseQualityOption(argv[++i],0,63,a);
            else if(a=="--saved-manual"&&i+1<argc)savedManual=parseQualityOption(argv[++i],3,120,a);
            else if(a=="--saved-cap"&&i+1<argc)savedCap=parseQualityOption(argv[++i],3,120,a);
            else if(a=="--latency"&&i+1<argc){
                std::string mode=argv[++i];
                if(mode=="fast")latency=addi::latency_fast;
                else if(mode=="smooth")latency=addi::latency_smooth;
                else if(mode=="adaptive")latency=addi::latency_adaptive;
                else if(mode=="balanced")latency=0;
                else throw std::invalid_argument("Expected fast, balanced, smooth or adaptive");
            }
            else if(a=="--image-quality"&&i+1<argc)qualityPercent=parseQualityOption(argv[++i],1,100,a);
            else if(a=="--max-bandwidth"&&i+1<argc)maxBandwidth=parseQualityOption(argv[++i],addi::StreamQuality::minBandwidth,addi::StreamQuality::maxBandwidth,a);
            else if(a=="--port"&&i+1<argc)port=std::stoi(argv[++i]);
            else if(a=="--control")controlledTcp=true;
            else if(a=="--pointer-touch"||a=="--touch")pointerTouch=true;
            else if(a=="--software-touch")softwareTouch=true;
            else if(a=="--touch-status")touchStatus=true;
            else if(a=="--encoder-check")encoderCheck=true;
            else if(a=="--display-status")displayStatus=true;
            else if(a=="--encoder"&&i+1<argc)preferredEncoder=argv[++i];
            else throw std::runtime_error("Usage: addi-host --token <32 hex chars> [--image-quality 1..100] [--max-bandwidth 3..120] [--quality auto|wireless|balanced|high|maximum] [--encoder auto|nvenc|nvenc-p1|nvenc-p3|intel|amd] [--pointer-touch | --software-touch] [--test-pattern] [--seconds N] | --encoder-check [--encoder <choice>] | --display-status | --list | --touch-status");
        }
        SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        if(usbList){listNativeUsb();return 0;}
        if(displayStatus){
            std::cout<<(addi::displayDriverPresent()?"ready":"unavailable")<<std::endl;
            return 0;
        }
        if(preferredEncoder!="auto"&&preferredEncoder!="nvenc"&&preferredEncoder!="nvenc-p1"&&
            preferredEncoder!="nvenc-p3"&&preferredEncoder!="intel"&&preferredEncoder!="amd")
            throw std::runtime_error("Encoder must be auto, nvenc, nvenc-p1, nvenc-p3, intel, or amd");
        if(encoderCheck){
            winrt::init_apartment(winrt::apartment_type::multi_threaded);
            addi::StreamEncoder encoder(1280,720,60,8000000,true,preferredEncoder);
            if(encoder.configuration().empty())throw std::runtime_error("HEVC encoder did not provide decoder configuration");
            ComPtr<ID3D11RenderTargetView> view;
            winrt::check_hresult(encoder.device->CreateRenderTargetView(encoder.texture(),nullptr,&view));
            const float color[]{0.25f,0.5f,0.75f,1.f};
            encoder.context->ClearRenderTargetView(view.Get(),color);
            auto encoded=std::make_shared<std::atomic<unsigned>>(0);
            encoder.startOutput([encoded](addi::Encoder::Output&& frame){if(!frame.bytes.empty())++*encoded;});
            for(unsigned attempt=0;attempt<8;++attempt){
                encoder.submit(nullptr,attempt*1000000ull/60,attempt==0,true);
                std::this_thread::sleep_for(std::chrono::milliseconds(16));
            }
            encoder.finish();
            if(!encoded->load())throw std::runtime_error("HEVC encoder did not produce a test frame");
            std::cout<<"backend="<<encoder.backend;
            if(!encoder.preset.empty())std::cout<<" preset="<<encoder.preset;
            std::cout<<std::endl;
            if(!encoder.fallback.empty())std::cout<<"Encoder fallback: "<<encoder.fallback<<std::endl;
            return 0;
        }
        if(touchStatus){
            const auto paths=addi::touchInterfacePaths();
            std::cout<<"Touch: "<<(paths.empty()?addi::unavailableTouchDriver():"Windows found the native touch driver interface.")<<std::endl;
            return 0;
        }
        auto imageSettings=addi::StreamQuality::fromPreset(quality); // Validate before opening any streaming resources.
        if(qualityPercent)imageSettings.percent=qualityPercent;
        if(maxBandwidth)imageSettings.bandwidth=maxBandwidth;
        if((qualityPercent||maxBandwidth)&&quality!="auto")quality="custom";
        if((streaming=="custom")!=(manual!=0) || (manual && maxBandwidth) || (streaming!="legacy" && qualityPercent))
            throw std::invalid_argument("Use only --target-mbps for Custom or --max-bandwidth for automatic quality");
        imageSettings.streamingTarget(streaming,1280,720,60,manual);
        if(placement!="right"&&placement!="left"&&placement!="above"&&placement!="below")
            throw std::invalid_argument("Invalid monitor placement");
        if(port<0||port>65535)throw std::runtime_error("Invalid loopback port");
        const auto initialDivisor=addi::resolutionId(resolution);
        if(targetFps!=0&&!addi::validRate(targetFps))throw std::runtime_error("Invalid initial USB frame rate");
        if(list){findDisplay(true);
            try{
                auto saved=addi::Topology::query(QDC_DATABASE_CURRENT);
                std::wcout<<L"Saved addiDisplay path: "<<(saved.removeVirtual()?L"active":L"inactive")<<L'\n';
            }catch(const std::exception&){std::wcout<<L"Saved display configuration unavailable\n";}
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
        const auto instance=CreateMutexW(nullptr,FALSE,L"Local\\addiDisplayStreamHost");
        if(!instance||GetLastError()==ERROR_ALREADY_EXISTS)throw std::runtime_error("Another addiDisplay host is running");
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        WSADATA data{};if(WSAStartup(MAKEWORD(2,2),&data))throw std::runtime_error("Winsock startup failed");
        SetConsoleCtrlHandler(stopHandler,TRUE);
        HANDLE stopEvent=CreateEventW(nullptr,TRUE,FALSE,(L"Local\\addiDisplayStop-"+std::to_wstring(GetCurrentProcessId())).c_str());
        if(!stopEvent)throw std::runtime_error("Cannot create stop event");
        // A private pipe inherited only from the owning controller. EOF
        // also retires the virtual display if the controller exits unexpectedly.
        // Include a revision so rapid Off/On still retires a held gesture.
        // Bit 0 enables injection. Bit 1 remembers Pointer even while disabled.
        std::atomic<unsigned> touchMode=softwareTouch?1u:pointerTouch?3u:pointerDefault?2u:0u;
        std::jthread stopWatcher([stopEvent,liveTouch,&touchMode](std::stop_token stop){
            while(!stop.stop_requested()&&!stopping){
                if(liveTouch){
                    HANDLE pipe=GetStdHandle(STD_INPUT_HANDLE);
                    DWORD available=0,read=0;
                    if(!PeekNamedPipe(pipe,nullptr,0,nullptr,&available,nullptr)){stopping=true;break;}
                    if(available){
                        char command=0;
                        if(!ReadFile(pipe,&command,1,&read,nullptr)||read!=1){stopping=true;break;}
                        if(command=='0'||command=='W'||command=='P'){
                            auto old=touchMode.load();
                            while(!touchMode.compare_exchange_weak(old,((old&~3u)+4u)|
                                (command=='0'?(old&2u):command=='P'?3u:1u))){}
                        }
                    }
                }
                if(WaitForSingleObject(stopEvent,liveTouch?5:200)==WAIT_OBJECT_0){stopping=true;break;}
            }
            CloseHandle(stopEvent);
        });
        Socket listener(directUsb?INVALID_SOCKET:socket(AF_INET,SOCK_STREAM,IPPROTO_TCP));
        if(!directUsb){
            BOOL exclusive=TRUE;setsockopt(listener.value,SOL_SOCKET,SO_EXCLUSIVEADDRUSE,reinterpret_cast<char*>(&exclusive),sizeof(exclusive));
            sockaddr_in address{};address.sin_family=AF_INET;address.sin_addr.s_addr=htonl(INADDR_LOOPBACK);address.sin_port=htons(static_cast<u_short>(port));
            if(bind(listener.value,reinterpret_cast<sockaddr*>(&address),sizeof(address))||listen(listener.value,1))throw std::runtime_error("Loopback port already in use");
            int addressSize=sizeof(address);if(getsockname(listener.value,reinterpret_cast<sockaddr*>(&address),&addressSize))throw std::runtime_error("Cannot read loopback port");port=ntohs(address.sin_port);
        }
        if(directUsb)std::cout<<"Listening on native USB accessory; source=";
        else std::cout<<"Listening on loopback:"<<port<<"; source=";
        std::cout<<(pattern?"TEST PATTERN":"addiDisplay extended desktop")<<std::endl;
        std::shared_ptr<addi::usb::Device> usbDevice;
        std::wstring selectedUsbPath(usbPath.begin(),usbPath.end());
        auto hostStart=Clock::now();
        std::optional<Clock::time_point> usbReady;
        while(!stopping){
            if(seconds>0&&Clock::now()-hostStart>std::chrono::seconds(seconds))break;
            std::unique_ptr<Channel> connection;
            if(directUsb){
                if(!usbDevice)usbDevice=connectNativeUsb(selectedUsbPath,stopping,usbAuto);
                if(!usbDevice)break;
                if(!usbReady)usbReady=Clock::now();
                std::cout<<"USB link: "<<addi::usb::linkSpeed(selectedUsbPath)<<std::endl;
                connection=std::make_unique<Channel>(usbDevice);
            }else{
                fd_set readable;FD_ZERO(&readable);FD_SET(listener.value,&readable);timeval timeout{0,250000};
                if(select(0,&readable,nullptr,nullptr,&timeout)<=0)continue;
                auto socket=accept(listener.value,nullptr,nullptr);if(socket==INVALID_SOCKET)continue;
                connection=std::make_unique<Channel>(socket);
            }
            auto& client=*connection;
            bool paired=false;
            auto reportError=[&](std::string message){
                std::cerr<<"Session: "<<message<<std::endl;
                if(paired)try{message.resize(std::min<size_t>(message.size(),1024));
                    sendPacket(client,addi::Type::error,{reinterpret_cast<const unsigned char*>(message.data()),message.size()},0,0,0);
                }catch(...){}
            };
            try {
                if(!directUsb){
                    DWORD sendTimeout=1500,readTimeout=5000;BOOL noDelay=TRUE;
                    setsockopt(client.socket,SOL_SOCKET,SO_SNDTIMEO,reinterpret_cast<char*>(&sendTimeout),sizeof(sendTimeout));
                    setsockopt(client.socket,SOL_SOCKET,SO_RCVTIMEO,reinterpret_cast<char*>(&readTimeout),sizeof(readTimeout));
                    setsockopt(client.socket,IPPROTO_TCP,TCP_NODELAY,reinterpret_cast<char*>(&noDelay),sizeof(noDelay));
                    if(controlledTcp){
                        int sendBuffer=32768;
                        if(setsockopt(client.socket,SOL_SOCKET,SO_SNDBUF,reinterpret_cast<const char*>(&sendBuffer),sizeof(sendBuffer)))
                            throw std::runtime_error("Cannot bound native Wi-Fi send buffer");
                    }
                }else{
                    client.usb->handshakeRead(true);
                    std::array<unsigned char,40> prelude{};std::copy(token.begin(),token.end(),prelude.begin());
                    addi::put(prelude,32,initialDivisor,4);addi::put(prelude,36,targetFps,4);
                    sendPacket(client,addi::Type::hello,prelude,0,0,0);
                }
                std::array<unsigned char,addi::header_size> wire{};addi::Header hello;
                for(unsigned skipped=0;;++skipped){
                    receive(client,wire);hello=addi::decode(wire);
                    if(!directUsb||!addi::staleUsbControl(hello)||skipped>=32)break;
                    std::array<unsigned char,addi::WifiFeedback::pipelineSize> old{};
                    if(hello.payload_size)receive(client,std::span(old).first(hello.payload_size));
                }
                if(hello.type!=addi::Type::hello||hello.payload_size!=48||hello.session!=0)throw std::runtime_error("Invalid hello");
                std::array<unsigned char,48> body{};receive(client,body);
                unsigned mismatch=0;for(int i=0;i<32;++i)mismatch|=body[i]^static_cast<unsigned char>(token[i]);
                if(mismatch)throw std::runtime_error("Pairing token mismatch");
                paired=true;
                const auto authenticated=Clock::now();
                if(directUsb){
                    client.usb->handshakeRead(false);
                    std::cout<<"USB Android HELLO: after_ready_ms="
                        <<std::chrono::duration_cast<std::chrono::milliseconds>(authenticated-*usbReady).count()<<std::endl;
                    usbReady.reset();
                }
                auto requested=addi::requestedMode(std::span(body).subspan(32));
                const bool touchRequested=!pattern&&(liveTouch||pointerTouch||softwareTouch);
                const bool metrics=(hello.timestamp_us&addi::stream_metrics)!=0;
                if(controlledTcp||(!directUsb&&(metrics||(touchRequested&&(hello.timestamp_us&addi::native_touch))))){
                    // The bounded hello read is over. A healthy control channel
                    // is normally idle; shutdown(SD_RECEIVE) cancels it on stop.
                    DWORD idleTimeout=0;
                    if(setsockopt(client.socket,SOL_SOCKET,SO_RCVTIMEO,reinterpret_cast<const char*>(&idleTimeout),sizeof(idleTimeout)))
                        throw std::runtime_error("Cannot clear authenticated TCP control idle timeout");
                }
                const bool sync=sharedControls&&!pattern&&(hello.timestamp_us&addi::shared_controls_hello);
                const bool quick=(directUsb||sync)&&!pattern&&(hello.timestamp_us&addi::quick_presets);
                const auto preset=addi::requestedPreset(hello.timestamp_us,quick);
                const bool autoFps=((hello.timestamp_us>>13)&7)==7;
                bool changed=requested.divisor!=initialDivisor||(autoFps?0u:requested.fps)!=static_cast<unsigned>(targetFps);
                addi::DisplayControls display{changed?0u:selectedPreset,latency,eco,streaming,
                    manual?savedCap:imageSettings.bandwidth,manual?manual:savedManual};
                if(preset)display.select(preset);
                if(sync)display.apply(hello.timestamp_us);
                auto sessionSettings=imageSettings;
                sessionSettings.bandwidth=display.cap;
                if(sync&&display.quality=="legacy"){
                    display.manual=sessionSettings.targetMbps(requested.width);
                    display.quality="custom";
                }
                const auto sessionQuality=display.quality;
                const auto sessionLatency=display.timing;
                const bool sessionEco=display.eco;
                const auto controls=display.encode(addi::panelLimit(hello.timestamp_us),rejectedRates);
                std::cout<<"Device: native_width="<<requested.nativeWidth<<" native_height="<<requested.nativeHeight
                    <<" temporary_modes="<<((hello.timestamp_us&addi::temporary_mode)?1:0)
                    <<" max_fps="<<addi::panelLimit(hello.timestamp_us)<<" auto_fps="<<autoFps<<" rate_mask="<<addi::rateMask(hello.timestamp_us)<<" mode_id="<<requested.divisor<<" quick="<<preset
                    <<" android_build="<<((hello.timestamp_us>>16)&65535)<<std::endl;
                UINT width=requested.width,height=requested.height,fps=requested.fps;
                // Existing drivers enumerate Native/Half/Quarter. Present new sizes as the monitor base.
                // Capture binds to the virtual scanout. Only the encode timeline runs at the lower cadence.
                const UINT monitorHz=addi::monitorRate(fps);
                const bool scaled=requested.divisor>4;
                if(!pattern)addi::configureDriver(scaled?width:requested.nativeWidth,scaled?height:requested.nativeHeight);
                const auto targetMbps=sessionSettings.streamingTarget(sessionQuality,width,height,fps,display.manual);
                addi::StreamEncoder encoder(width,height,fps,targetMbps*1000000u,controlledTcp,preferredEncoder,directUsb);
                auto& device=encoder.device;
                auto& context=encoder.context;
                DetachOnExit detach;std::unique_ptr<MonitorCapture> capture;
                ComPtr<ID3D11RenderTargetView> rtv;
                if(pattern)winrt::check_hresult(device->CreateRenderTargetView(encoder.texture(),nullptr,&rtv));
                else {for(int retry=0;retry<30&&detach.name.empty();++retry){detach.name=findDisplay(false);
                    if(detach.name.empty())std::this_thread::sleep_for(std::chrono::milliseconds(100));}
                    if(detach.name.empty())throw std::runtime_error("Virtual monitor is not ready");
                    detach.name=addi::extendMonitor(width,height,monitorHz,placement,detach.saved);
                    std::cout<<"Display layout: "<<(detach.saved?"saved for session":"temporary")<<std::endl;
                    capture=startMonitorCapture(device.Get(),detach.name,width,height,monitorHz);
                    std::cout<<"Capture: min_interval_us="<<capture->intervalTicks()/10.0
                        <<" interval_control="<<(capture->intervalSupported()?"supported":"unavailable")<<std::endl;}
                const bool touchEnabled=touchRequested&&(hello.timestamp_us&addi::native_touch);
                const bool notifyTouch=touchEnabled&&liveTouch&&(hello.timestamp_us&addi::live_touch_hello);
                const bool touchAck=notifyTouch&&(hello.timestamp_us&addi::touch_ack_hello);
                if(touchRequested&&!touchEnabled)std::cout<<"Touch: Update the Android receiver for touch input."<<std::endl;
                const bool feedbackEnabled=controlledTcp&&!directUsb&&(hello.timestamp_us&addi::wifi_feedback);
                const auto features=(sync?addi::shared_controls_config:0u)|(notifyTouch?addi::live_touch_config:0u)|(touchEnabled?addi::native_touch:0)|(feedbackEnabled?addi::wifi_feedback:0)|
                    (touchAck?addi::touch_ack_config:0u)|((pattern||temporary) && (hello.timestamp_us&addi::temporary_mode)?addi::temporary_mode:0)|
                    (quick?addi::quick_presets:0)|addi::timingFeatures(hello.timestamp_us,sessionLatency);
                const bool pipeline=(features&addi::pipeline_feedback)!=0;
                auto csd=encoder.configuration();std::vector<unsigned char> config(20+csd.size()+(features?4:0)+(sync?controls.size():0));
                addi::put(config,0,1,4);addi::put(config,4,width,4);addi::put(config,8,height,4);addi::put(config,12,fps,4);addi::put(config,16,csd.size(),4);
                std::copy(csd.begin(),csd.end(),config.begin()+20);
                if(features)addi::put(config,20+csd.size(),features,4);
                if(sync)std::copy(controls.begin(),controls.end(),config.end()-controls.size());
                UINT64 session=GetTickCount64();UINT sequence=1;
                std::unique_ptr<SessionControl> control;
                if(directUsb||controlledTcp||touchEnabled||metrics)
                    control=std::make_unique<SessionControl>(client,session,touchEnabled,feedbackEnabled||metrics,metrics,
                        (features&addi::render_feedback)!=0,pipeline,touchMode,sync&&notifyTouch,touchAck);
                sendPacket(client,addi::Type::config,config,session,sequence++,0);
                const auto configured=Clock::now();
                // Older receivers start immediately. A pipeline-capable receiver signals
                // after MediaCodec.start so HEVC data cannot pile up during setup.
                if(pipeline){
                    while(!control->ready&&!control->stopped&&!stopping&&Clock::now()-configured<std::chrono::seconds(1))
                        std::this_thread::sleep_for(std::chrono::milliseconds(1));
                    if(stopping)continue;
                    if(control->stopped)throw std::runtime_error("Receiver stopped during decoder setup");
                }
                const auto decoderWait=Clock::now()-configured;
                auto touchState=std::make_shared<std::atomic<unsigned>>(0);
                unsigned applied=~0u;
                auto updateTouch=[&]{
                    if(!touchEnabled)return;
                    if(control->touchFailed.exchange(false)){
                        auto old=applied;
                        touchMode.compare_exchange_strong(old,(applied+4u)&~1u);
                    }
                    const unsigned revision=touchMode.load();
                    if(revision==applied)return;
                    applied=revision;
                    auto mode=revision&3u;
                    control->setTouch(nullptr);
                    try{
                        if(mode==1)control->setTouch(std::make_unique<addi::SoftwareTouch>(currentMonitor(detach.name),detach.name),revision);
                        if(mode==3)control->setTouch(std::make_unique<addi::PointerTouch>(currentMonitor(detach.name),detach.name),revision);
                        std::cout<<"Touch: "<<(mode==1?"Windows Touch is active.":mode==3?"Pointer is active.":"Off")<<std::endl;
                    }catch(const std::exception& error){
                        mode&=~1u;
                        auto old=revision;
                        if(touchMode.compare_exchange_strong(old,revision&~1u))applied=revision&~1u;
                        std::cout<<"Touch: "<<error.what()<<std::endl;
                    }
                    *touchState=(revision&~3u)|mode;
                    std::cout<<"Touch mode: "<<mode<<std::endl;
                };
                updateTouch();
                if(sync)std::cout<<"Controls: preset="<<display.preset<<" quality="<<display.qualityId()
                    <<" eco="<<display.eco<<" timing="<<display.timingId()<<" cap="<<display.cap
                    <<" manual="<<display.manual<<std::endl;
                std::cout<<"Connected: "<<width<<'x'<<height<<" @ "<<fps<<" HEVC"<<std::endl;
                std::cout<<"Encoder: backend="<<encoder.backend<<" slots="<<encoder.capacity();
                if(!encoder.preset.empty())std::cout<<" preset="<<encoder.preset<<" multi_pass="<<encoder.multiPass<<" gop=infinite";
                std::cout<<" pacing=slot_grid quality="<<(quality=="auto"||sessionQuality=="legacy"?quality:sessionQuality)<<" bitrate_mbps="<<encoder.bitrate()/1000000<<std::endl;
                if(!encoder.fallback.empty())std::cout<<"Encoder fallback: "<<encoder.fallback<<std::endl;
                struct Statistics {
                    UINT64 frames=0,bytes=0,captured=0,previousFrames=0,previousCaptured=0,previousBytes=0,keyframes=0;
                    double encodeMs=0,submitMs=0,sendMs=0,copyMs=0;
                    std::atomic<UINT64> dropped=0;
                    std::mutex windowMutex;
                    addi::DeliveryWindow window;
                    Clock::time_point start=Clock::now(),lastReport=start;
                };
                auto stats=std::make_shared<Statistics>();
                // The encoder owns this callback until its output thread is joined.
                const unsigned encoderId=encoder.backend=="NVENC"?(encoder.preset=="P1"?1u:2u):encoder.backend=="Intel"?3u:4u;
                encoder.startOutput([stats,session,sequence,channel=&client,metrics,encoderId,pipeline,notifyTouch,sync,touchAck,touchState,last=~0u](addi::Encoder::Output&& output) mutable {
                    // Serialize the update on the sole video writer.
                    if(notifyTouch){
                        unsigned state=touchState->load();
                        if(last!=state){
                            const unsigned char value=static_cast<unsigned char>(state&(sync?3u:1u));
                            sendPacket(*channel,addi::Type::capabilities,{&value,1},session,sequence++,touchAck?addi::touchRevision(state):0);
                            last=state;
                        }
                    }
                    auto sendStart=Clock::now();sendPacket(*channel,addi::Type::video,output.bytes,session,sequence++,output.timestamp);
                    const auto sendTime=Clock::now()-sendStart;
                    stats->sendMs+=std::chrono::duration<double,std::milli>(sendTime).count();
                    if(pipeline){
                        std::lock_guard lock(stats->windowMutex);
                        stats->window.record(output.fresh,static_cast<UINT64>(output.latencyMs*1000),
                            std::chrono::duration_cast<std::chrono::microseconds>(sendTime).count(),
                            static_cast<UINT64>(output.timings.copyMs*1000),output.bytes.size(),
                            static_cast<UINT64>(output.submitMs*1000),static_cast<UINT64>(output.timings.outputQueueMs*1000),
                            static_cast<UINT64>(output.timings.waitMs*1000));
                    }
                    ++stats->frames;stats->bytes+=output.bytes.size();if(output.fresh)++stats->captured;
                    if(output.keyframe)++stats->keyframes;
                    stats->encodeMs+=output.latencyMs;stats->submitMs+=output.submitMs;stats->copyMs+=output.timings.copyMs;
                    auto now=Clock::now();
                    if(now-stats->lastReport>std::chrono::seconds(3)){
                        double elapsed=std::chrono::duration<double>(now-stats->start).count();
                        double interval=std::chrono::duration<double>(now-stats->lastReport).count();
                        auto sent=stats->frames-stats->previousFrames,fresh=stats->captured-stats->previousCaptured;
                        std::cout<<"frames="<<stats->frames<<" avg_fps="<<stats->frames/elapsed<<" captured_fps="<<stats->captured/elapsed
                            <<" recent_fps="<<sent/interval<<" recent_capture_fps="<<fresh/interval
                            <<" repeated_fps="<<(sent-fresh)/interval<<" encode_ms="<<stats->encodeMs/sent
                            <<" submit_ms="<<stats->submitMs/sent<<" copy_ms="<<stats->copyMs/sent<<" send_ms="<<stats->sendMs/sent
                            <<" dropped_raw="<<stats->dropped.load()<<" keyframes="<<stats->keyframes<<" Mbps="<<stats->bytes*8/elapsed/1e6
                            <<" sample_s="<<elapsed<<" recent_mbps="<<(stats->bytes-stats->previousBytes)*8/interval/1e6<<std::endl;
                        if(metrics){
                            std::array<unsigned char,28> data{};
                            auto field=[&](size_t offset,double value){
                                addi::put(data,offset,static_cast<UINT>(std::clamp(value+0.5,0.0,2147483647.0)),4);
                            };
                            field(0,sent*1000.0/interval);field(4,fresh*1000.0/interval);
                            field(8,stats->encodeMs*1000/sent);field(12,stats->sendMs*1000/sent);
                            field(16,(stats->bytes-stats->previousBytes)*8.0/interval/1000);
                            field(20,static_cast<double>(stats->dropped.load()));field(24,encoderId);
                            sendPacket(*channel,addi::Type::stats,data,session,sequence++,0);
                        }
                        stats->previousFrames=stats->frames;stats->previousCaptured=stats->captured;
                        stats->previousBytes=stats->bytes;
                        stats->encodeMs=stats->submitMs=stats->copyMs=stats->sendMs=0;stats->lastReport=now;
                    }
                });
                UINT64 submitted=0;auto start=Clock::now();
                auto previousReport=start;
                unsigned previousDrops=0,previousHostDrops=0,previousMissed=0;
                addi::FrameTimeline timeline(fps);FramePacer pacer;
                addi::IdleCadence idleCadence;
                addi::DisplayRecovery recovery;
                auto nextMonitorCheck=start;
                auto checkDisplay=[&](Clock::time_point now){
                    if(pattern||now<nextMonitorCheck)return;
                    nextMonitorCheck=now+std::chrono::milliseconds(250);
                    using Action=addi::DisplayRecovery::Action;
                    auto action=recovery.poll(now,capture&&capture->matches(detach.name));
                    if(action==Action::none)return;
                    if(action==Action::suspend||action==Action::stop){
                        if(touchEnabled)control->setTouch(nullptr);
                        capture.reset();
                        std::cout<<(action==Action::stop?"Display recovery: stopped":"Display recovery: waiting")<<std::endl;
                        return;
                    }
                    // Keep the transport, encoder, video timeline and negotiated
                    // mode. Release the old WGC session before changing topology.
                    try{
                        if(action==Action::reopen){
                            std::cout<<"Display recovery: attempt "<<recovery.attempts()<<std::endl;
                            detach.name=addi::extendMonitor(width,height,monitorHz,placement,detach.saved,true);
                            recovery.binding();
                        }
                        if(stopping||(control&&control->stopped))return;
                        capture=startMonitorCapture(device.Get(),detach.name,width,height,monitorHz,1);
                        recovery.opened(Clock::now());
                    }catch(const std::exception& error){
                        std::cout<<"Display recovery: retry failed: "<<error.what()<<std::endl;
                    }catch(const winrt::hresult_error& error){
                        std::cout<<"Display recovery: capture failed: "<<winrt::to_string(error.message())<<std::endl;
                    }
                };
                addi::WifiQuality adaptive(width,targetMbps);
                addi::UsbQuality usbQuality(targetMbps,sessionSettings.bandwidth);
                bool usbAutoQuality=directUsb && pipeline && sessionQuality=="auto";
                bool adjusting=feedbackEnabled&&quality=="auto";
                bool awaitingUsbRender=directUsb;
                if(quality=="auto"&&!feedbackEnabled)std::cout<<"Wi-Fi quality: feedback unavailable"<<std::endl;
                while(!stopping&&(!control||!control->stopped)){
                    checkDisplay(Clock::now());
                    if(!recovery.suspended())updateTouch();
                    encoder.check();
                    if(seconds>0&&Clock::now()-hostStart>std::chrono::seconds(seconds))break;
                    if(feedbackEnabled||metrics)if(auto feedback=control->takeFeedback()){
                        if(awaitingUsbRender&&feedback->renderedMilliFps>0){
                            awaitingUsbRender=false;
                            std::cout<<"USB first render feedback: after_hello_ms="
                                <<std::chrono::duration_cast<std::chrono::milliseconds>(feedback->received-authenticated).count()
                                <<" first_render_us="<<feedback->firstRenderUs<<std::endl;
                        }
                        unsigned current=encoder.bitrate()/1000000;
                        auto next=current;
                        if(idleCadence.idle())adaptive.resetSamples();
                        else if(adjusting)next=adaptive.update(current,fps,feedback->renderedMilliFps,
                            feedback->arrivalDelayMs,feedback->renderGapMs,feedback->preset==3);
                        if(next!=current&&!encoder.setBitrate(next*1000000)){
                            adjusting=false;
                            std::cout<<"Wi-Fi quality: encoder could not change bitrate"<<std::endl;
                        }
                        std::cout<<(controlledTcp?"Wi-Fi metrics: ":"Display metrics: ")<<"rendered_millifps="<<feedback->renderedMilliFps
                            <<" bitrate_mbps="<<encoder.bitrate()/1000000<<std::endl;
                        if(metrics){
                            auto micros=[](auto duration){return std::chrono::duration_cast<std::chrono::microseconds>(duration).count();};
                            std::ostringstream line;
                            line<<"Presentation: p95_us="<<feedback->p95Us<<" p99_us="<<feedback->p99Us
                            <<" drops="<<feedback->drops<<" lead_us="<<feedback->leadUs<<" latency="<<feedback->preset
                            <<" render_roundtrip_us="<<feedback->renderRoundTripUs(micros(feedback->received-start));
                            if(pipeline){
                                addi::DeliveryWindow w;
                                {
                                    std::lock_guard lock(stats->windowMutex);
                                    w=std::exchange(stats->window,{});
                                }
                                const auto elapsed=micros(feedback->received-start);
                                const auto interval=micros(feedback->received-previousReport);
                                const unsigned drops=addi::counterDelta(feedback->drops,previousDrops);
                                const auto hostTotal=static_cast<unsigned>(stats->dropped.load());
                                const unsigned rejected=addi::counterDelta(hostTotal,previousHostDrops);
                                const auto missed=addi::counterDelta(feedback->missed,previousMissed);
                                previousMissed=feedback->missed;
                                if(usbAutoQuality){
                                    const auto target=usbQuality.update(current,fps,w,*feedback,interval,
                                        elapsed<3000000 || idleCadence.idle(),rejected+drops,missed,feedback->renderRoundTripUs(elapsed));
                                    if(target!=current){
                                        if(!encoder.setBitrate(target*1000000)){
                                            usbAutoQuality=false;
                                            std::cout<<"USB quality: encoder kept its current bitrate"<<std::endl;
                                        }else std::cout<<"USB quality: bitrate_mbps="<<target<<std::endl;
                                    }
                                }
                                const auto cause=addi::diagnose(w,*feedback,fps,interval,elapsed<2000000,rejected,drops,missed);
                                previousDrops=feedback->drops;previousHostDrops=hostTotal;previousReport=feedback->received;
                                line<<" elapsed_us="<<elapsed<<" window_us="<<feedback->windowUs
                                    <<" host_startup_us="<<micros(configured-authenticated)<<" decoder_wait_us="<<micros(decoderWait)
                                    <<" config_us="<<feedback->configUs<<" decoder_start_us="<<feedback->decoderStartUs
                                    <<" first_video_us="<<feedback->firstVideoUs<<" first_render_us="<<feedback->firstRenderUs
                                    <<" max_gap_us="<<feedback->maxGapUs<<" arrival_ms="<<feedback->arrivalDelayMs
                                    <<" decode_to_render_us="<<feedback->decodeToRenderUs<<" queue_frames="<<feedback->queueFrames
                                    <<" queue_age_us="<<feedback->queueAgeUs<<" input_wait_us="<<feedback->inputWaitUs
                                    <<" resets="<<feedback->resets<<" missed="<<feedback->missed<<" new_missed="<<missed
                                    <<" catchup_drops="<<feedback->catchupDrops
                                    <<" idle="<<w.idle<<" cause="<<cause<<" sent_millifps="<<w.rate(w.sent,interval)
                                    <<" fresh_millifps="<<w.rate(w.fresh,interval)<<" repeated_millifps="<<w.rate(w.sent-w.fresh,interval)
                                    <<" encode_us="<<w.encodeUs/std::max(1u,w.sent)<<" send_us="<<w.sendUs/std::max(1u,w.sent)
                                    <<" peak_encode_us="<<w.peakEncodeUs<<" peak_send_us="<<w.peakSendUs
                                    <<" copy_us="<<w.copyUs/std::max(1u,w.sent)<<" peak_copy_us="<<w.peakCopyUs
                                    <<" host_drops="<<rejected<<" android_drops="<<drops<<" encoder_frames="<<w.encoderFrames
                                    <<" capture_age_us="<<w.captureAgeUs<<" capture_retries="<<w.retries
                                    <<" thermal="<<feedback->thermal<<" battery_ua="<<feedback->batteryUa;
                                if(w.sent){
                                    line<<" frame_bytes="<<w.bytes/w.sent<<" peak_frame_bytes="<<w.peakBytes;
                                    if(encoder.backend=="NVENC")
                                        line<<" submit_us="<<w.submitUs/w.sent<<" output_queue_us="<<w.outputQueueUs/w.sent
                                            <<" peak_output_queue_us="<<w.peakOutputQueueUs
                                            <<" completion_wait_us="<<w.completionWaitUs/w.sent;
                                }
                            }
                            std::cout<<line.str()<<std::endl;
                        }
                    }
                    pacer.waitUntil(start+std::chrono::nanoseconds(timeline.deadlineNs()));
                    auto elapsedNs=std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now()-start).count();
                    UINT64 pts=timeline.take(elapsedNs);
                    winrt::Windows::Graphics::Capture::Direct3D11CaptureFrame frame{nullptr};ComPtr<ID3D11Texture2D> texture;
                    if(pattern){
                        float color[]={float((submitted%fps))/fps,0.15f,float((submitted/(fps*2))%2)*0.7f,1};
                        context->ClearRenderTargetView(rtv.Get(),color);
                    }else{
                        // The latest-frame mailbox is already populated by WGC.
                        // A nominal 2 ms condition-variable wait can occupy a full
                        // Windows timer tick on an unchanged desktop and miss the
                        // next deadline. Only startup needs to wait for an image.
                        if(capture)frame=capture->next(std::chrono::milliseconds(submitted?0:100));
                        if(frame)texture=MonitorCapture::texture(frame);
                        else if(!submitted){if(Clock::now()-start>std::chrono::seconds(10))throw std::runtime_error("No desktop frames captured");continue;}
                    }
                    if(sessionEco&&!idleCadence.shouldSend(pts,pattern||bool(frame))){
                        stats->window.idle=true;
                        continue;
                    }
                    if(pipeline&&frame){
                        stats->window.captureAgeUs=std::max<UINT64>(stats->window.captureAgeUs,capture->ageUs());
                        stats->window.retries=std::max(stats->window.retries,capture->retryCount());
                    }
                    // Retain the last desktop change until accepted or superseded.
                    // Never drop encoded HEVC references.
                    if(encoder.submit(texture.Get(),pts,submitted==0||(frame&&recovery.suspended()),pattern||bool(frame))){
                        ++submitted;
                        if(frame&&recovery.acceptedFrame(Clock::now())){
                            // Request a new acknowledgement even if the user kept the
                            // same touch mode. Never replay input from the old display.
                            if(touchEnabled)touchMode.fetch_add(4u);
                            std::cout<<"Display recovery: restored"<<std::endl;
                        }
                    }
                    else {
                        if(frame)capture->retryUnlessSuperseded(frame);
                        if(frame||!texture)++stats->dropped;
                    }
                    if(pipeline)stats->window.encoderFrames=std::max(stats->window.encoderFrames,encoder.queued());
                    if(frame)frame.Close();
                }
                encoder.finish();
                if(control)sendPacket(client,addi::Type::stop,{},0,0,0);
                if(touchEnabled)std::cout<<"Touch: Waiting for a display session."<<std::endl;
            }catch(const winrt::hresult_error& e){
                reportError(winrt::to_string(e.message()));
                if(usbAuto)break;
            }
            catch(const std::exception& e){
                if((!directUsb||paired)&&!stopping)reportError(e.what());
                else if(directUsb&&!stopping)std::cout<<"USB handshake: "<<e.what()<<std::endl;
                if(usbAuto&&paired)break;
                if(directUsb)usbDevice.reset();
                if(directUsb&&!stopping)std::this_thread::sleep_for(std::chrono::milliseconds(200));
            }
            if(directUsb&&!stopping)
                std::cout<<"Waiting for Android USB accessory permission/connection..."<<std::endl;
        }
        return 0;
    }catch(const winrt::hresult_error& e){std::cerr<<winrt::to_string(e.message())<<'\n';return 1;}
    catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
