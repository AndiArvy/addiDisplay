#Requires -RunAsAdministrator
param([string]$ReceiptPath=(Join-Path $env:LOCALAPPDATA 'addiDisplay\touch-install.json'))
$ErrorActionPreference='Stop'
$receipt=Get-Content -LiteralPath $ReceiptPath | ConvertFrom-Json
$device=Get-PnpDevice -InstanceId $receipt.instanceId -ErrorAction SilentlyContinue
if($device){
    $ids=(Get-PnpDeviceProperty -InstanceId $device.InstanceId -KeyName DEVPKEY_Device_HardwareIds).Data
    if($ids -notcontains 'Root\ADDI_TOUCH'){throw 'Refusing to remove an unrelated device'}
    pnputil /remove-device $device.InstanceId
    if($LASTEXITCODE -ne 0){throw 'Touch device removal failed'}
}
if($receipt.driverInf -match '^oem\d+\.inf$'){
    $driver=Get-WindowsDriver -Online -Driver $receipt.driverInf
    if($driver.ProviderName -ne 'addiDisplay' -or (Split-Path $driver.OriginalFileName -Leaf) -ne 'AddiTouch.inf'){
        throw 'Refusing to remove an unrelated driver package'
    }
    pnputil /delete-driver $receipt.driverInf
    if($LASTEXITCODE -ne 0){throw 'Touch driver package removal failed'}
}
