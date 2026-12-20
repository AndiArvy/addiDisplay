#pragma once
#include <windows.h>
#include <winusb.h>
#include <usb.h>
#include <cfgmgr32.h>
#include <array>
#include <vector>
#include <string>
#include <stdexcept>
#include <algorithm>
#include <span>
#include <cstdint>
#include <cwctype>
#include <atomic>
#include <chrono>

namespace addi::usb {
inline constexpr GUID accessoryInterface={0x7158d5e5,0xcfe3,0x4d7a,{0x9d,0x29,0x23,0x91,0x66,0xe8,0x65,0xb4}};
inline constexpr GUID adbInterface={0xf72fe0d4,0xcbcb,0x407d,{0x88,0x14,0x9e,0xd6,0x73,0xd0,0xdd,0x6b}};
inline constexpr GUID deviceInterface={0xa5dcbf10,0x6530,0x11d2,{0x90,0x1f,0x00,0xc0,0x4f,0xb9,0x51,0xed}};
inline std::vector<std::wstring> paths(const GUID& interfaceId){
    auto guid=interfaceId;ULONG length=0;
    if(CM_Get_Device_Interface_List_SizeW(&length,&guid,nullptr,CM_GET_DEVICE_INTERFACE_LIST_PRESENT)!=CR_SUCCESS)return {};
    std::vector<wchar_t> buffer(length);
    if(CM_Get_Device_Interface_ListW(&guid,nullptr,buffer.data(),length,CM_GET_DEVICE_INTERFACE_LIST_PRESENT)!=CR_SUCCESS)return {};
    std::vector<std::wstring> result;
    for(const wchar_t* p=buffer.data();p&&*p;p+=wcslen(p)+1)result.emplace_back(p);
    return result;
}
inline bool accessoryPath(const std::wstring& path){
    auto lower=path;std::transform(lower.begin(),lower.end(),lower.begin(),towlower);
    return lower.find(L"vid_18d1&pid_2d00")!=std::wstring::npos||lower.find(L"vid_18d1&pid_2d01&mi_00")!=std::wstring::npos;
}
class Device {
    HANDLE file_=INVALID_HANDLE_VALUE;
    WINUSB_INTERFACE_HANDLE interface_=nullptr;
    UCHAR input_=0,output_=0;
    std::array<unsigned char,16384> buffered_{};
    size_t position_=0,available_=0;
    std::atomic<bool> cancelled_=false;
    const std::atomic<bool>* stopping_=nullptr;
    std::atomic<ULONG> readTimeout_=0;
public:
    Device(const std::wstring& path,const std::atomic<bool>* stopping=nullptr):stopping_(stopping){
        file_=CreateFileW(path.c_str(),GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,FILE_FLAG_OVERLAPPED,nullptr);
        if(file_==INVALID_HANDLE_VALUE)throw std::runtime_error("Open USB interface: Windows error "+std::to_string(GetLastError()));
        if(!WinUsb_Initialize(file_,&interface_)){auto error=GetLastError();CloseHandle(file_);file_=INVALID_HANDLE_VALUE;
            throw std::runtime_error("Initialize WinUSB: Windows error "+std::to_string(error));}
        ULONG timeout=3000;WinUsb_SetPipePolicy(interface_,0,PIPE_TRANSFER_TIMEOUT,sizeof(timeout),&timeout);
    }
    Device(const Device&)=delete;
    ~Device(){if(interface_)WinUsb_Free(interface_);if(file_!=INVALID_HANDLE_VALUE)CloseHandle(file_);}
    UINT protocol(){
        std::array<UCHAR,2> data{};ULONG read=0;WINUSB_SETUP_PACKET setup{0xc0,51,0,0,2};
        if(!WinUsb_ControlTransfer(interface_,setup,data.data(),2,&read,nullptr))
            throw std::runtime_error("AOA protocol query: Windows error "+std::to_string(GetLastError()));
        if(read!=2)throw std::runtime_error("Short AOA protocol response");return data[0]|(UINT(data[1])<<8);
    }
    // A device can disappear during request 53. Only enumeration can tell
    // whether the switch succeeded in that case.
    DWORD startAccessory(){
        if(!protocol())throw std::runtime_error("The device did not advertise Android accessory protocol support");
        const std::array<std::string,6> strings={"addiDisplay","USB Display","addiDisplay direct USB display","1","","addiDisplay-USB-v1"};
        for(USHORT index=0;index<strings.size();++index){
            const auto& value=strings[index];ULONG transferred=0;WINUSB_SETUP_PACKET setup{0x40,52,0,index,static_cast<USHORT>(value.size()+1)};
            if(!WinUsb_ControlTransfer(interface_,setup,reinterpret_cast<PUCHAR>(const_cast<char*>(value.c_str())),setup.Length,&transferred,nullptr))
                throw std::runtime_error("Send accessory identity: Windows error "+std::to_string(GetLastError()));
        }
        ULONG transferred=0;WINUSB_SETUP_PACKET setup{0x40,53,0,0,0};
        if(!WinUsb_ControlTransfer(interface_,setup,nullptr,0,&transferred,nullptr)){
            auto error=GetLastError();
            if(error!=ERROR_DEVICE_NOT_CONNECTED&&error!=ERROR_GEN_FAILURE&&error!=ERROR_OPERATION_ABORTED)
                throw std::runtime_error("AOA start request 53 failed: Windows error "+std::to_string(error));
            return error;
        }
        return ERROR_SUCCESS;
    }
    void configurePipes(){
        USB_INTERFACE_DESCRIPTOR descriptor{};
        if(!WinUsb_QueryInterfaceSettings(interface_,0,&descriptor))throw std::runtime_error("Cannot query accessory interface");
        if(descriptor.bInterfaceClass==0xff&&descriptor.bInterfaceSubClass==0x42)
            throw std::runtime_error("Refusing to use an ADB interface for accessory data");
        for(UCHAR index=0;index<descriptor.bNumEndpoints;++index){
            WINUSB_PIPE_INFORMATION pipe{};
            if(!WinUsb_QueryPipe(interface_,0,index,&pipe)||pipe.PipeType!=UsbdPipeTypeBulk)continue;
            if(pipe.PipeId&0x80)input_=pipe.PipeId;else output_=pipe.PipeId;
        }
        if(!input_||!output_)throw std::runtime_error("Accessory bulk input/output endpoints missing");
        ULONG timeout=1500;
        if(!WinUsb_SetPipePolicy(interface_,output_,PIPE_TRANSFER_TIMEOUT,sizeof(timeout),&timeout))throw std::runtime_error("Cannot set USB write timeout");
        timeout=500;
        if(!WinUsb_SetPipePolicy(interface_,input_,PIPE_TRANSFER_TIMEOUT,sizeof(timeout),&timeout))throw std::runtime_error("Cannot set USB read timeout");
    }
    void cancelRead() noexcept {cancelled_=true;if(interface_&&input_)WinUsb_AbortPipe(interface_,input_);}
    void resumeRead() noexcept {cancelled_=false;}
    void handshakeRead(bool handshake) noexcept {readTimeout_=handshake?5000:0;}
    void read(std::span<unsigned char> data){
        auto started=std::chrono::steady_clock::now();
        while(!data.empty()){
            if(cancelled_||(stopping_&&stopping_->load()))throw std::runtime_error("USB accessory read cancelled");
            if(position_==available_){
                ULONG count=0;
                if(!WinUsb_ReadPipe(interface_,input_,buffered_.data(),static_cast<ULONG>(buffered_.size()),&count,nullptr)){
                    auto error=GetLastError();
                    if(error==ERROR_SEM_TIMEOUT){
                        auto limit=readTimeout_.load();
                        if(limit&&std::chrono::steady_clock::now()-started>std::chrono::milliseconds(limit))throw std::runtime_error("USB accessory handshake timed out");
                        continue;
                    }
                    throw std::runtime_error("USB accessory read: Windows error "+std::to_string(error));
                }
                if(!count)continue;position_=0;available_=count;
            }
            auto count=std::min(data.size(),available_-position_);
            std::copy_n(buffered_.data()+position_,count,data.data());position_+=count;data=data.subspan(count);
        }
    }
    void write(std::span<const unsigned char> data){
        while(!data.empty()){
            auto size=static_cast<ULONG>(std::min<size_t>(data.size(),16384));ULONG count=0;
            if(!WinUsb_WritePipe(interface_,output_,const_cast<PUCHAR>(data.data()),size,&count,nullptr)||!count)
                throw std::runtime_error("USB accessory write: Windows error "+std::to_string(GetLastError()));
            data=data.subspan(count);
        }
    }
};
}
