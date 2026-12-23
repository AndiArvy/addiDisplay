# SPDX-FileCopyrightText: 2026 AndiArvy
# SPDX-License-Identifier: GPL-3.0-only
# See LICENSE and NOTICE for the license and attribution terms.

cmake_minimum_required(VERSION 3.22)
project(addiDisplay VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
add_library(addi_protocol INTERFACE)
target_include_directories(addi_protocol INTERFACE windows/common)
if(MSVC)
    add_compile_options(/W4 /permissive- /utf-8)
    add_compile_definitions(NOMINMAX WIN32_LEAN_AND_MEAN)
endif()
add_executable(protocol-tests tests/protocol_tests.cpp)
target_link_libraries(protocol-tests PRIVATE addi_protocol)
enable_testing()
add_test(NAME protocol COMMAND protocol-tests)
if(WIN32)
    add_test(NAME usb-driver-models COMMAND powershell.exe -NoProfile -ExecutionPolicy Bypass
        -File "${CMAKE_SOURCE_DIR}/tests/usb-driver-models.Tests.ps1")
endif()
if(WIN32)
    add_executable(addi-probe windows/host/probe.cpp)
    target_include_directories(addi-probe PRIVATE .tools/nvcodec)
    target_link_libraries(addi-probe PRIVATE d3d11 dxgi)
endif()
if(WIN32)
    set(ADDI_WDK "C:/Program Files (x86)/Windows Kits/10" CACHE PATH "Installed Windows Kit")
    set(ADDI_WDK_VERSION "10.0.26100.0" CACHE STRING "Windows Kit version")
    add_library(addi-display-compile OBJECT windows/display/Driver.cpp)
    target_include_directories(addi-display-compile SYSTEM PRIVATE
        "${ADDI_WDK}/Include/wdf/umdf/2.25"
        "${ADDI_WDK}/Include/${ADDI_WDK_VERSION}/um/iddcx/1.4")
    target_compile_definitions(addi-display-compile PRIVATE UMDF_DRIVER UMDF_VERSION_MAJOR=2 UMDF_VERSION_MINOR=25 UMDF_MINIMUM_VERSION_REQUIRED=25 IDDCX_VERSION_MAJOR=1 IDDCX_VERSION_MINOR=4)
endif()
if(WIN32)
    add_library(AddiDisplay SHARED $<TARGET_OBJECTS:addi-display-compile>)
    target_link_libraries(AddiDisplay PRIVATE d3d11 dxgi ntdll advapi32
        "${ADDI_WDK}/Lib/wdf/umdf/x64/2.25/WdfDriverStubUm.lib"
        "${ADDI_WDK}/Lib/${ADDI_WDK_VERSION}/um/x64/iddcx/1.4/iddcxstub.lib")
endif()
if(WIN32)
    add_library(addi-touch-compile OBJECT windows/touch/Driver.cpp)
    target_include_directories(addi-touch-compile SYSTEM BEFORE PRIVATE
        "${ADDI_WDK}/Include/${ADDI_WDK_VERSION}/km"
        "${ADDI_WDK}/Include/wdf/kmdf/1.33")
    target_compile_definitions(addi-touch-compile PRIVATE _AMD64_ AMD64 KMDF_VERSION_MAJOR=1 KMDF_VERSION_MINOR=33 KMDF_MINIMUM_VERSION_REQUIRED=33)
    target_compile_options(addi-touch-compile PRIVATE /kernel /GR- /EHs-c-)
endif()
if(WIN32)
    set(ADDI_TOUCH_BINARY "${CMAKE_BINARY_DIR}/$<CONFIG>/AddiTouch.sys")
    add_custom_command(OUTPUT "${ADDI_TOUCH_BINARY}"
        COMMAND "${CMAKE_LINKER}" /NOLOGO /DRIVER /SUBSYSTEM:NATIVE,10.00
            /ENTRY:FxDriverEntry /NODEFAULTLIB /MANIFEST:NO /INTEGRITYCHECK /MACHINE:X64
            "/OUT:${ADDI_TOUCH_BINARY}" $<TARGET_OBJECTS:addi-touch-compile>
            "${ADDI_WDK}/Lib/${ADDI_WDK_VERSION}/km/x64/ntoskrnl.lib"
            "${ADDI_WDK}/Lib/${ADDI_WDK_VERSION}/km/x64/hal.lib"
            "${ADDI_WDK}/Lib/${ADDI_WDK_VERSION}/km/x64/wmilib.lib"
            "${ADDI_WDK}/Lib/${ADDI_WDK_VERSION}/km/x64/libcntpr.lib"
            "${ADDI_WDK}/Lib/${ADDI_WDK_VERSION}/km/x64/BufferOverflowFastFailK.lib"
            "${ADDI_WDK}/Lib/${ADDI_WDK_VERSION}/km/x64/vhfkm.lib"
            "${ADDI_WDK}/Lib/wdf/kmdf/x64/1.33/WdfLdr.lib"
            "${ADDI_WDK}/Lib/wdf/kmdf/x64/1.33/WdfDriverEntry.lib"
        DEPENDS addi-touch-compile $<TARGET_OBJECTS:addi-touch-compile>
        COMMAND_EXPAND_LISTS VERBATIM)
    add_custom_target(addi-touch-driver ALL DEPENDS "${ADDI_TOUCH_BINARY}")
endif()
if(WIN32)
    add_executable(addi-host windows/host/stream.cpp windows/host/usb-speed.cpp windows/host/mf-encoder.cpp)
    target_include_directories(addi-host PRIVATE .tools/nvcodec)
    target_link_libraries(addi-host PRIVATE d3d11 dxgi windowsapp ws2_32 user32 cfgmgr32 winusb mfplat mfuuid strmiids ole32 delayimp)
    target_link_options(addi-host PRIVATE "/DELAYLOAD:mfplat.dll")
    add_executable(addi-capture-probe tools/capture-probe.cpp)
    target_link_libraries(addi-capture-probe PRIVATE d3d11 dxgi windowsapp user32 cfgmgr32 dwmapi)
    add_executable(addi-encode-probe tools/encode-probe.cpp)
    target_include_directories(addi-encode-probe PRIVATE .tools/nvcodec)
    target_link_libraries(addi-encode-probe PRIVATE d3d11 dxgi)
    add_executable(addi-usb-probe tools/usb-probe.cpp)
    target_link_libraries(addi-usb-probe PRIVATE winusb cfgmgr32)
    add_executable(addi-usb-link-speed tools/usb-link-speed.cpp)
    target_link_libraries(addi-usb-link-speed PRIVATE cfgmgr32)
    add_executable(addi-touch-check tools/touch-check.cpp)
    target_link_libraries(addi-touch-check PRIVATE user32 gdi32 cfgmgr32)
endif()

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    option(ADDI_BUILD_LINUX_HOST "Build the addiDisplay Linux host" ON)
    if(ADDI_BUILD_LINUX_HOST)
        add_subdirectory(linux)
    endif()
endif()
