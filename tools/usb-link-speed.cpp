// Query hub metadata only. Never open a streaming interface or send AOA requests.
#include <windows.h>
#include <winioctl.h>
#include <initguid.h>
#include <usbiodef.h>
#include <usbioctl.h>
#include <cfgmgr32.h>
#include <vector>
#include <iostream>

int main(){
    GUID guid=GUID_DEVINTERFACE_USB_HUB;ULONG length=0;
    if(CM_Get_Device_Interface_List_SizeW(&length,&guid,nullptr,CM_GET_DEVICE_INTERFACE_LIST_PRESENT)!=CR_SUCCESS)return 1;
    std::vector<wchar_t> hubs(length);
    if(CM_Get_Device_Interface_ListW(&guid,nullptr,hubs.data(),length,CM_GET_DEVICE_INTERFACE_LIST_PRESENT)!=CR_SUCCESS)return 1;
    unsigned opened=0,denied=0,matched=0;
    for(const wchar_t* path=hubs.data();path&&*path;path+=wcslen(path)+1){
        HANDLE hub=CreateFileW(path,GENERIC_WRITE,FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,0,nullptr);
        if(hub==INVALID_HANDLE_VALUE){++denied;continue;}
        ++opened;USB_NODE_INFORMATION node{};node.NodeType=UsbHub;DWORD bytes=0;
        if(DeviceIoControl(hub,IOCTL_USB_GET_NODE_INFORMATION,&node,sizeof(node),&node,sizeof(node),&bytes,nullptr)){
            for(ULONG port=1;port<=node.u.HubInformation.HubDescriptor.bNumberOfPorts;++port){
                std::vector<unsigned char> buffer(4096);
                auto* connection=reinterpret_cast<PUSB_NODE_CONNECTION_INFORMATION_EX>(buffer.data());
                connection->ConnectionIndex=port;
                if(!DeviceIoControl(hub,IOCTL_USB_GET_NODE_CONNECTION_INFORMATION_EX,connection,sizeof(*connection),connection,static_cast<DWORD>(buffer.size()),&bytes,nullptr))continue;
                if(connection->ConnectionStatus!=DeviceConnected)continue;
                const auto& device=connection->DeviceDescriptor;
                if(!((device.idVendor==0x18d1&&(device.idProduct==0x2d00||device.idProduct==0x2d01))||device.idVendor==0x2717))continue;
                USB_NODE_CONNECTION_INFORMATION_EX_V2 details{};
                details.ConnectionIndex=port;details.Length=sizeof(details);details.SupportedUsbProtocols.Usb300=1;
                bool v2=DeviceIoControl(hub,IOCTL_USB_GET_NODE_CONNECTION_INFORMATION_EX_V2,&details,sizeof(details),&details,sizeof(details),&bytes,nullptr)!=FALSE;
                const bool super=v2&&details.Flags.DeviceIsOperatingAtSuperSpeedOrHigher;
                const bool plus=v2&&details.Flags.DeviceIsOperatingAtSuperSpeedPlusOrHigher;
                const char* speed=!v2?"Unknown":plus?"SuperSpeedPlus":super?"SuperSpeed":connection->Speed==UsbHighSpeed?"HighSpeed":connection->Speed==UsbFullSpeed?"FullSpeed":connection->Speed==UsbLowSpeed?"LowSpeed":"Unknown";
                std::cout<<"{\"vendorId\":"<<device.idVendor<<",\"productId\":"<<device.idProduct
                    <<",\"port\":"<<port<<",\"speed\":\""<<speed<<"\",\"v2Available\":"<<(v2?"true":"false")
                    <<",\"operatingSuperSpeed\":"<<(super?"true":"false")<<",\"operatingSuperSpeedPlus\":"<<(plus?"true":"false")<<"}"<<std::endl;
                ++matched;
            }
        }
        CloseHandle(hub);
    }
    std::cerr<<"Hubs opened="<<opened<<" unavailable="<<denied<<" matching devices="<<matched<<std::endl;
    return matched?0:1;
}
