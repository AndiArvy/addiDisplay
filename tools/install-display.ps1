#Requires -RunAsAdministrator
param([string]$PackageDirectory,[string]$ReportDirectory)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot -Parent
$package=if($PackageDirectory){$PackageDirectory}else{Join-Path $root 'out\package\display'}
$reports=if($ReportDirectory){$ReportDirectory}else{Join-Path $root 'out\reports'}
New-Item -ItemType Directory -Force $reports | Out-Null
$log=Join-Path $reports 'display-install.log'
Start-Transcript -Path $log -Force
try {
    $signing=Get-Content (Join-Path $package 'signing.json') | ConvertFrom-Json
    $certificate=New-Object System.Security.Cryptography.X509Certificates.X509Certificate2((Join-Path $package 'addiDisplay.cer'))
    if($certificate.Thumbprint -ne $signing.thumbprint -or $certificate.Subject -ne 'CN=addiDisplay Development'){throw 'Unexpected signing certificate'}
    Import-Certificate -FilePath (Join-Path $package 'addiDisplay.cer') -CertStoreLocation Cert:\LocalMachine\Root | Out-Null
    Import-Certificate -FilePath (Join-Path $package 'addiDisplay.cer') -CertStoreLocation Cert:\LocalMachine\TrustedPublisher | Out-Null

    $existing=@(Get-PnpDevice -Class Display | Where-Object {
        $ids=(Get-PnpDeviceProperty -InstanceId $_.InstanceId -KeyName DEVPKEY_Device_HardwareIds -ErrorAction SilentlyContinue).Data
        $ids -contains 'Root\ADDI_DISPLAY'
    })
    if($existing.Count -gt 1){throw 'Multiple addiDisplay devices exist; inspect before installing'}
    if($existing.Count -eq 0){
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
    public static void Create(){
        Guid guid=new Guid("4d36e968-e325-11ce-bfc1-08002be10318");IntPtr set=SetupDiCreateDeviceInfoList(ref guid,IntPtr.Zero);
        if(set==new IntPtr(-1))throw new Win32Exception();
        try {
            DeviceInfo info=new DeviceInfo();info.Size=(uint)Marshal.SizeOf(typeof(DeviceInfo));
            if(!SetupDiCreateDeviceInfo(set,"Display",ref guid,"addiDisplay Virtual Monitor",IntPtr.Zero,1,ref info))throw new Win32Exception();
            byte[] ids=Encoding.Unicode.GetBytes("Root\\ADDI_DISPLAY\0\0");
            if(!SetupDiSetDeviceRegistryProperty(set,ref info,1,ids,(uint)ids.Length))throw new Win32Exception();
            if(!SetupDiCallClassInstaller(0x19,set,ref info))throw new Win32Exception();
        }finally{SetupDiDestroyDeviceInfoList(set);}
    }
}
"@
        [AddiRootDevice]::Create()
    }
    pnputil /add-driver (Join-Path $package 'AddiDisplay.inf') /install
    $result=$LASTEXITCODE
    if($result -ne 0 -and $result -ne 3010){throw "Display driver installation failed: $result"}
    $devices=@(Get-PnpDevice -Class Display | Where-Object {
        (Get-PnpDeviceProperty -InstanceId $_.InstanceId -KeyName DEVPKEY_Device_HardwareIds -ErrorAction SilentlyContinue).Data -contains 'Root\ADDI_DISPLAY'
    })
    $receipt=@($devices | ForEach-Object { [pscustomobject]@{
        instanceId=$_.InstanceId;status=$_.Status
        problemCode=(Get-PnpDeviceProperty -InstanceId $_.InstanceId -KeyName DEVPKEY_Device_ProblemCode).Data
        driverInf=(Get-PnpDeviceProperty -InstanceId $_.InstanceId -KeyName DEVPKEY_Device_DriverInfPath).Data
        certificate=$signing.thumbprint
    }})
    $receipt | ConvertTo-Json | Set-Content -Encoding UTF8 (Join-Path $reports 'display-install.json')
    $receipt | Format-List
    if(@($receipt | Where-Object {$_.problemCode -ne 0}).Count){throw 'Driver did not start; see display-install.json'}
} finally { Stop-Transcript }
