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
#include <utility>

struct Channel {
    SOCKET socket=INVALID_SOCKET;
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
    std::string result="\"";for(wchar_t c:value){if(c=='\\'||c=='\"')result+='\\';result+=c>=32&&c<127?static_cast<char>(c):'?';}return result+'\"';
}
inline void listNativeUsb(){
    std::cout<<'[';bool first=true;
    for(const auto& path:addi::usb::paths(addi::usb::accessoryInterface)){
        if(!first)std::cout<<',';first=false;
        std::cout<<"{\"Path\":"<<usbJson(path)<<",\"Name\":\"Android device\",\"Accessory\":"<<(addi::usb::accessoryPath(path)?"true":"false")<<'}';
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
            if(addi::usb::accessoryPath(path)){device->configurePipes();return device;}
            std::cout<<"Switching the selected device to Android accessory mode..."<<std::endl;
            if(automatic)deadline=std::chrono::steady_clock::now()+std::chrono::seconds(8);
            device->startAccessory();device.reset();
            // The bootstrap interface is removed and the accessory is enumerated anew.
            while(std::chrono::steady_clock::now()<deadline&&!stopping){
                auto accessories=addi::usb::paths(addi::usb::accessoryInterface);
                std::erase_if(accessories,[&](const auto& candidate){
                    return !addi::usb::accessoryPath(candidate)||(automatic&&std::find(paths.begin(),paths.end(),candidate)!=paths.end());
                });
                if(accessories.size()>1)throw std::runtime_error("Multiple USB accessories found after the mode switch");
                if(accessories.size()==1){
                    auto result=std::make_shared<addi::usb::Device>(accessories.front(),&stopping);
                    result->configurePipes();
                    if(automatic)selected=accessories.front();
                    return result;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(200));
            }
            break;
        }
        if(std::chrono::steady_clock::now()>deadline)break;
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
    }
    if(stopping)return {};
    throw std::runtime_error("USB accessory unavailable. Install the direct USB driver and reconnect the device.");
}
class SessionControl {
public:
    std::atomic<bool> stopped=false;
private:
    Channel& channel_;
    std::mutex feedbackMutex_;
    std::optional<addi::WifiFeedback> feedback_;
    std::thread worker_;
public:
    SessionControl(Channel& channel,std::uint64_t session,std::unique_ptr<addi::TouchOutput> touch,bool feedback=false):
        channel_(channel),worker_([this,session,feedback,device=std::move(touch)]() mutable {
        addi::TouchInput input(session,1);
        const bool touchNegotiated=bool(device);
        std::uint32_t previousFeedback=0;
        std::chrono::steady_clock::time_point lastFeedback{};
        try {
            for(;;){
                std::array<unsigned char,addi::header_size> wire{};
                channel_.receive(wire);
                const auto header=addi::decode(wire);
                if(header.type==addi::Type::stop&&!header.payload_size)break;
                if(feedback&&header.type==addi::Type::stats&&header.payload_size==addi::WifiFeedback::size){
                    std::array<unsigned char,addi::WifiFeedback::size> bytes{};
                    channel_.receive(bytes);
                    auto sample=addi::readWifiFeedback(header,bytes,session,previousFeedback);
                    previousFeedback=header.sequence;
                    auto now=std::chrono::steady_clock::now();
                    if(now-lastFeedback>=std::chrono::milliseconds(750)){
                        std::lock_guard lock(feedbackMutex_);
                        feedback_=sample;
                        lastFeedback=now;
                    }
                    continue;
                }
                if(!touchNegotiated||header.payload_size>addi::max_touch_payload)
                    throw std::runtime_error("Unexpected stream control packet");
                std::array<unsigned char,addi::max_touch_payload> bytes{};
                auto payload=std::span(bytes).first(header.payload_size);
                channel_.receive(payload);
                auto frame=input.accept(header,payload);
                if(!device)continue;
                try{
                    if(header.type==addi::Type::touch)device->submit(frame);
                    if(header.type==addi::Type::cancel)device->cancel();
                    if(header.type==addi::Type::heartbeat&&input.any())device->heartbeat();
                }catch(const std::exception& error){
                    std::cout<<"Touch: "<<error.what()<<std::endl;
                    // Keep video running. Discard the remainder of this session's input.
                    device.reset();
                }
            }
        }catch(const std::invalid_argument& error){
            if(device)std::cout<<"Touch: "<<error.what()<<std::endl;
        }catch(...){}
        device.reset();
        stopped=true;
    }){}
    std::optional<addi::WifiFeedback> takeFeedback(){
        std::lock_guard lock(feedbackMutex_);
        return std::exchange(feedback_,std::nullopt);
    }
    ~SessionControl(){stopped=true;if(channel_.usb)channel_.usb->cancelRead();else shutdown(channel_.socket,SD_RECEIVE);if(worker_.joinable())worker_.join();}
};
