#include "../windows/host/usb-accessory.hpp"
#include <iostream>
#include <set>
int main(){
    std::set<std::wstring> seen;
    // Only query interfaces bound to this project. Vendor filtering omitted new
    // models, while querying the ADB class can conflict with the shared server.
    for(const auto& path:addi::usb::paths(addi::usb::accessoryInterface)){
        if(!seen.insert(path).second)continue;
        std::wcout<<L"USB interface: "<<path<<std::endl;
        try {addi::usb::Device device(path);std::cout<<"AOA protocol="<<device.protocol()<<std::endl;}
        catch(const std::exception& e){std::cout<<"Probe: "<<e.what()<<std::endl;}
    }
    if(seen.empty()){std::cout<<"No addiDisplay USB interfaces found. Enable or repair the USB accessory service with File transfer selected."<<std::endl;return 1;}
    return 0;
}
