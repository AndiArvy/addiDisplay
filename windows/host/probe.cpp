#include <windows.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <wrl/client.h>
#include <nvEncodeAPI.h>
#include <iostream>
#include <string>
#include <vector>
#include <stdexcept>
using Microsoft::WRL::ComPtr;
std::string json(const wchar_t* input) {
    std::string result="\"";
    for(const wchar_t* p=input;*p;++p){
        if(*p=='"'||*p=='\\')result+='\\';
        result+=(*p>=32&&*p<127)?static_cast<char>(*p):'?';
    }
    return result+'"';
}
int main() {
    ComPtr<IDXGIFactory1> factory;
    if(FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) return 1;
    HMODULE module=LoadLibraryW(L"nvEncodeAPI64.dll");
    if(!module){std::cerr<<"NVENC library unavailable\n";return 1;}
    auto create=reinterpret_cast<NVENCSTATUS(NVENCAPI*)(NV_ENCODE_API_FUNCTION_LIST*)>(GetProcAddress(module,"NvEncodeAPICreateInstance"));
    if(!create){FreeLibrary(module);return 1;}
    NV_ENCODE_API_FUNCTION_LIST api{}; api.version=NV_ENCODE_API_FUNCTION_LIST_VER;
    auto status=create(&api);
    if(status!=NV_ENC_SUCCESS){std::cerr<<"NVENC API init error "<<status<<'\n';FreeLibrary(module);return 1;}
    std::cout<<"{\n  \"target\": {\"width\":3200,\"height\":2136,\"fps\":144},\n  \"adapters\": [\n";
    bool first=true, opened=false;
    for(UINT i=0;;++i){
        ComPtr<IDXGIAdapter1> adapter;
        if(factory->EnumAdapters1(i,&adapter)==DXGI_ERROR_NOT_FOUND)break;
        DXGI_ADAPTER_DESC1 desc{}; adapter->GetDesc1(&desc);
        if(!first)std::cout<<",\n"; first=false;
        std::cout<<"    {\"name\":"<<json(desc.Description)<<",\"vendorId\":"<<desc.VendorId;
        if(desc.VendorId==0x10de){
            ComPtr<ID3D11Device> device;
            auto hr=D3D11CreateDevice(adapter.Get(),D3D_DRIVER_TYPE_UNKNOWN,nullptr,D3D11_CREATE_DEVICE_BGRA_SUPPORT,nullptr,0,D3D11_SDK_VERSION,&device,nullptr,nullptr);
            if(FAILED(hr)){std::cout<<",\"d3dError\":"<<hr;}
            else {
                NV_ENC_OPEN_ENCODE_SESSION_EX_PARAMS params{}; params.version=NV_ENC_OPEN_ENCODE_SESSION_EX_PARAMS_VER;
                params.device=device.Get(); params.deviceType=NV_ENC_DEVICE_TYPE_DIRECTX; params.apiVersion=NVENCAPI_VERSION;
                void* encoder=nullptr;
                status=api.nvEncOpenEncodeSessionEx(&params,&encoder);
                std::cout<<",\"nvencOpenStatus\":"<<status;
                if(status==NV_ENC_SUCCESS){
                    opened=true;
                    std::uint32_t count=0;
                    api.nvEncGetEncodeGUIDCount(encoder,&count);
                    std::vector<GUID> guids(count); std::uint32_t written=0;
                    if(count)api.nvEncGetEncodeGUIDs(encoder,guids.data(),count,&written);
                    std::cout<<",\"codecs\":[";
                    for(std::uint32_t j=0;j<written;++j){
                        if(j)std::cout<<',';
                        auto guid=guids[j];
                        const char* name=(guid==NV_ENC_CODEC_H264_GUID)?"h264":(guid==NV_ENC_CODEC_HEVC_GUID)?"hevc":(guid==NV_ENC_CODEC_AV1_GUID)?"av1":"unknown";
                        std::cout<<"{\"name\":\""<<name<<"\"";
                        struct Query{const char* name;NV_ENC_CAPS cap;};
                        for(auto q: {Query{"maxWidth",NV_ENC_CAPS_WIDTH_MAX},Query{"maxHeight",NV_ENC_CAPS_HEIGHT_MAX},Query{"maxMacroblocksPerSecond",NV_ENC_CAPS_MB_PER_SEC_MAX},Query{"supports444",NV_ENC_CAPS_SUPPORT_YUV444_ENCODE}}){
                            NV_ENC_CAPS_PARAM caps{};caps.version=NV_ENC_CAPS_PARAM_VER;caps.capsToQuery=q.cap;
                            int value=0;
                            if(api.nvEncGetEncodeCaps(encoder,guid,&caps,&value)==NV_ENC_SUCCESS)
                                std::cout<<",\""<<q.name<<"\":"<<value;
                        }
                        std::cout<<'}';
                    }
                    std::cout<<']'; api.nvEncDestroyEncoder(encoder);
                }
            }
        }
        std::cout<<'}';
    }
    std::cout<<"\n  ],\n  \"note\":\"Capability query only; sustained encoding throughput has not been measured.\"\n}\n";
    FreeLibrary(module);return opened?0:1;
}
