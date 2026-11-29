$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot -Parent
. (Join-Path $root 'tools\usb-driver-models.ps1')
$ids=@(Get-AddiUsbHardwareIds -InfText (Get-Content -Raw (Join-Path $root 'windows\usb\AddiUsb.inf')))
$checks=0
function Check([bool]$value,[string]$message){if(-not $value){throw $message};$script:checks++}
foreach($id in @('USB\VID_2717&PID_FF48&MI_00','USB\VID_2717&PID_FF40','USB\VID_2717&PID_FF40&MI_00','USB\VID_2D95&PID_6002','USB\VID_2D95&PID_6003&MI_00','USB\VID_18D1&PID_2D00','USB\VID_18D1&PID_2D01&MI_00')){
    Check (Test-AddiUsbInstance -InstanceId ($id+'\device') -HardwareIds $ids) "Missing reviewed model: $id"
}
foreach($id in @('USB\VID_2D95&PID_6002&MI_01','USB\VID_2D95&PID_6003','USB\VID_2D95&PID_6003&MI_01','USB\VID_2717&PID_FF48&MI_01','USB\VID_18D1&PID_2D01&MI_01','USB\VID_2D95&PID_6004&MI_00','USB\VID_04F2&PID_B7F3&MI_00')){
    Check (-not (Test-AddiUsbInstance -InstanceId ($id+'\device') -HardwareIds $ids)) "Matched unrelated or protected interface: $id"
}
Check (Test-AddiUsbInstance -InstanceId 'usb\vid_2d95&pid_6003&mi_00\device' -HardwareIds $ids) 'USB identity matching must ignore case'
Check (-not (Test-AddiUsbInstance -InstanceId 'USB\VID_2D95&PID_6003&MI_00\device\invalid' -HardwareIds $ids)) 'Reject malformed device instances'
# Future reviewed models must work without another vendor regex in setup.
$future="[Models.NTamd64.10.0]`r`n%New%=Install,USB\VID_1234&PID_5678&MI_02`r`n[Strings]`r`n"
$futureIds=@(Get-AddiUsbHardwareIds -InfText $future)
Check (Test-AddiUsbInstance -InstanceId 'USB\VID_1234&PID_5678&MI_02\device' -HardwareIds $futureIds) 'Installer must use package models, not a separate vendor list'
try{Get-AddiUsbHardwareIds -InfText '[Models.NTamd64.10.0]';throw 'Expected rejection'}catch{Check ($_.Exception.Message -ne 'Expected rejection') 'Reject packages without exact model IDs'}
Write-Output "USB driver model checks passed: $checks"
