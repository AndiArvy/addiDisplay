function New-AddiRootDevice([guid]$ClassGuid,[string]$ClassName,[string]$Description,[string]$HardwareId) {
    if(-not ('AddiRootDevice' -as [type])){
        Add-Type -TypeDefinition @"
using System;
using System.ComponentModel;
using System.Runtime.InteropServices;
using System.Text;
public static class AddiRootDevice {
    [StructLayout(LayoutKind.Sequential)] struct DeviceInfo { public uint Size;public Guid Class;public uint Instance;public IntPtr Reserved; }
    [DllImport("setupapi.dll",SetLastError=true)] static extern IntPtr SetupDiCreateDeviceInfoList(ref Guid guid,IntPtr parent);
    [DllImport("setupapi.dll",CharSet=CharSet.Unicode,SetLastError=true)] static extern bool SetupDiCreateDeviceInfo(IntPtr set,string name,ref Guid guid,string description,IntPtr parent,uint flags,ref DeviceInfo info);
    [DllImport("setupapi.dll",CharSet=CharSet.Unicode,SetLastError=true)] static extern bool SetupDiSetDeviceRegistryProperty(IntPtr set,ref DeviceInfo info,uint property,byte[] data,uint length);
    [DllImport("setupapi.dll",SetLastError=true)] static extern bool SetupDiCallClassInstaller(uint function,IntPtr set,ref DeviceInfo info);
    [DllImport("setupapi.dll")] static extern bool SetupDiDestroyDeviceInfoList(IntPtr set);
    public static void Create(Guid guid, string name, string description, string hardwareId){
        IntPtr set=SetupDiCreateDeviceInfoList(ref guid,IntPtr.Zero);
        if(set==new IntPtr(-1))throw new Win32Exception();
        try {
            DeviceInfo info=new DeviceInfo();info.Size=(uint)Marshal.SizeOf(typeof(DeviceInfo));
            if(!SetupDiCreateDeviceInfo(set,name,ref guid,description,IntPtr.Zero,1,ref info))throw new Win32Exception();
            byte[] ids=Encoding.Unicode.GetBytes(hardwareId+"\0\0");
            if(!SetupDiSetDeviceRegistryProperty(set,ref info,1,ids,(uint)ids.Length))throw new Win32Exception();
            if(!SetupDiCallClassInstaller(0x19,set,ref info))throw new Win32Exception();
        }finally{SetupDiDestroyDeviceInfoList(set);}
    }
}
"@
    }
    [AddiRootDevice]::Create($ClassGuid,$ClassName,$Description,$HardwareId)
}
