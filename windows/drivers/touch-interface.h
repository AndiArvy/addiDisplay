#pragma once
// Include winioctl.h (user mode) or ntddk.h (kernel mode) before this header.
#define IOCTL_ADDI_TOUCH_FRAME CTL_CODE(FILE_DEVICE_UNKNOWN, 0x800, METHOD_BUFFERED, FILE_WRITE_DATA)
#define IOCTL_ADDI_TOUCH_CANCEL CTL_CODE(FILE_DEVICE_UNKNOWN, 0x801, METHOD_BUFFERED, FILE_WRITE_DATA)
#define IOCTL_ADDI_TOUCH_HEARTBEAT CTL_CODE(FILE_DEVICE_UNKNOWN, 0x802, METHOD_BUFFERED, FILE_WRITE_DATA)
#define ADDI_TOUCH_INTERFACE_GUID_INIT {0x42c941ad,0xf0b9,0x4b91,{0xb1,0x3a,0xda,0xa9,0x04,0x8d,0x37,0x65}}
constexpr int AddiTouchWidthInHundredthsOfAnInch = 1013;
constexpr int AddiTouchHeightInHundredthsOfAnInch = 617;
#pragma pack(push, 1)
struct AddiContact { unsigned char id, phase; unsigned short x,y,reserved; };
struct AddiTouchFrame {
    unsigned int version;
    unsigned int generation;
    unsigned long long sequence;
    unsigned int count;
    AddiContact contacts[10];
};
#pragma pack(pop)
static_assert(sizeof(AddiTouchFrame)==100,"Touch IOCTL ABI changed");
