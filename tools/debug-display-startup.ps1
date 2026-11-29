#Requires -RunAsAdministrator
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot -Parent
$key='HKLM:\SOFTWARE\Microsoft\Windows NT\CurrentVersion\WUDF\Services\AddiDisplay\Parameters\Wdf'
New-Item $key -Force | Out-Null
$old=Get-ItemProperty $key -Name HostProcessDbgBreakOnDriverLoad -ErrorAction SilentlyContinue
try {
    New-ItemProperty $key -Name HostProcessDbgBreakOnDriverLoad -Value 30 -PropertyType DWord -Force | Out-Null
    $restart=Start-Process pnputil.exe -WindowStyle Hidden -PassThru -ArgumentList '/restart-device "ROOT\DISPLAY\0002"' -RedirectStandardOutput "$root\out\reports\debug-restart.txt"
    $hostProcess=$null
    for($i=0;$i -lt 40;$i++){
        $hostProcess=Get-CimInstance Win32_Process -Filter "Name='WUDFHost.exe'" | Where-Object {$_.CommandLine -match 'addiDisplayGroup'} | Select-Object -First 1
        if($hostProcess){break};Start-Sleep -Milliseconds 250
    }
    if(-not $hostProcess){throw 'Dedicated addiDisplay UMDF host not found'}
    $hostProcess | Select-Object ProcessId,CommandLine | Format-List | Out-File "$root\out\reports\debug-host.txt"
    & 'C:\Program Files (x86)\Windows Kits\10\Debuggers\x64\cdb.exe' -p $hostProcess.ProcessId -logo "$root\out\reports\driver-debug.txt" -cf "$root\out\debug-commands.txt"
} finally {
    if($old){Set-ItemProperty $key -Name HostProcessDbgBreakOnDriverLoad -Value $old.HostProcessDbgBreakOnDriverLoad}
    else {Remove-ItemProperty $key -Name HostProcessDbgBreakOnDriverLoad -ErrorAction SilentlyContinue}
}
