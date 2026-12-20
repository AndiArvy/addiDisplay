#pragma once
#include <windows.h>
#include <cfg.h>
#include <cfgmgr32.h>
#include <memory>
#include <string>
#include <vector>
#include "../common/touch-input.hpp"

namespace addi {
class TouchOutput {
public:
    virtual ~TouchOutput()=default;
    virtual void submit(AddiTouchFrame& frame)=0;
    virtual void heartbeat()=0;
    virtual void cancel()=0;
};

// A mouse button (including one promoted from touch) can still click on
// release if the original control owns capture. Only cancel capture acquired
// by the window under this contact, never a pre-existing or unrelated grab.
class GestureCapture {
    HWND target_=nullptr;
    DWORD thread_=0;
public:
    void begin(POINT point){
        target_=WindowFromPoint(point);
        thread_=target_?GetWindowThreadProcessId(target_,nullptr):0;
        GUITHREADINFO info{sizeof(info)};
        if(!thread_||!GetGUIThreadInfo(thread_,&info)||info.hwndCapture)target_=nullptr;
    }
    void cancel() const noexcept {
        GUITHREADINFO info{sizeof(info)};
        if(target_&&GetGUIThreadInfo(thread_,&info)&&info.hwndCapture==target_){
            DWORD_PTR ignored=0;
            SendMessageTimeoutW(target_,WM_CANCELMODE,0,0,SMTO_ABORTIFHUNG|SMTO_BLOCK,40,&ignored);
        }
    }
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
    if(length<=1)return "The legacy HID touch driver is not installed.";
    std::vector<wchar_t> devices(length);
    if(CM_Get_Device_ID_ListW(service,devices.data(),length,flags)!=CR_SUCCESS)
        return "Windows could not check the native touch driver.";
    if(!devices[0])return "The legacy HID touch driver is not installed.";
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

}
