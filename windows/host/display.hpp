#pragma once
#include <windows.h>
#include <winioctl.h>
#include <cfgmgr32.h>
#include <initguid.h>
#include <devpkey.h>
#include "../drivers/identity.h"
#include "../drivers/display-interface.h"
#include <thread>
#include <chrono>
#include <vector>
#include <string>
#include <string_view>
#include <stdexcept>
#include <algorithm>

namespace addi {
inline bool displayDriverPresent(){
    GUID interfaceId=ADDI_DISPLAY_INTERFACE_GUID_INIT;
    ULONG length=0;
    return CM_Get_Device_Interface_List_SizeW(&length,&interfaceId,nullptr,CM_GET_DEVICE_INTERFACE_LIST_PRESENT)==CR_SUCCESS&&length>1;
}

inline void configureDriver(UINT nativeWidth,UINT nativeHeight){
    GUID interfaceId=ADDI_DISPLAY_INTERFACE_GUID_INIT;
    ULONG length=0;
    if(CM_Get_Device_Interface_List_SizeW(&length,&interfaceId,nullptr,CM_GET_DEVICE_INTERFACE_LIST_PRESENT)!=CR_SUCCESS)
        throw std::runtime_error("Display driver unavailable. Install it from the Windows app.");
    std::vector<wchar_t> paths(length);
    if(CM_Get_Device_Interface_ListW(&interfaceId,nullptr,paths.data(),length,CM_GET_DEVICE_INTERFACE_LIST_PRESENT)!=CR_SUCCESS||paths.empty()||!paths[0])
        throw std::runtime_error("Update the display driver from the Windows app.");
    HANDLE device=CreateFileW(paths.data(),GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,0,nullptr);
    if(device==INVALID_HANDLE_VALUE)throw std::runtime_error("Cannot open display control: "+std::to_string(GetLastError()));
    AddiDisplayConfiguration config{sizeof(config),1,nativeWidth,nativeHeight};DWORD returned=0,error=0;
    for(int retry=0;retry<25;++retry){
        if(DeviceIoControl(device,IOCTL_ADDI_DISPLAY_CONFIGURE,&config,sizeof(config),nullptr,0,&returned,nullptr)){error=0;break;}
        error=GetLastError();if(error!=ERROR_NOT_READY)break;
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
    }
    CloseHandle(device);
    if(error)throw std::runtime_error("Display configuration rejected: "+std::to_string(error));
}
struct Topology {
    std::vector<DISPLAYCONFIG_PATH_INFO> paths;
    std::vector<DISPLAYCONFIG_MODE_INFO> modes;
    static Topology query(UINT flags) {
        for(int retry=0;retry<5;++retry){
            UINT paths=0,modes=0;LONG result=GetDisplayConfigBufferSizes(flags,&paths,&modes);
            if(result)throw std::runtime_error("Display topology sizing: "+std::to_string(result));
            Topology t;t.paths.resize(paths);t.modes.resize(modes);
            DISPLAYCONFIG_TOPOLOGY_ID id{};
            result=QueryDisplayConfig(flags,&paths,t.paths.data(),&modes,t.modes.data(),
                flags==QDC_DATABASE_CURRENT?&id:nullptr);
            if(result==ERROR_INSUFFICIENT_BUFFER)continue;
            if(result)throw std::runtime_error("Display topology query: "+std::to_string(result));
            t.paths.resize(paths);t.modes.resize(modes);return t;
        }
        throw std::runtime_error("Display topology changed repeatedly");
    }
    static std::wstring sourceName(const DISPLAYCONFIG_PATH_INFO& path){
        DISPLAYCONFIG_SOURCE_DEVICE_NAME name{};name.header.type=DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
        name.header.size=sizeof(name);name.header.adapterId=path.sourceInfo.adapterId;name.header.id=path.sourceInfo.id;
        if(DisplayConfigGetDeviceInfo(&name.header))return {};
        return name.viewGdiDeviceName;
    }
    static bool ownTarget(const DISPLAYCONFIG_PATH_INFO& path){
        DISPLAYCONFIG_TARGET_DEVICE_NAME target{};target.header.type=DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME;
        target.header.size=sizeof(target);target.header.adapterId=path.targetInfo.adapterId;target.header.id=path.targetInfo.id;
        if(DisplayConfigGetDeviceInfo(&target.header))return false;
        std::wstring instance=target.monitorDevicePath;
        if(instance.rfind(L"\\\\?\\",0)!=0)return false;
        instance=instance.substr(4);auto suffix=instance.rfind(L"#{");
        if(suffix==std::wstring::npos)return false;
        instance.resize(suffix);std::replace(instance.begin(),instance.end(),L'#',L'\\');
        DEVINST device=0;if(CM_Locate_DevNodeW(&device,instance.data(),CM_LOCATE_DEVNODE_NORMAL)!=CR_SUCCESS)return false;
        GUID container{};DEVPROPTYPE type=0;ULONG size=sizeof(container);
        const GUID expected=ADDI_CONTAINER_GUID_INIT;
        return CM_Get_DevNode_PropertyW(device,&DEVPKEY_Device_ContainerId,&type,reinterpret_cast<BYTE*>(&container),&size,0)==CR_SUCCESS
            &&type==DEVPROP_TYPE_GUID&&IsEqualGUID(container,expected);
    }
    bool removeVirtual(){
        return std::erase_if(paths,[](const auto& p){return ownTarget(p);})!=0;
    }
    // Never save a game's temporary resolution or another user's unsaved
    // monitor arrangement as a side effect of attaching our virtual display.
    bool matchSavedDesktop(const Topology& saved){
        if(paths.empty()||paths.size()!=saved.paths.size())return false;
        auto matched=paths;
        for(auto& p:matched){
            auto it=std::find_if(saved.paths.begin(),saved.paths.end(),[&](const auto& s){
                return s.targetInfo.id==p.targetInfo.id&&
                    s.targetInfo.adapterId.HighPart==p.targetInfo.adapterId.HighPart&&
                    s.targetInfo.adapterId.LowPart==p.targetInfo.adapterId.LowPart;
            });
            if(it==saved.paths.end()||it->sourceInfo.modeInfoIdx>=saved.modes.size()||
               p.sourceInfo.modeInfoIdx>=modes.size())return false;
            const auto& a=modes[p.sourceInfo.modeInfoIdx].sourceMode;
            const auto& b=saved.modes[it->sourceInfo.modeInfoIdx].sourceMode;
            auto r=p.targetInfo.refreshRate,s=it->targetInfo.refreshRate;
            if(a.position.x!=b.position.x||a.position.y!=b.position.y||a.width!=b.width||a.height!=b.height||
               a.pixelFormat!=b.pixelFormat||p.targetInfo.rotation!=it->targetInfo.rotation||
               UINT64(r.Numerator)*s.Denominator!=UINT64(s.Numerator)*r.Denominator)return false;
            // The active path can report identity at native resolution even
            // when Windows stores an aspect-ratio preference for other modes.
            if(p.targetInfo.scaling!=it->targetInfo.scaling){
                if(p.targetInfo.scaling!=DISPLAYCONFIG_SCALING_IDENTITY ||
                   it->targetInfo.scaling!=DISPLAYCONFIG_SCALING_ASPECTRATIOCENTEREDMAX ||
                   p.targetInfo.modeInfoIdx>=modes.size())return false;
                auto size=modes[p.targetInfo.modeInfoIdx].targetMode.targetVideoSignalInfo.activeSize;
                if(size.cx!=a.width||size.cy!=a.height)return false;
                p.targetInfo.scaling=it->targetInfo.scaling;
            }
        }
        paths.swap(matched);
        return true;
    }
    LONG apply(bool save=false) {
        return SetDisplayConfig(static_cast<UINT>(paths.size()),paths.data(),static_cast<UINT>(modes.size()),modes.data(),
            SDC_APPLY|SDC_USE_SUPPLIED_DISPLAY_CONFIG|(save?SDC_SAVE_TO_DATABASE:0));
    }
};
inline std::wstring extendMonitor(UINT width,UINT height,UINT fps,std::string_view placement,bool& saved,bool recover=false){
    auto t=Topology::query(QDC_ALL_PATHS);
    // During a mode switch Windows may already have restored the desktop.
    // Rebind to its current source without applying another display change.
    if(recover)for(const auto& p:t.paths){
        if(!(p.flags&DISPLAYCONFIG_PATH_ACTIVE)||!Topology::ownTarget(p))continue;
        auto name=Topology::sourceName(p);
        if(name.empty())throw std::runtime_error("Virtual display source unavailable");
        for(const auto& other:t.paths)
            if(&other!=&p&&(other.flags&DISPLAYCONFIG_PATH_ACTIVE)&&Topology::sourceName(other)==name)
                throw std::runtime_error("Virtual display is mirrored");
        return name;
    }
    auto own=std::find_if(t.paths.begin(),t.paths.end(),[&](const auto& p){return p.targetInfo.targetAvailable&&Topology::ownTarget(p);});
    if(own==t.paths.end())throw std::runtime_error("No available addiDisplay topology path");
    auto path=*own;
    std::erase_if(t.paths,[&](const auto& p){return !(p.flags&DISPLAYCONFIG_PATH_ACTIVE)||Topology::ownTarget(p);});
    bool persist=false;
    if(!recover){
        try{
            auto database=Topology::query(QDC_DATABASE_CURRENT);
            database.removeVirtual();
            persist=t.matchSavedDesktop(database);
        }catch(const std::exception&){ /* Some display drivers expose only live paths. */ }
    }
    // Indirect targets may initially clone the primary GPU source. Allocate a free source
    // from that same render adapter so this target becomes a genuinely extended desktop.
    auto used=[&](UINT id){return std::any_of(t.paths.begin(),t.paths.end(),[&](const auto& p){
        return p.sourceInfo.adapterId.HighPart==path.sourceInfo.adapterId.HighPart&&
            p.sourceInfo.adapterId.LowPart==path.sourceInfo.adapterId.LowPart&&p.sourceInfo.id==id;
    });};
    if(used(path.sourceInfo.id)){
        auto all=Topology::query(QDC_ALL_PATHS);bool found=false;
        for(const auto& candidate:all.paths){
            if(candidate.sourceInfo.adapterId.HighPart==path.sourceInfo.adapterId.HighPart&&
                candidate.sourceInfo.adapterId.LowPart==path.sourceInfo.adapterId.LowPart&&!used(candidate.sourceInfo.id)){
                path.sourceInfo.id=candidate.sourceInfo.id;found=true;break;
            }
        }
        if(!found)throw std::runtime_error("No free GPU source for extended desktop");
    }
    DISPLAYCONFIG_MODE_INFO mode{};mode.infoType=DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE;
    mode.id=path.sourceInfo.id;mode.adapterId=path.sourceInfo.adapterId;
    mode.sourceMode.width=width;mode.sourceMode.height=height;
    mode.sourceMode.pixelFormat=DISPLAYCONFIG_PIXELFORMAT_32BPP;
    // Align with the outside edge of an existing source. Keep the perpendicular
    // coordinate of that source, including staggered and negative desktops.
    bool found=false;
    auto& pos=mode.sourceMode.position;
    for(const auto& other:t.paths){
        if(other.sourceInfo.modeInfoIdx>=t.modes.size())throw std::runtime_error("Unknown desktop geometry");
        const auto& src=t.modes[other.sourceInfo.modeInfoIdx].sourceMode;
        auto point=src.position;
        if(placement=="left")point.x-=static_cast<LONG>(width);
        if(placement=="right")point.x+=static_cast<LONG>(src.width);
        if(placement=="above")point.y-=static_cast<LONG>(height);
        if(placement=="below")point.y+=static_cast<LONG>(src.height);
        if(!found||(placement=="left"&&point.x<pos.x)||(placement=="right"&&point.x>pos.x)||
           (placement=="above"&&point.y<pos.y)||(placement=="below"&&point.y>pos.y))pos=point;
        found=true;
    }
    if(!found)throw std::runtime_error("Keep a physical monitor active to extend the desktop");
    const auto desired=pos;
    // Remove any old source/target mode references for our path without altering other outputs.
    path.sourceInfo.modeInfoIdx=static_cast<UINT>(t.modes.size());t.modes.push_back(mode);
    mode={};mode.infoType=DISPLAYCONFIG_MODE_INFO_TYPE_TARGET;
    mode.id=path.targetInfo.id;mode.adapterId=path.targetInfo.adapterId;
    auto& signal=mode.targetMode.targetVideoSignalInfo;
    signal.activeSize={width,height};signal.totalSize=signal.activeSize;
    signal.pixelRate=static_cast<UINT64>(width)*height*fps;
    signal.vSyncFreq={fps,1};signal.hSyncFreq={height*fps,1};
    signal.AdditionalSignalInfo.videoStandard=255;signal.AdditionalSignalInfo.vSyncFreqDivider=1;
    signal.scanLineOrdering=DISPLAYCONFIG_SCANLINE_ORDERING_PROGRESSIVE;
    path.targetInfo.modeInfoIdx=static_cast<UINT>(t.modes.size());t.modes.push_back(mode);
    path.flags|=DISPLAYCONFIG_PATH_ACTIVE;
    path.targetInfo.refreshRate={fps,1};path.targetInfo.rotation=DISPLAYCONFIG_ROTATION_IDENTITY;
    path.targetInfo.scaling=DISPLAYCONFIG_SCALING_IDENTITY;
    path.targetInfo.scanLineOrdering=DISPLAYCONFIG_SCANLINE_ORDERING_PROGRESSIVE;
    t.paths.push_back(path);
    auto result=t.apply(persist);
    if(result&&persist){persist=false;result=t.apply();}
    if(result && fps>120)
        throw std::runtime_error("High refresh mode unavailable. Update the addiDisplay display driver or choose 60 FPS.");
    if(result)throw std::runtime_error("Could not extend addiDisplay topology: "+std::to_string(result));
    if(persist)saved=true;
    auto active=Topology::query(QDC_ONLY_ACTIVE_PATHS);
    for(const auto& p:active.paths)if(Topology::ownTarget(p)){
        if(p.sourceInfo.modeInfoIdx>=active.modes.size())throw std::runtime_error("Display source mode missing");
        auto actual=active.modes[p.sourceInfo.modeInfoIdx].sourceMode;
        if(actual.position.x!=desired.x||actual.position.y!=desired.y||actual.width!=width||actual.height!=height||p.targetInfo.refreshRate.Numerator!=fps*p.targetInfo.refreshRate.Denominator)
            throw std::runtime_error("Windows did not apply the requested resolution/refresh rate");
        return Topology::sourceName(p);
    }
    throw std::runtime_error("Extended monitor path did not become active");
}
inline void detachMonitor(bool saved) noexcept {
    try {
        auto t=Topology::query(QDC_ONLY_ACTIVE_PATHS);
        bool active=t.removeVirtual();
        if(saved)try{
            auto database=Topology::query(QDC_DATABASE_CURRENT);
            if(database.removeVirtual()&&!database.paths.empty()){
                if(t.matchSavedDesktop(database)&&!t.apply(true))return;
                // A fullscreen app may have changed the live physical mode.
                // Remove only our saved output, leaving the live modes alone.
                auto all=Topology::query(QDC_ALL_PATHS);
                for(const auto& p:all.paths)if(Topology::ownTarget(p)){
                    auto name=Topology::sourceName(p);
                    if(name.empty()||std::any_of(t.paths.begin(),t.paths.end(),
                        [&](const auto& other){return Topology::sourceName(other)==name;}))continue;
                    DEVMODEW off{};off.dmSize=sizeof(off);
                    off.dmFields=DM_POSITION|DM_PELSWIDTH|DM_PELSHEIGHT;
                    ChangeDisplaySettingsExW(name.c_str(),&off,nullptr,CDS_UPDATEREGISTRY|CDS_NORESET,nullptr);
                    break;
                }
            }
        }catch(const std::exception&){}
        if(active&&!t.paths.empty())t.apply();
    }catch(...){}
}
}
