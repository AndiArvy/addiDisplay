// SPDX-License-Identifier: GPL-3.0-only
#include "usb-speed.hpp"
#include <windows.h>
#include <winioctl.h>
#include <usbioctl.h>
#include "usb-accessory.hpp"
#include <initguid.h>
#include <devpkey.h>

namespace addi::usb {
// Match the hub port by the physical device's driver key. An ADB-enabled
// accessory exposes WinUSB on a child of the composite USB device.
const char* linkSpeed(const std::wstring& path){
    DEVPROPTYPE type{};
    wchar_t id[MAX_DEVICE_ID_LEN]{};
    ULONG bytes=sizeof(id);
    DEVINST node{};
    if(CM_Get_Device_Interface_PropertyW(path.c_str(),&DEVPKEY_Device_InstanceId,&type,
        reinterpret_cast<PBYTE>(id),&bytes,0)!=CR_SUCCESS || type!=DEVPROP_TYPE_STRING ||
        CM_Locate_DevNodeW(&node,id,CM_LOCATE_DEVNODE_NORMAL)!=CR_SUCCESS)return "Unknown";
    if(std::wstring_view(id).find(L"&MI_")!=std::wstring_view::npos){
        DEVINST parent{};
        if(CM_Get_Parent(&parent,node,0)!=CR_SUCCESS)return "Unknown";
        node=parent;
    }
    wchar_t driver[512]{};
    bytes=sizeof(driver);
    if(CM_Get_DevNode_Registry_PropertyW(node,CM_DRP_DRIVER,nullptr,driver,&bytes,0)!=CR_SUCCESS)
        return "Unknown";

    constexpr GUID hubInterface={0xf18a0e88,0xc30c,0x11d0,{0x88,0x15,0x00,0xa0,0xc9,0x06,0xbe,0xd8}};
    for(const auto& hubPath:paths(hubInterface)){
        HANDLE hub=CreateFileW(hubPath.c_str(),GENERIC_WRITE,FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,0,nullptr);
        if(hub==INVALID_HANDLE_VALUE)continue;
        struct Close { HANDLE handle; ~Close(){CloseHandle(handle);} } close{hub};
        USB_NODE_INFORMATION info{};
        DWORD read{};
        if(!DeviceIoControl(hub,IOCTL_USB_GET_NODE_INFORMATION,&info,sizeof(info),&info,sizeof(info),&read,nullptr))continue;
        for(ULONG port=1;port<=info.u.HubInformation.HubDescriptor.bNumberOfPorts;++port){
            alignas(ULONG) unsigned char buffer[4096]{};
            auto key=reinterpret_cast<PUSB_NODE_CONNECTION_DRIVERKEY_NAME>(buffer);
            key->ConnectionIndex=port;
            if(!DeviceIoControl(hub,IOCTL_USB_GET_NODE_CONNECTION_DRIVERKEY_NAME,key,sizeof(*key),
                key,sizeof(buffer),&read,nullptr) || key->ActualLength>sizeof(buffer) ||
                _wcsnicmp(key->DriverKeyName,driver,512)!=0)continue;
            USB_NODE_CONNECTION_INFORMATION_EX_V2 v2{};
            v2.ConnectionIndex=port;
            v2.Length=sizeof(v2);
            v2.SupportedUsbProtocols.Usb300=1;
            if(!DeviceIoControl(hub,IOCTL_USB_GET_NODE_CONNECTION_INFORMATION_EX_V2,&v2,sizeof(v2),
                &v2,sizeof(v2),&read,nullptr))return "Unknown";
            if(v2.Flags.DeviceIsOperatingAtSuperSpeedPlusOrHigher)return "SuperSpeedPlus";
            if(v2.Flags.DeviceIsOperatingAtSuperSpeedOrHigher)return "SuperSpeed";
            auto connection=reinterpret_cast<PUSB_NODE_CONNECTION_INFORMATION_EX>(buffer);
            connection->ConnectionIndex=port;
            if(!DeviceIoControl(hub,IOCTL_USB_GET_NODE_CONNECTION_INFORMATION_EX,connection,sizeof(*connection),
                connection,sizeof(buffer),&read,nullptr))return "Unknown";
            switch(connection->Speed){
                case UsbHighSpeed:return "High-Speed";
                case UsbFullSpeed:return "Full-Speed";
                case UsbLowSpeed:return "Low-Speed";
                default:return "Unknown";
            }
        }
    }
    return "Unknown";
}
}
