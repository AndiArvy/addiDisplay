#include "../windows/host/usb-accessory.hpp"
#include <iostream>
#include <set>
int main(){
    std::set<std::wstring> seen;
    for(const auto& guid:{addi::usb::accessoryInterface,addi::usb::adbInterface,addi::usb::deviceInterface}){
        for(const auto& path:addi::usb::paths(guid)){
            auto lower=path;std::transform(lower.begin(),lower.end(),lower.begin(),towlower);
            if(lower.find(L"vid_2717")==std::wstring::npos&&lower.find(L"vid_18d1")==std::wstring::npos)continue;
            if(!seen.insert(path).second)continue;
            std::wcout<<L"USB interface: "<<path<<std::endl;
            try {addi::usb::Device device(path);std::cout<<"AOA protocol="<<device.protocol()<<std::endl;}
            catch(const std::exception& e){std::cout<<"Probe: "<<e.what()<<std::endl;}
        }
    }
    if(seen.empty()){std::cout<<"No Xiaomi/Google USB interfaces found in the supported interface classes."<<std::endl;return 1;}
    return 0;
}
