// SPDX-FileCopyrightText: 2026 AndiArvy
// SPDX-License-Identifier: LicenseRef-addiDisplay-Proprietary
// See LICENSE for the addiDisplay proprietary terms.

#include <windows.h>
#include <wdf.h>
#include <IddCx.h>
#include <d3d11.h>
#include <dxgi1_4.h>
#include <wrl/client.h>
#include <new>
#include <cstdio>
#include <initializer_list>
#include "../drivers/identity.h"
#include "../drivers/display-interface.h"
using Microsoft::WRL::ComPtr;

namespace {
// Event Log diagnostics remain available even when the device fails to start.
void logStage(const wchar_t* stage, NTSTATUS status=STATUS_SUCCESS) {
    wchar_t message[256];
    swprintf_s(message,L"addiDisplay: %s status=0x%08X",stage,static_cast<UINT>(status));
    HANDLE source=RegisterEventSourceW(nullptr,L"addiDisplay");
    if(source){const wchar_t* lines[]={message};
        ReportEventW(source,NT_SUCCESS(status)?EVENTLOG_INFORMATION_TYPE:EVENTLOG_ERROR_TYPE,
            0,1,nullptr,1,0,lines,nullptr);DeregisterEventSource(source);}
}

struct Mode { UINT width,height,hz; };
constexpr UINT modeCount=9;
const GUID containerId=ADDI_CONTAINER_GUID_INIT;

DISPLAYCONFIG_VIDEO_SIGNAL_INFO signal(Mode m, bool monitorMode) {
    DISPLAYCONFIG_VIDEO_SIGNAL_INFO s{};
    s.activeSize.cx=m.width;s.activeSize.cy=m.height;
    s.totalSize=s.activeSize;
    s.vSyncFreq.Numerator=m.hz;s.vSyncFreq.Denominator=1;
    s.hSyncFreq.Numerator=m.height*m.hz;s.hSyncFreq.Denominator=1;
    s.pixelRate=static_cast<UINT64>(m.width)*m.height*m.hz;
    s.scanLineOrdering=DISPLAYCONFIG_SCANLINE_ORDERING_PROGRESSIVE;
    s.AdditionalSignalInfo.vSyncFreqDivider=monitorMode ? 0 : 1;
    s.AdditionalSignalInfo.videoStandard=255;
    return s;
}
class FrameConsumer {
    IDDCX_SWAPCHAIN chain_;
    LUID luid_;
    HANDLE ready_,stop_=nullptr,thread_=nullptr;
    static DWORD WINAPI entry(void* self) {
        auto* worker=static_cast<FrameConsumer*>(self);
        worker->run();
        WdfObjectDelete(worker->chain_);
        return 0;
    }
    void run() {
        ComPtr<IDXGIFactory4> factory;
        ComPtr<IDXGIAdapter> adapter;
        ComPtr<ID3D11Device> device;
        ComPtr<IDXGIDevice> dxgi;
        if(FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) ||
            FAILED(factory->EnumAdapterByLuid(luid_,IID_PPV_ARGS(&adapter))) ||
            FAILED(D3D11CreateDevice(adapter.Get(),D3D_DRIVER_TYPE_UNKNOWN,nullptr,D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                nullptr,0,D3D11_SDK_VERSION,&device,nullptr,nullptr)) || FAILED(device.As(&dxgi))) return;
        IDARG_IN_SWAPCHAINSETDEVICE input{};input.pDevice=dxgi.Get();
        if(FAILED(IddCxSwapChainSetDevice(chain_,&input)))return;
        while(WaitForSingleObject(stop_,0)==WAIT_TIMEOUT){
            IDARG_OUT_RELEASEANDACQUIREBUFFER buffer{};
            auto status=IddCxSwapChainReleaseAndAcquireBuffer(chain_,&buffer);
            if(status==E_PENDING){
                HANDLE events[]={stop_,ready_};
                auto result=WaitForMultipleObjects(2,events,FALSE,16);
                if(result==WAIT_OBJECT_0||result==WAIT_FAILED)break;
                continue;
            }
            if(FAILED(status))break;
            ComPtr<IDXGIResource> surface;surface.Attach(buffer.MetaData.pSurface);
            // WGC captures this desktop in the user session; keep the IddCx swapchain advancing.
            surface.Reset();
            if(FAILED(IddCxSwapChainFinishedProcessingFrame(chain_)))break;
        }
    }
public:
    FrameConsumer(IDDCX_SWAPCHAIN chain,LUID luid,HANDLE ready):chain_(chain),luid_(luid),ready_(ready){}
    bool start(){
        stop_=CreateEventW(nullptr,TRUE,FALSE,nullptr);
        if(!stop_)return false;
        thread_=CreateThread(nullptr,0,entry,this,0,nullptr);return thread_!=nullptr;
    }
    ~FrameConsumer(){
        if(stop_)SetEvent(stop_);
        if(thread_){WaitForSingleObject(thread_,INFINITE);CloseHandle(thread_);}
        if(stop_)CloseHandle(stop_);
    }
};
struct MonitorContext { FrameConsumer* consumer; Mode modes[modeCount]; };
WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(MonitorContext,monitorContext);
struct DeviceContext { IDDCX_ADAPTER adapter; IDDCX_MONITOR monitor; WDFWAITLOCK lock; UINT width,height; volatile LONG ready; };
struct AdapterContext { DeviceContext* owner; };
WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(AdapterContext,adapterContext);
WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(DeviceContext,deviceContext);
}

