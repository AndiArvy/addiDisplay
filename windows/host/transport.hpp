#pragma once
#include <winsock2.h>
#include "usb-accessory.hpp"
#include "touch.hpp"
#include <memory>
#include <thread>
#include <chrono>
#include <iostream>
#include <mutex>
#include <optional>
#include <sstream>
#include <utility>

struct Channel {
    SOCKET socket=INVALID_SOCKET;
    std::vector<unsigned char> sendBuffer;
    std::shared_ptr<addi::usb::Device> usb;
    explicit Channel(SOCKET value):socket(value){}
    explicit Channel(std::shared_ptr<addi::usb::Device> value):usb(std::move(value)){usb->resumeRead();}
    ~Channel(){if(socket!=INVALID_SOCKET)closesocket(socket);}
    Channel(const Channel&)=delete;
    void receive(std::span<unsigned char> bytes){
        if(usb){usb->read(bytes);return;}
        while(!bytes.empty()){
            int count=recv(socket,reinterpret_cast<char*>(bytes.data()),static_cast<int>(bytes.size()),0);
            if(count<=0)throw std::runtime_error("ADB client disconnected or handshake timed out");bytes=bytes.subspan(count);
        }
    }
    void send(std::span<const unsigned char> bytes){
        if(usb){usb->write(bytes);return;}
        while(!bytes.empty()){
            int count=::send(socket,reinterpret_cast<const char*>(bytes.data()),static_cast<int>(bytes.size()),0);
            if(count<=0)throw std::runtime_error("ADB video send stalled/disconnected");bytes=bytes.subspan(count);
        }
    }
};
inline std::string usbJson(const std::wstring& value){
    constexpr char hex[]="0123456789abcdef";
    std::string result="\"";
    for(wchar_t c:value){
        if(c<32||c>=127){
            result+="\\u";
            for(int shift:{12,8,4,0})result+=hex[(c>>shift)&15];
        }else{
            if(c=='\\'||c=='\"')result+='\\';
            result+=static_cast<char>(c);
        }
    }
    return result+'\"';
}
inline std::wstring usbModel(const std::wstring& path,std::wstring& serial){
    DEVPROPTYPE type=0;
    wchar_t instance[MAX_DEVICE_ID_LEN]{};
    ULONG size=sizeof(instance);
    DEVINST node=0;
    if(CM_Get_Device_Interface_PropertyW(path.c_str(),&DEVPKEY_Device_InstanceId,&type,
        reinterpret_cast<BYTE*>(instance),&size,0)!=CR_SUCCESS||type!=DEVPROP_TYPE_STRING||
        CM_Locate_DevNodeW(&node,instance,CM_LOCATE_DEVNODE_NORMAL)!=CR_SUCCESS)return L"Android device";

    auto product=[](DEVINST device)->std::wstring{
        wchar_t name[128]{};
        ULONG bytes=sizeof(name);
        DEVPROPTYPE propertyType=0;
        if(CM_Get_DevNode_PropertyW(device,&DEVPKEY_Device_BusReportedDeviceDesc,&propertyType,
            reinterpret_cast<BYTE*>(name),&bytes,0)!=CR_SUCCESS||propertyType!=DEVPROP_TYPE_STRING)return {};
        std::wstring model=name;
        const auto first=model.find_first_not_of(L" \t\r\n");
        if(first==std::wstring::npos)return {};
        model=model.substr(first,model.find_last_not_of(L" \t\r\n")-first+1);
        for(const wchar_t* generic:{L"Android",L"Android device",L"Android accessory",L"Android Accessory Interface",L"USB device",L"USB composite device",L"MTP",L"MTP USB device"})
            if(_wcsicmp(model.c_str(),generic)==0)return {};
        return model;
    };
    auto model=product(node);
    // Composite interfaces may expose a generic function name while the USB device reports its product.
    std::wstring id=instance;
    if(id.find(L"&MI_")!=std::wstring::npos||id.find(L"&mi_")!=std::wstring::npos){
        DEVINST parent=0;
        if(CM_Get_Parent(&parent,node,0)!=CR_SUCCESS)return model.empty()?L"Android device":model;
        node=parent;
        if(model.empty())model=product(node);
    }
    // Composite interface instance IDs usually encode the hub port. Only
    // trust a physical USB device that Windows describes as uniquely identified.
    ULONG flags=0,bytes=sizeof(flags);
    if(CM_Get_DevNode_Registry_PropertyW(node,CM_DRP_CAPABILITIES,nullptr,&flags,&bytes,0)==CR_SUCCESS&&
        (flags&CM_DEVCAP_UNIQUEID)&&CM_Get_Device_IDW(node,instance,MAX_DEVICE_ID_LEN,0)==CR_SUCCESS){
        id=instance;
        const auto slash=id.rfind(L'\\');
        if(slash!=std::wstring::npos&&id.find(L'&',slash)==std::wstring::npos)serial=id.substr(slash+1);
    }
    return model.empty()?L"Android device":model;
}
inline void listNativeUsb(){
    std::cout<<'[';bool first=true;
    for(const auto& path:addi::usb::paths(addi::usb::accessoryInterface)){
        if(!first)std::cout<<',';first=false;
        std::wstring serial;
        auto model=usbModel(path,serial);
        std::cout<<"{\"Path\":"<<usbJson(path)<<",\"Name\":"<<usbJson(model)<<",\"Serial\":"<<usbJson(serial)
            <<",\"Accessory\":"<<(addi::usb::accessoryPath(path)?"true":"false")<<'}';
    }
    std::cout<<']'<<std::endl;
}
inline std::shared_ptr<addi::usb::Device> connectNativeUsb(std::wstring& selected,std::atomic<bool>& stopping,bool automatic){
    auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(30);
    while(!stopping){
        auto paths=addi::usb::paths(addi::usb::accessoryInterface);
        auto chosen=std::find(paths.begin(),paths.end(),selected);
        if(chosen==paths.end()){
            if(automatic)return {}; // Let the controller discover a newly plugged-in device.
            std::erase_if(paths,[](const auto& path){return !addi::usb::accessoryPath(path);});
            if(paths.size()>1)throw std::runtime_error("Multiple USB accessories found; reconnect only the selected device");
            chosen=paths.empty()?paths.end():paths.begin();
        }
        if(chosen!=paths.end()){
            auto path=*chosen;auto device=std::make_shared<addi::usb::Device>(path,&stopping);
            if(addi::usb::accessoryPath(path)){
                device->configurePipes();
                selected=path;
                std::cout<<"USB accessory ready: existing interface"<<std::endl;
                return device;
            }
            std::cout<<"Switching the selected device to Android accessory mode..."<<std::endl;
            const auto resultCode=device->startAccessory();
            const auto returned=std::chrono::steady_clock::now();
            auto elapsedMs=[returned]{
                return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-returned).count();
            };
            if(resultCode==ERROR_SUCCESS)std::cout<<"AOA start request 53 completed"<<std::endl;
            else std::cout<<"AOA start request 53 unconfirmed: Windows error "<<resultCode<<std::endl;
            device.reset();
            if(automatic)deadline=std::chrono::steady_clock::now()+std::chrono::seconds(8);
            // The bootstrap interface is removed and the accessory is enumerated anew.
            bool bootstrapSeen=true;
            while(std::chrono::steady_clock::now()<deadline&&!stopping){
                auto accessories=addi::usb::paths(addi::usb::accessoryInterface);
                const bool present=std::find(accessories.begin(),accessories.end(),path)!=accessories.end();
                if(bootstrapSeen!=present){
                    bootstrapSeen=present;
                    std::cout<<"USB bootstrap "<<(present?"visible":"not listed")<<" after_start_ms="<<elapsedMs()<<std::endl;
                }
                std::erase_if(accessories,[&](const auto& candidate){
                    return !addi::usb::accessoryPath(candidate)||(automatic&&std::find(paths.begin(),paths.end(),candidate)!=paths.end());
                });
                if(accessories.size()>1)throw std::runtime_error("Multiple USB accessories found after the mode switch");
                if(accessories.size()==1){
                    std::cout<<"USB accessory enumerated: after_start_ms="<<elapsedMs()<<std::endl;
                    auto result=std::make_shared<addi::usb::Device>(accessories.front(),&stopping);
                    result->configurePipes();
                    std::cout<<"USB accessory ready: switched interface"<<std::endl;
                    selected=accessories.front();
                    return result;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(200));
            }
            if(stopping)return {};
            throw std::runtime_error("USB accessory switch timed out. Windows did not list a new accessory after "+
                std::to_string(elapsedMs())+" ms. Unplug the cable, select File transfer and reconnect.");
        }
        if(std::chrono::steady_clock::now()>deadline)break;
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
    }
    if(stopping)return {};
    throw std::runtime_error("USB device not found. Reconnect the selected device with a data cable.");
}
class SessionControl {
public:
    struct Report : addi::WifiFeedback { std::chrono::steady_clock::time_point received; };
    std::atomic<bool> stopped=false;
    std::atomic<bool> ready=false;
    std::atomic<bool> touchFailed=false;
private:
    Channel& channel_;
    std::mutex touchMutex_;
    std::unique_ptr<addi::TouchOutput> device_;
    addi::GestureGate gesture_;
    const bool touchAck_;
    unsigned installedMode_=0;
    unsigned downs_=0,ups_=0,blockedDowns_=0;
    std::mutex feedbackMutex_;
    std::optional<Report> feedback_;
    std::thread worker_;
public:
    SessionControl(Channel& channel,std::uint64_t session,bool touchNegotiated,bool feedback,bool extended,bool render,bool pipeline,
        std::atomic<unsigned>& liveMode,bool remoteControl,bool touchAck):
        channel_(channel),touchAck_(touchAck),worker_([this,session,feedback,extended,render,pipeline,touchNegotiated,&liveMode,remoteControl]() {
        addi::TouchInput input(session,1);
        std::uint32_t previousFeedback=0;
        std::chrono::steady_clock::time_point lastFeedback{};
        try {
            for(;;){
                std::array<unsigned char,addi::header_size> wire{};
                channel_.receive(wire);
                const auto header=addi::decode(wire);
                if(header.type==addi::Type::stop&&!header.payload_size)break;
                if(pipeline&&!ready&&addi::decoderReady(header,session)){
                    ready=true;
                    continue;
                }
                if(feedback&&header.type==addi::Type::stats){
                    std::array<unsigned char,addi::WifiFeedback::pipelineSize> storage{};
                    auto bytes=std::span(storage).first(addi::WifiFeedback::payloadSize(extended,render,pipeline));
                    if(header.payload_size!=bytes.size())throw std::invalid_argument("Invalid feedback size");
                    channel_.receive(bytes);
                    auto now=std::chrono::steady_clock::now();
                    auto sample=addi::readWifiFeedback(header,bytes,session,previousFeedback,extended,render,pipeline);
                    previousFeedback=header.sequence;
                    if(now-lastFeedback>=std::chrono::milliseconds(750)){
                        std::lock_guard lock(feedbackMutex_);
                        feedback_=Report{sample,now};
                        lastFeedback=now;
                    }
                    continue;
                }
                if(!touchNegotiated||header.payload_size>addi::max_touch_payload)
                    throw std::runtime_error("Unexpected stream control packet");
                std::array<unsigned char,addi::max_touch_payload> bytes{};
                auto payload=std::span(bytes).first(header.payload_size);
                channel_.receive(payload);
                if(remoteControl&&header.type==addi::Type::capabilities){
                    auto mode=input.acceptMode(header,payload);
                    auto previous=liveMode.load();
                    while(!liveMode.compare_exchange_weak(previous,((previous&~3u)+4u)|mode)){}
                    continue;
                }
                auto frame=input.accept(header,payload);
                std::lock_guard lock(touchMutex_);
                if(header.type==addi::Type::cancel)gesture_.cancel(header.timestamp_us);
                const bool forward=gesture_.accept(input.any(),installedMode_,liveMode.load())&&device_;
                for(const auto& contact:std::span(frame.contacts).first(frame.count)){
                    if(contact.phase==1)++(forward?downs_:blockedDowns_);
                    if(contact.phase==3&&forward)++ups_;
                }
                if(!forward)continue;
                try{
                    if(header.type==addi::Type::touch)device_->submit(frame);
                    if(header.type==addi::Type::cancel)device_->cancel();
                    if(header.type==addi::Type::heartbeat&&input.any())device_->heartbeat();
                }catch(const std::exception& error){
                    std::cout<<"Touch: "<<error.what()<<std::endl;
                    touchFailed=true;
                    device_.reset();
                }
            }
        }catch(const std::invalid_argument& error){
            if(touchNegotiated)std::cout<<"Touch: "<<error.what()<<std::endl;
        }catch(...){}
        setTouch(nullptr);
        stopped=true;
    }){}
    void setTouch(std::unique_ptr<addi::TouchOutput> next,unsigned revision=0){
        std::lock_guard lock(touchMutex_);
        // Destroy the previous injector (including its watchdog and held
        // contacts) before accepting another gesture on the new output.
        device_.reset();
        if(installedMode_&1u){
            std::ostringstream summary;
            summary<<"Touch input: mode="<<(installedMode_&3u)<<" down="<<downs_<<" up="<<ups_
                <<" blocked_down="<<blockedDowns_<<" awaiting_ack="<<gesture_.awaiting();
            std::cout<<summary.str()<<std::endl;
        }
        downs_=ups_=blockedDowns_=0;
        gesture_.switchOutput(next&&touchAck_?addi::touchRevision(revision):0);
        installedMode_=revision;
        device_=std::move(next);
    }
    std::optional<Report> takeFeedback(){
        std::lock_guard lock(feedbackMutex_);
        return std::exchange(feedback_,std::nullopt);
    }
    ~SessionControl(){stopped=true;if(channel_.usb)channel_.usb->cancelRead();else shutdown(channel_.socket,SD_RECEIVE);if(worker_.joinable())worker_.join();}
};
