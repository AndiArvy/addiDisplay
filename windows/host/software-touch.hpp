#pragma once
#include "touch.hpp"
#include <chrono>
#include <condition_variable>
#include <iostream>
#include <mutex>
#include <thread>

namespace addi {
class SoftwareTouch final : public TouchOutput {
    using Clock=std::chrono::steady_clock;
    struct Contact { bool active=false; POINT point{}; };
    HMONITOR monitor_;
    std::wstring displayName_;
    RECT bounds_{};
    POINT origin_{};
    HSYNTHETICPOINTERDEVICE device_=nullptr;
    std::array<Contact,10> active_{};
    GestureCapture capture_;
    Clock::time_point lastInput_{};
    Clock::time_point lastReport_{};
    std::mutex lock_;
    std::condition_variable_any changed_;
    std::jthread watchdog_;

    static POINTER_TYPE_INFO report(unsigned id,POINT point,POINTER_FLAGS flags){
        POINTER_TYPE_INFO info{};
        info.type=PT_TOUCH;
        auto& pointer=info.touchInfo.pointerInfo;
        pointer.pointerType=PT_TOUCH;
        pointer.pointerId=id+1;
        pointer.pointerFlags=flags;
        pointer.ptPixelLocation=point;
        return info;
    }
    bool any() const {
        return std::any_of(active_.begin(),active_.end(),[](const auto& contact){return contact.active;});
    }
    void inject(std::span<POINTER_TYPE_INFO> contacts){
        if(contacts.empty())return;
        DWORD error=0;
        for(int attempt=0;attempt<3;++attempt){
            if(InjectSyntheticPointerInput(device_,contacts.data(),static_cast<UINT32>(contacts.size()))){
                lastReport_=Clock::now();
                return;
            }
            error=GetLastError();
            if(error!=ERROR_NOT_READY)break;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        throw std::runtime_error("Windows touch API failed (error "+std::to_string(error)+"). Reconnect to resume touch.");
    }
    void reportActive(POINTER_FLAGS flags){
        std::array<POINTER_TYPE_INFO,10> contacts{};
        std::size_t count=0;
        for(unsigned id=0;id<active_.size();++id)
            if(active_[id].active)contacts[count++]=report(id,active_[id].point,flags);
        inject(std::span(contacts).first(count));
    }
    void createDevice(){
        device_=CreateSyntheticPointerDevice(PT_TOUCH,static_cast<ULONG>(active_.size()),POINTER_FEEDBACK_NONE);
        if(!device_)throw std::runtime_error("Cannot start the Windows touch API (error "+std::to_string(GetLastError())+").");
    }
    void retireDevice() noexcept {
        // A canceled UP can still become a mouse click on a legacy button.
        // End the synthetic device without sending a lift. Normal lifts are
        // delivered by submit() and keep the device alive.
        if(any())capture_.cancel();
        if(device_)DestroySyntheticPointerDevice(device_);
        device_=nullptr;
        active_={};
    }
    void updateBounds(){
        checkTouchDesktop();
        MONITORINFOEXW info{};
        info.cbSize=sizeof(info);
        if(!GetMonitorInfoW(monitor_,&info)||displayName_!=info.szDevice)
            throw std::runtime_error("The addiDisplay monitor changed. Reconnect to resume touch.");
        POINT origin{GetSystemMetrics(SM_XVIRTUALSCREEN),GetSystemMetrics(SM_YVIRTUALSCREEN)};
        if(any()&&(!EqualRect(&bounds_,&info.rcMonitor)||origin.x!=origin_.x||origin.y!=origin_.y))
            throw std::runtime_error("The display layout changed during a gesture. Reconnect to resume touch.");
        bounds_=info.rcMonitor;
        origin_=origin;
    }
    void watch(std::stop_token stop){
        using namespace std::chrono_literals;
        std::unique_lock lock(lock_);
        while(!stop.stop_requested()){
            changed_.wait_for(lock,stop,40ms,[]{return false;});
            if(stop.stop_requested()||!any())continue;
            const auto now=Clock::now();
            try{
                if(now-lastInput_>=500ms){
                    retireDevice();
                    updateBounds();
                    createDevice();
                }else if(now-lastReport_>=30ms){
                    // Windows can retire a contact after 100 ms without a report.
                    updateBounds();
                    reportActive(POINTER_FLAG_UPDATE|POINTER_FLAG_INRANGE|POINTER_FLAG_INCONTACT);
                }
            }catch(const std::exception& error){
                // Retire this device if Windows changed desktops or rejected release.
                retireDevice();
                std::cout<<"Touch: "<<error.what()<<std::endl;
            }
        }
    }
public:
    SoftwareTouch(HMONITOR monitor,const std::wstring& displayName):monitor_(monitor),displayName_(displayName){
        updateBounds();
        createDevice();
        try{watchdog_=std::jthread([this](std::stop_token stop){watch(stop);});}
        catch(...){DestroySyntheticPointerDevice(device_);throw;}
    }
    SoftwareTouch(const SoftwareTouch&)=delete;
    ~SoftwareTouch() override {
        watchdog_.request_stop();
        if(watchdog_.joinable())watchdog_.join();
        retireDevice();
    }
    void submit(AddiTouchFrame& frame) override {
        std::lock_guard lock(lock_);
        if(!device_)throw std::runtime_error("Reconnect to resume Windows touch input.");
        updateBounds();
        std::array<POINTER_TYPE_INFO,10> contacts{};
        std::size_t count=0;
        auto next=active_;
        for(const auto& contact:std::span(frame.contacts).first(frame.count)){
            const auto id=contact.id;
            if(!active_[id].active&&contact.phase!=1)continue; // A contact may have expired during a transport stall.
            if(contact.phase==3){
                contacts[count++]=report(id,active_[id].point,POINTER_FLAG_UP);
                next[id]={};
                continue;
            }
            POINT point{
                bounds_.left-origin_.x+MulDiv(contact.x,bounds_.right-bounds_.left-1,65535),
                bounds_.top-origin_.y+MulDiv(contact.y,bounds_.bottom-bounds_.top-1,65535)
            };
            if(!count&&!any()&&contact.phase==1)
                capture_.begin({point.x+origin_.x,point.y+origin_.y});
            POINTER_FLAGS flags=POINTER_FLAG_INRANGE|POINTER_FLAG_INCONTACT|
                (contact.phase==1?POINTER_FLAG_DOWN:POINTER_FLAG_UPDATE);
            contacts[count++]=report(id,point,flags);
            next[id]={true,point};
        }
        inject(std::span(contacts).first(count));
        active_=next;
        lastInput_=Clock::now();
    }
    void heartbeat() override {
        std::lock_guard lock(lock_);
        if(!device_)throw std::runtime_error("Reconnect to resume Windows touch input.");
        updateBounds();
        lastInput_=Clock::now();
    }
    void cancel() override {
        std::lock_guard lock(lock_);
        if(any()){
            retireDevice();
            updateBounds();
            createDevice();
        }
    }
};
}