EVT_WDF_DRIVER_DEVICE_ADD AddDevice;
EVT_WDF_DEVICE_D0_ENTRY EnterD0;
EVT_IDD_CX_ADAPTER_INIT_FINISHED AdapterReady;
EVT_IDD_CX_ADAPTER_COMMIT_MODES CommitModes;
EVT_IDD_CX_PARSE_MONITOR_DESCRIPTION ParseDescription;
EVT_IDD_CX_MONITOR_GET_DEFAULT_DESCRIPTION_MODES DefaultModes;
EVT_IDD_CX_MONITOR_QUERY_TARGET_MODES TargetModes;
EVT_IDD_CX_MONITOR_ASSIGN_SWAPCHAIN AssignChain;
EVT_IDD_CX_MONITOR_UNASSIGN_SWAPCHAIN UnassignChain;
EVT_WDF_OBJECT_CONTEXT_CLEANUP CleanupMonitor;
EVT_IDD_CX_DEVICE_IO_CONTROL DeviceControl;
NTSTATUS CreateMonitor(DeviceContext* context,UINT width,UINT height);
extern "C" DRIVER_INITIALIZE DriverEntry;

extern "C" BOOL WINAPI DllMain(HINSTANCE,UINT,LPVOID){return TRUE;}
_Use_decl_annotations_
extern "C" NTSTATUS DriverEntry(PDRIVER_OBJECT driver,PUNICODE_STRING path){
    WDF_DRIVER_CONFIG config;WDF_DRIVER_CONFIG_INIT(&config,AddDevice);
    logStage(L"DriverEntry");
    auto status=WdfDriverCreate(driver,path,WDF_NO_OBJECT_ATTRIBUTES,&config,WDF_NO_HANDLE);
    logStage(L"WdfDriverCreate",status);return status;
}
_Use_decl_annotations_
NTSTATUS AddDevice(WDFDRIVER,PWDFDEVICE_INIT init){
    logStage(L"AddDevice");
    WDF_PNPPOWER_EVENT_CALLBACKS power;WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&power);power.EvtDeviceD0Entry=EnterD0;
    WdfDeviceInitSetPnpPowerEventCallbacks(init,&power);
    IDD_CX_CLIENT_CONFIG config;IDD_CX_CLIENT_CONFIG_INIT(&config);
    config.EvtIddCxDeviceIoControl=DeviceControl;
    config.EvtIddCxAdapterInitFinished=AdapterReady;
    config.EvtIddCxAdapterCommitModes=CommitModes;
    config.EvtIddCxParseMonitorDescription=ParseDescription;
    config.EvtIddCxMonitorGetDefaultDescriptionModes=DefaultModes;
    config.EvtIddCxMonitorQueryTargetModes=TargetModes;
    config.EvtIddCxMonitorAssignSwapChain=AssignChain;
    config.EvtIddCxMonitorUnassignSwapChain=UnassignChain;
    auto status=IddCxDeviceInitConfig(init,&config);logStage(L"IddCxDeviceInitConfig",status);if(!NT_SUCCESS(status))return status;
    WDF_OBJECT_ATTRIBUTES attrs;WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attrs,DeviceContext);
    WDFDEVICE device;status=WdfDeviceCreate(&init,&attrs,&device);
    if(!NT_SUCCESS(status))return status;
    WDF_OBJECT_ATTRIBUTES lockAttrs;WDF_OBJECT_ATTRIBUTES_INIT(&lockAttrs);lockAttrs.ParentObject=device;
    status=WdfWaitLockCreate(&lockAttrs,&deviceContext(device)->lock);if(!NT_SUCCESS(status))return status;
    const GUID interfaceId=ADDI_DISPLAY_INTERFACE_GUID_INIT;
    status=WdfDeviceCreateDeviceInterface(device,&interfaceId,nullptr);if(!NT_SUCCESS(status))return status;
    status=IddCxDeviceInitialize(device);logStage(L"IddCxDeviceInitialize",status);return status;
}
_Use_decl_annotations_
NTSTATUS EnterD0(WDFDEVICE device,WDF_POWER_DEVICE_STATE){
    if(deviceContext(device)->adapter)return STATUS_SUCCESS;
    IDDCX_ADAPTER_CAPS caps{};caps.Size=sizeof(caps);caps.MaxMonitorsSupported=1;
    auto& info=caps.EndPointDiagnostics;info.Size=sizeof(info);
    info.GammaSupport=IDDCX_FEATURE_IMPLEMENTATION_NONE;info.TransmissionType=IDDCX_TRANSMISSION_TYPE_WIRED_OTHER;
    info.pEndPointFriendlyName=L"addiDisplay";info.pEndPointManufacturerName=L"addiDisplay";info.pEndPointModelName=L"Android USB display";
    IDDCX_ENDPOINT_VERSION version{};version.Size=sizeof(version);version.MajorVer=1;
    info.pFirmwareVersion=&version;info.pHardwareVersion=&version;
    WDF_OBJECT_ATTRIBUTES attrs;WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attrs,AdapterContext);
    IDARG_IN_ADAPTER_INIT input{};input.WdfDevice=device;input.pCaps=&caps;input.ObjectAttributes=&attrs;
    IDARG_OUT_ADAPTER_INIT output{};
    auto status=IddCxAdapterInitAsync(&input,&output);logStage(L"IddCxAdapterInitAsync",status);
    if(NT_SUCCESS(status)){deviceContext(device)->adapter=output.AdapterObject;adapterContext(output.AdapterObject)->owner=deviceContext(device);}
    return status;
}
_Use_decl_annotations_
NTSTATUS AdapterReady(IDDCX_ADAPTER adapter,const IDARG_IN_ADAPTER_INIT_FINISHED* result){
    logStage(L"AdapterReady",result->AdapterInitStatus);
    if(!NT_SUCCESS(result->AdapterInitStatus))return result->AdapterInitStatus;
    InterlockedExchange(&adapterContext(adapter)->owner->ready,1);
    return STATUS_SUCCESS;
}
NTSTATUS CreateMonitor(DeviceContext* context,UINT width,UINT height){
    IDDCX_MONITOR_INFO info{};info.Size=sizeof(info);info.MonitorType=DISPLAYCONFIG_OUTPUT_TECHNOLOGY_INDIRECT_WIRED;
    info.MonitorContainerId=containerId;info.MonitorDescription.Size=sizeof(info.MonitorDescription);
    info.MonitorDescription.Type=IDDCX_MONITOR_DESCRIPTION_TYPE_EDID;
    WDF_OBJECT_ATTRIBUTES attrs;WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attrs,MonitorContext);
    attrs.EvtCleanupCallback=CleanupMonitor;
    IDARG_IN_MONITORCREATE input{};input.pMonitorInfo=&info;input.ObjectAttributes=&attrs;
    IDARG_OUT_MONITORCREATE output{};auto status=IddCxMonitorCreate(context->adapter,&input,&output);
    if(!NT_SUCCESS(status))return status;
    auto* monitor=monitorContext(output.MonitorObject);
    UINT index=0;for(UINT divisor:{1u,2u,4u})for(UINT fps:{60u,90u,120u}){
        monitor->modes[index++]={(width/divisor)&~1u,(height/divisor)&~1u,fps};
    }
    logStage(L"IddCxMonitorCreate",status);
    IDARG_OUT_MONITORARRIVAL arrival{};status=IddCxMonitorArrival(output.MonitorObject,&arrival);
    logStage(L"IddCxMonitorArrival",status);
    if(NT_SUCCESS(status)){context->monitor=output.MonitorObject;context->width=width;context->height=height;}
    else WdfObjectDelete(output.MonitorObject);
    return status;
}
_Use_decl_annotations_
NTSTATUS CommitModes(IDDCX_ADAPTER,const IDARG_IN_COMMITMODES*){return STATUS_SUCCESS;}
_Use_decl_annotations_
NTSTATUS ParseDescription(const IDARG_IN_PARSEMONITORDESCRIPTION*,IDARG_OUT_PARSEMONITORDESCRIPTION*){return STATUS_NOT_IMPLEMENTED;}
_Use_decl_annotations_
NTSTATUS DefaultModes(IDDCX_MONITOR monitor,const IDARG_IN_GETDEFAULTDESCRIPTIONMODES* input,IDARG_OUT_GETDEFAULTDESCRIPTIONMODES* output){
    logStage(L"DefaultModes");
    output->DefaultMonitorModeBufferOutputCount=modeCount;output->PreferredMonitorModeIdx=0;
    if(input->DefaultMonitorModeBufferInputCount==0)return STATUS_SUCCESS;
    if(input->DefaultMonitorModeBufferInputCount<modeCount)return STATUS_BUFFER_TOO_SMALL;
    for(UINT i=0;i<modeCount;++i){
        auto& m=input->pDefaultMonitorModes[i];m={};m.Size=sizeof(m);m.Origin=IDDCX_MONITOR_MODE_ORIGIN_DRIVER;
        m.MonitorVideoSignalInfo=signal(monitorContext(monitor)->modes[i],true);
    }
    return STATUS_SUCCESS;
}
_Use_decl_annotations_
NTSTATUS TargetModes(IDDCX_MONITOR monitor,const IDARG_IN_QUERYTARGETMODES* input,IDARG_OUT_QUERYTARGETMODES* output){
    output->TargetModeBufferOutputCount=modeCount;
    if(input->TargetModeBufferInputCount==0)return STATUS_SUCCESS;
    if(input->TargetModeBufferInputCount<modeCount)return STATUS_BUFFER_TOO_SMALL;
    for(UINT i=0;i<modeCount;++i){
        auto& m=input->pTargetModes[i];m={};m.Size=sizeof(m);m.TargetVideoSignalInfo.targetVideoSignalInfo=signal(monitorContext(monitor)->modes[i],false);
    }
    return STATUS_SUCCESS;
}
_Use_decl_annotations_
NTSTATUS AssignChain(IDDCX_MONITOR monitor,const IDARG_IN_SETSWAPCHAIN* input){
    auto* context=monitorContext(monitor);delete context->consumer;context->consumer=nullptr;
    auto* consumer=new(std::nothrow) FrameConsumer(input->hSwapChain,input->RenderAdapterLuid,input->hNextSurfaceAvailable);
    if(!consumer||!consumer->start()){
        delete consumer;WdfObjectDelete(input->hSwapChain);return STATUS_SUCCESS;
    }
    context->consumer=consumer;return STATUS_SUCCESS;
}
_Use_decl_annotations_
NTSTATUS UnassignChain(IDDCX_MONITOR monitor){
    auto* context=monitorContext(monitor);delete context->consumer;context->consumer=nullptr;return STATUS_SUCCESS;
}
_Use_decl_annotations_
void CleanupMonitor(WDFOBJECT monitor){auto* c=monitorContext(monitor);delete c->consumer;c->consumer=nullptr;}

