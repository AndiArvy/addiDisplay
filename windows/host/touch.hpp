#pragma once
#include <windows.h>
#include <winioctl.h>
#include <cfg.h>
#include <cfgmgr32.h>
#include <memory>
#include <string>
#include <vector>
#include <thread>
#include "../common/touch-input.hpp"

namespace addi {
class TouchOutput {
public:
    virtual ~TouchOutput()=default;
    virtual void submit(AddiTouchFrame& frame)=0;
    virtual void heartbeat()=0;
    virtual void cancel()=0;
};

inline void checkTouchDesktop(){
    HDESK input=OpenInputDesktop(0,FALSE,DESKTOP_READOBJECTS);
    if(!input)throw std::runtime_error("Windows interactive desktop is unavailable");
    wchar_t inputName[32]{},threadName[32]{};
    auto threadDesktop=GetThreadDesktop(GetCurrentThreadId());
    bool interactive=GetUserObjectInformationW(input,UOI_NAME,inputName,sizeof(inputName),nullptr)&&
        GetUserObjectInformationW(threadDesktop,UOI_NAME,threadName,sizeof(threadName),nullptr)&&
        _wcsicmp(inputName,L"Default")==0&&_wcsicmp(inputName,threadName)==0;
    CloseDesktop(input);
    if(!interactive)throw std::runtime_error("Windows switched away from the interactive desktop. Reconnect to resume touch.");
}

inline std::string unavailableTouchDriver(){
    constexpr wchar_t service[]=L"AddiTouch";
    constexpr ULONG flags=CM_GETIDLIST_FILTER_SERVICE|CM_GETIDLIST_FILTER_PRESENT|CM_GETIDLIST_DONOTGENERATE;
    ULONG length=0;
    if(CM_Get_Device_ID_List_SizeW(&length,service,flags)!=CR_SUCCESS)
        return "Windows could not check the native touch driver.";
    if(length<=1)return "Install the native touch driver from Settings.";
    std::vector<wchar_t> devices(length);
    if(CM_Get_Device_ID_ListW(service,devices.data(),length,flags)!=CR_SUCCESS)
        return "Windows could not check the native touch driver.";
    if(!devices[0])return "Install the native touch driver from Settings.";
    for(auto* id=devices.data();*id;id+=wcslen(id)+1){
        DEVINST device=0;
        ULONG state=0,problem=0;
        if(CM_Locate_DevNodeW(&device,id,CM_LOCATE_DEVNODE_NORMAL)!=CR_SUCCESS||
            CM_Get_DevNode_Status(&state,&problem,device,0)!=CR_SUCCESS||!(state&DN_HAS_PROBLEM))continue;
        if(problem==CM_PROB_UNSIGNED_DRIVER)
            return "Windows blocked the native touch driver signature (Code 52). See the touch test guide.";
        return "The native touch driver failed to start (Windows device code "+std::to_string(problem)+").";
    }
    return "The native touch driver is installed, and its control interface is unavailable.";
}

inline std::vector<wchar_t> touchInterfacePaths(){
    GUID interfaceId=ADDI_TOUCH_INTERFACE_GUID_INIT;
    for(int attempt=0;attempt<3;++attempt){
        ULONG length=0;
        if(CM_Get_Device_Interface_List_SizeW(&length,&interfaceId,nullptr,CM_GET_DEVICE_INTERFACE_LIST_PRESENT)!=CR_SUCCESS)
            throw std::runtime_error("Windows could not check the native touch interface.");
        if(length<=1)return {};
        std::vector<wchar_t> paths(length);
        const auto result=CM_Get_Device_Interface_ListW(&interfaceId,nullptr,paths.data(),length,CM_GET_DEVICE_INTERFACE_LIST_PRESENT);
        if(result==CR_SUCCESS)return paths[0]?std::move(paths):std::vector<wchar_t>{};
        if(result!=CR_BUFFER_SMALL)break;
    }
    throw std::runtime_error("Windows could not read the native touch interface.");
}

class TouchDevice final : public TouchOutput {
    HANDLE handle_;
    HANDLE pointer_=nullptr;
    std::wstring displayName_;
    RECT bounds_{};
    explicit TouchDevice(HANDLE handle,const wchar_t* displayName,const RECT& bounds):
        handle_(handle),displayName_(displayName),bounds_(bounds){}
    void control(DWORD code,void* data=nullptr,DWORD size=0){
        DWORD returned=0;
        if(!DeviceIoControl(handle_,code,data,size,nullptr,0,&returned,nullptr))
            throw std::runtime_error("Touch driver error "+std::to_string(GetLastError()));
    }
    static HANDLE mappedPointer(HMONITOR monitor){
        UINT32 count=0;
        if(!GetPointerDevices(&count,nullptr)||!count)return nullptr;
        std::vector<POINTER_DEVICE_INFO> devices(count);
        if(!GetPointerDevices(&count,devices.data()))return nullptr;
        HANDLE candidate=nullptr;
        for(const auto& info:std::span(devices).first(count)){
            if(info.pointerDeviceType!=POINTER_DEVICE_TYPE_TOUCH||info.maxActiveContacts!=10)continue;
            RECT physical{},display{};
            if(!GetPointerDeviceRects(info.device,&physical,&display))continue;
            // Windows reports HIMETRIC. The descriptor specifies hundredths of an inch.
            const auto width=physical.right-physical.left,height=physical.bottom-physical.top;
            if(std::abs(width-AddiTouchWidthInHundredthsOfAnInch*25.4)>2 ||
                std::abs(height-AddiTouchHeightInHundredthsOfAnInch*25.4)>2)continue;
            if(candidate||info.monitor!=monitor)return nullptr;
            candidate=info.device;
        }
        return candidate;
    }
    void checkMapping() const {
        POINTER_DEVICE_INFO info{};
        MONITORINFOEXW monitor{};
        monitor.cbSize=sizeof(monitor);
        if(!GetPointerDevice(pointer_,&info)||!GetMonitorInfoW(info.monitor,&monitor)||monitor.szDevice!=displayName_)
            throw std::runtime_error("Windows moved the touchscreen to another display. Reconnect to resume touch.");
        if(monitor.rcMonitor.right-monitor.rcMonitor.left!=bounds_.right-bounds_.left||
            monitor.rcMonitor.bottom-monitor.rcMonitor.top!=bounds_.bottom-bounds_.top)
            throw std::runtime_error("The addiDisplay monitor changed size. Reconnect to resume touch.");
    }
public:
    TouchDevice(const TouchDevice&)=delete;
    static std::unique_ptr<TouchDevice> open(HMONITOR monitor){
        MONITORINFOEXW info{};
        info.cbSize=sizeof(info);
        if(!GetMonitorInfoW(monitor,&info))throw std::runtime_error("The addiDisplay monitor is unavailable");
        const auto paths=touchInterfacePaths();
        if(paths.empty())throw std::runtime_error(unavailableTouchDriver());
        if(paths[wcslen(paths.data())+1])
            throw std::runtime_error("Multiple addiDisplay touch drivers are present.");
        HANDLE handle=CreateFileW(paths.data(),GENERIC_WRITE,0,nullptr,OPEN_EXISTING,0,nullptr);
        if(handle==INVALID_HANDLE_VALUE){
            DWORD error=GetLastError();
            if(error==ERROR_ACCESS_DENIED)throw std::runtime_error("Run addiDisplay as administrator to test native touch.");
            throw std::runtime_error("Cannot open the native touch driver (Windows error "+std::to_string(error)+").");
        }
        auto device=std::unique_ptr<TouchDevice>(new TouchDevice(handle,info.szDevice,info.rcMonitor));
        checkTouchDesktop();
        device->control(IOCTL_ADDI_TOUCH_CANCEL);
        for(int attempt=0;attempt<10&&!device->pointer_;++attempt){
            device->pointer_=mappedPointer(monitor);
            if(!device->pointer_)std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        if(!device->pointer_)
            throw std::runtime_error("Windows has not associated the touchscreen with the addiDisplay monitor. See the touch test guide.");
        return device;
    }
    ~TouchDevice() override {
        DWORD returned=0;
        DeviceIoControl(handle_,IOCTL_ADDI_TOUCH_CANCEL,nullptr,0,nullptr,0,&returned,nullptr);
        CloseHandle(handle_);
    }
    void submit(AddiTouchFrame& frame) override {
        checkTouchDesktop();
        checkMapping();
        control(IOCTL_ADDI_TOUCH_FRAME,&frame,sizeof(frame));
    }
    void heartbeat() override {
        checkTouchDesktop();
        checkMapping();
        control(IOCTL_ADDI_TOUCH_HEARTBEAT);
    }
    void cancel() override {control(IOCTL_ADDI_TOUCH_CANCEL);}
};
}
