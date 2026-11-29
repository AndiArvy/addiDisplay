#Requires -RunAsAdministrator
$ErrorActionPreference='Continue'
$root=Split-Path $PSScriptRoot -Parent
$report=Join-Path $root 'out\reports\driver-diagnostics.txt'
'addiDisplay diagnostics' | Set-Content $report
foreach($name in @('Microsoft-Windows-CodeIntegrity/Operational','Microsoft-Windows-DriverFrameworks-UserMode/Operational','System','Application')){
    "LOG: $name" | Add-Content $report
    Get-WinEvent -LogName $name -MaxEvents 150 -ErrorAction Continue | Where-Object { $_.Message -match 'AddiDisplay|ROOT\\DISPLAY\\0002|WUDF|UMDF' } | Select-Object TimeCreated,Id,ProviderName,Message | Format-List | Out-String -Width 240 | Add-Content $report
}
pnputil /enum-devices /instanceid 'ROOT\DISPLAY\0002' /properties /drivers | Add-Content $report
bcdedit /enum | Add-Content $report
Confirm-SecureBootUEFI | Add-Content $report
Get-Content C:\Windows\INF\setupapi.dev.log -Tail 300 | Select-String 'AddiDisplay|!!!|sig:|sto:' | Out-String -Width 240 | Add-Content $report