_Use_decl_annotations_
void DeviceControl(WDFDEVICE device,WDFREQUEST request,size_t,size_t length,ULONG code){
    if(code!=IOCTL_ADDI_DISPLAY_CONFIGURE){WdfRequestComplete(request,STATUS_INVALID_DEVICE_REQUEST);return;}
    if(length!=sizeof(AddiDisplayConfiguration)){WdfRequestComplete(request,STATUS_INVALID_BUFFER_SIZE);return;}
    AddiDisplayConfiguration* data=nullptr;
    auto status=WdfRequestRetrieveInputBuffer(request,sizeof(*data),reinterpret_cast<void**>(&data),nullptr);
    if(!NT_SUCCESS(status)){WdfRequestComplete(request,status);return;}
    if(data->size!=sizeof(*data)||data->version!=1||data->nativeWidth<256||data->nativeHeight<256||
       data->nativeWidth>8192||data->nativeHeight>8192||(data->nativeWidth&1)||(data->nativeHeight&1)){
        WdfRequestComplete(request,STATUS_INVALID_PARAMETER);return;
    }
    auto* context=deviceContext(device);
    WdfWaitLockAcquire(context->lock,nullptr);
    if(!InterlockedCompareExchange(&context->ready,0,0))status=STATUS_DEVICE_NOT_READY;
    else if(context->monitor&&context->width==data->nativeWidth&&context->height==data->nativeHeight)status=STATUS_SUCCESS;
    else {
        if(context->monitor){
            IddCxMonitorDeparture(context->monitor);context->monitor=nullptr;
        }
        status=CreateMonitor(context,data->nativeWidth,data->nativeHeight);
    }
    WdfWaitLockRelease(context->lock);WdfRequestComplete(request,status);
}
