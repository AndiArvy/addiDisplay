#pragma once
#define ADDI_DISPLAY_INTERFACE_GUID_INIT {0x79a8702b,0x6291,0x4437,{0x9e,0xa5,0x93,0x13,0x77,0x27,0x54,0x21}}
#define IOCTL_ADDI_DISPLAY_CONFIGURE CTL_CODE(FILE_DEVICE_UNKNOWN,0x810,METHOD_BUFFERED,FILE_WRITE_DATA)
struct AddiDisplayConfiguration { unsigned int size,version,nativeWidth,nativeHeight; };
static_assert(sizeof(AddiDisplayConfiguration)==16);
