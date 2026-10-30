#pragma once
#include <windows.h>
#include <chrono>
#include <stdexcept>

// Process-local high resolution deadlines; no global timer-resolution changes.
class FramePacer {
    HANDLE timer_=nullptr;
public:
    using Clock=std::chrono::steady_clock;
    FramePacer(){
        timer_=CreateWaitableTimerExW(nullptr,nullptr,CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,TIMER_ALL_ACCESS);
        if(!timer_)timer_=CreateWaitableTimerW(nullptr,FALSE,nullptr);
        if(!timer_)throw std::runtime_error("Cannot create frame pacing timer");
    }
    FramePacer(const FramePacer&)=delete;
    ~FramePacer(){CloseHandle(timer_);}
    void waitUntil(Clock::time_point deadline){
        while(true){
            auto remaining=std::chrono::duration_cast<std::chrono::nanoseconds>(deadline-Clock::now()).count();
            if(remaining<=0)return;
            LARGE_INTEGER due{};due.QuadPart=-(remaining+99)/100;
            if(!SetWaitableTimer(timer_,&due,0,nullptr,nullptr,FALSE)||WaitForSingleObject(timer_,1000)!=WAIT_OBJECT_0)
                throw std::runtime_error("Frame pacing wait failed");
        }
    }
};
