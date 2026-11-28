#include "../windows/host/display.hpp"
#include <unordered_map>
#include <iostream>
#include <string_view>

namespace {
std::unordered_map<UINT32,POINT> contacts;
std::size_t peak=0;
unsigned downs=0,ups=0,cancellations=0;

std::vector<POINTER_DEVICE_INFO> pointerDevices(){
    UINT32 count=0;
    if(!GetPointerDevices(&count,nullptr)||!count)return {};
    std::vector<POINTER_DEVICE_INFO> devices(count);
    if(!GetPointerDevices(&count,devices.data()))return {};
    devices.resize(count);
    return devices;
}

RECT monitorBounds(){
    const auto topology=addi::Topology::query(QDC_ONLY_ACTIVE_PATHS);
    for(const auto& path:topology.paths){
        if(!addi::Topology::ownTarget(path)||path.sourceInfo.modeInfoIdx>=topology.modes.size())continue;
        const auto& source=topology.modes[path.sourceInfo.modeInfoIdx].sourceMode;
        return {source.position.x,source.position.y,source.position.x+static_cast<LONG>(source.width),
            source.position.y+static_cast<LONG>(source.height)};
    }
    throw std::runtime_error("Start an addiDisplay stream before opening the touch diagnostic.");
}

LRESULT CALLBACK windowProc(HWND window,UINT message,WPARAM wParam,LPARAM lParam){
    switch(message){
    case WM_POINTERDOWN:case WM_POINTERUPDATE:case WM_POINTERUP:{
        const auto id=GET_POINTERID_WPARAM(wParam);
        POINTER_INFO pointer{};
        if(!GetPointerInfo(id,&pointer)||pointer.pointerType!=PT_TOUCH)break;
        if(message==WM_POINTERDOWN){
            ++downs;
            std::wcout<<L"PT_TOUCH down "<<id<<L" at "<<pointer.ptPixelLocation.x<<L','<<pointer.ptPixelLocation.y<<std::endl;
        }
        if(message==WM_POINTERUP){
            ++ups;
            std::wcout<<L"PT_TOUCH up "<<id<<L" at "<<pointer.ptPixelLocation.x<<L','<<pointer.ptPixelLocation.y<<std::endl;
        }
        if(pointer.pointerFlags&POINTER_FLAG_CANCELED)++cancellations;
        if(message==WM_POINTERUP||(pointer.pointerFlags&POINTER_FLAG_CANCELED))contacts.erase(id);
        else if(pointer.pointerFlags&POINTER_FLAG_INCONTACT){
            ScreenToClient(window,&pointer.ptPixelLocation);
            contacts[id]=pointer.ptPixelLocation;
            peak=std::max(peak,contacts.size());
        }
        InvalidateRect(window,nullptr,FALSE);
        return 0;
    }
    case WM_POINTERCAPTURECHANGED:
        if(contacts.erase(GET_POINTERID_WPARAM(wParam)))++cancellations;
        InvalidateRect(window,nullptr,FALSE);
        return 0;
    case WM_PAINT:{
        PAINTSTRUCT paint{};
        HDC dc=BeginPaint(window,&paint);
        RECT bounds{};
        GetClientRect(window,&bounds);
        FillRect(dc,&bounds,reinterpret_cast<HBRUSH>(COLOR_WINDOW+1));
        HPEN grid=CreatePen(PS_SOLID,1,RGB(190,205,215));
        auto oldPen=SelectObject(dc,grid);
        for(int i=1;i<4;++i){
            LONG x=bounds.right*i/4,y=bounds.bottom*i/4;
            MoveToEx(dc,x,0,nullptr);LineTo(dc,x,bounds.bottom);
            MoveToEx(dc,0,y,nullptr);LineTo(dc,bounds.right,y);
        }
        SelectObject(dc,oldPen);
        DeleteObject(grid);
        auto summary=L"PT_TOUCH  |  Active "+std::to_wstring(contacts.size())+L"  |  Peak "+std::to_wstring(peak)+
            L"  |  Down "+std::to_wstring(downs)+L"  |  Up "+std::to_wstring(ups)+L"  |  Cancel "+std::to_wstring(cancellations);
        TextOutW(dc,16,16,summary.c_str(),static_cast<int>(summary.size()));
        constexpr wchar_t help[]=L"Tap, drag, and hold several fingers. Press Esc on the PC to close.";
        TextOutW(dc,16,38,help,static_cast<int>(std::size(help)-1));
        auto marker=CreateSolidBrush(RGB(15,120,112));
        auto oldBrush=SelectObject(dc,marker);
        for(const auto& [id,point]:contacts){
            Ellipse(dc,point.x-12,point.y-12,point.x+12,point.y+12);
            auto label=std::to_wstring(id);
            TextOutW(dc,point.x+15,point.y,label.c_str(),static_cast<int>(label.size()));
        }
        SelectObject(dc,oldBrush);
        DeleteObject(marker);
        EndPaint(window,&paint);
        return 0;
    }
    case WM_KEYDOWN:
        if(wParam==VK_ESCAPE){DestroyWindow(window);return 0;}
        break;
    case WM_DISPLAYCHANGE:
        // Retire a grid whose display was disconnected or reconfigured.
        DestroyWindow(window);
        return 0;
    case WM_DESTROY:PostQuitMessage(0);return 0;
    }
    return DefWindowProcW(window,message,wParam,lParam);
}
}

int wmain(int argc,wchar_t** argv){
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    try{
        const auto devices=pointerDevices();
        std::wcout<<L"Windows pointer devices: "<<devices.size()<<L'\n';
        for(const auto& device:devices){
            MONITORINFOEXW monitor{};
            monitor.cbSize=sizeof(monitor);
            GetMonitorInfoW(device.monitor,&monitor);
            std::wcout<<L"  type="<<device.pointerDeviceType<<L" capacity="<<device.maxActiveContacts
                <<L" monitor="<<monitor.szDevice<<L" product="<<device.productString;
            RECT physical{},display{};
            if(GetPointerDeviceRects(device.device,&physical,&display))
                std::wcout<<L" size_himetric="<<physical.right-physical.left<<L'x'<<physical.bottom-physical.top;
            std::wcout<<L'\n';
        }
        if(argc==2&&std::wstring_view(argv[1])==L"--list")return 0;
        const auto bounds=monitorBounds();
        HINSTANCE instance=GetModuleHandleW(nullptr);
        WNDCLASSW windowClass{};
        windowClass.lpfnWndProc=windowProc;
        windowClass.hInstance=instance;
        windowClass.hCursor=LoadCursorW(nullptr,MAKEINTRESOURCEW(32512));
        windowClass.lpszClassName=L"AddiDisplayTouchCheck";
        if(!RegisterClassW(&windowClass))throw std::runtime_error("Could not register the diagnostic window.");
        HWND window=CreateWindowExW(WS_EX_TOPMOST,windowClass.lpszClassName,L"addiDisplay native touch diagnostic",
            WS_POPUP|WS_VISIBLE,bounds.left,bounds.top,bounds.right-bounds.left,bounds.bottom-bounds.top,
            nullptr,nullptr,instance,nullptr);
        if(!window)throw std::runtime_error("Could not open the diagnostic window.");
        MSG message{};
        while(GetMessageW(&message,nullptr,0,0)>0){
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        std::wcout<<L"Peak="<<peak<<L" down="<<downs<<L" up="<<ups<<L" cancel="<<cancellations<<std::endl;
        return 0;
    }catch(const std::exception& error){std::cerr<<error.what()<<'\n';return 1;}
}
