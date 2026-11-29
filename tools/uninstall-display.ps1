#Requires -RunAsAdministrator
param([switch]$RemoveCertificate,[string]$ReceiptPath)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot -Parent
$receiptPath=if($ReceiptPath){$ReceiptPath}elseif(Test-Path (Join-Path $root 'driver')){Join-Path $env:LOCALAPPDATA 'addiDisplay\display-install.json'}else{Join-Path $root 'out\reports\display-install.json'}
if(-not(Test-Path $receiptPath)){throw 'Installation receipt missing; inspect devices before removal'}
$receipts=@(Get-Content $receiptPath | ConvertFrom-Json)
foreach($receipt in $receipts){
    $device=Get-PnpDevice -InstanceId $receipt.instanceId -ErrorAction SilentlyContinue
    if($device){
        $ids=(Get-PnpDeviceProperty -InstanceId $device.InstanceId -KeyName DEVPKEY_Device_HardwareIds).Data
        if($ids -notcontains 'Root\ADDI_DISPLAY'){throw 'Refusing to remove unrelated device'}
        pnputil /remove-device $device.InstanceId
        if($LASTEXITCODE -ne 0){throw 'Device removal failed'}
    }
    if($receipt.driverInf -match '^oem\d+\.inf$'){
        $driver=Get-WindowsDriver -Online -Driver $receipt.driverInf
        if($driver.ProviderName -ne 'addiDisplay'){throw 'Refusing to remove unrelated driver package'}
        pnputil /delete-driver $receipt.driverInf
        if($LASTEXITCODE -ne 0){throw 'Driver package removal failed'}
    }
    if($RemoveCertificate){
        foreach($store in @('Root','TrustedPublisher')){
            $path="Cert:\LocalMachine\$store\$($receipt.certificate)"
            $cert=Get-Item -LiteralPath $path -ErrorAction SilentlyContinue
            if($cert -and $cert.Subject -eq 'CN=addiDisplay Development'){Remove-Item -LiteralPath $path}
        }
    }
}
