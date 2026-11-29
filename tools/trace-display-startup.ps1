#Requires -RunAsAdministrator
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot -Parent
$report=Join-Path $root 'out\reports\startup-trace'
$log='Microsoft-Windows-DriverFrameworks-UserMode/Operational'
$enabled=(Get-WinEvent -ListLog $log).IsEnabled
try {
    wevtutil sl $log /e:true
    logman start addiDisplayStartup -ets -o "$report.etl" -p Microsoft-Windows-DriverFrameworks-UserMode 0xffffffffffffffff 5 -p Microsoft-Windows-Kernel-PnP 0xffffffffffffffff 5 -p Microsoft-Windows-CodeIntegrity 0xffffffffffffffff 5
    pnputil /restart-device 'ROOT\DISPLAY\0002' | Set-Content "$report.txt"
    Start-Sleep -Seconds 4
    logman stop addiDisplayStartup -ets
    tracerpt "$report.etl" -o "$report.xml" -of XML -y
    Get-WinEvent -LogName $log -MaxEvents 80 -ErrorAction Continue | Format-List TimeCreated,Id,Message | Out-String -Width 250 | Add-Content "$report.txt"
    Get-WinEvent -LogName 'Microsoft-Windows-CodeIntegrity/Operational' -MaxEvents 30 | Format-List TimeCreated,Id,Message | Out-String -Width 250 | Add-Content "$report.txt"
} finally {if(-not $enabled){wevtutil sl $log /e:false}}
