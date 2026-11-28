#Requires -RunAsAdministrator
param([string]$PackageDirectory,[string]$ReportDirectory)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot 'usb-driver-models.ps1')
$root=Split-Path $PSScriptRoot -Parent
$package=if($PackageDirectory){$PackageDirectory}else{Join-Path $root 'out\package\usb'}
$reports=if($ReportDirectory){$ReportDirectory}else{Join-Path $root 'out\reports'}
New-Item -ItemType Directory -Force $reports | Out-Null
Start-Transcript -Path (Join-Path $reports 'usb-install.log') -Force
try {
    $inf=Join-Path $package 'AddiUsb.inf'
    $text=Get-Content -Raw -LiteralPath $inf
    if($text -notmatch '7158D5E5-CFE3-4D7A-9D29-239166E865B4' -or $text -match 'UpperFilters|LowerFilters|ClassInstall32'){
        throw 'Unexpected USB driver package; refusing installation'
    }
    $signature=Get-AuthenticodeSignature -LiteralPath (Join-Path $package 'AddiUsb.cat')
    $signing=Get-Content -Raw (Join-Path $package 'signing.json') | ConvertFrom-Json
    if($signature.SignerCertificate.Thumbprint -ne $signing.thumbprint -or $signature.SignerCertificate.Subject -ne 'CN=addiDisplay Development'){
        throw 'USB package signature does not match the project certificate'
    }
    # Reuse the trust established for this project's display driver. No boot or
    # certificate-store changes are made here.
    if(-not (Test-Path "Cert:\LocalMachine\Root\$($signing.thumbprint)")){throw 'Project development certificate is not trusted; complete display-driver setup first'}
    $hardwareIds=@(Get-AddiUsbHardwareIds -InfText $text)
    $before=@(Get-PnpDevice -PresentOnly | Where-Object {Test-AddiUsbInstance -InstanceId $_.InstanceId -HardwareIds $hardwareIds} | ForEach-Object {
        [pscustomobject]@{instance=$_.InstanceId;name=$_.FriendlyName;originalInf=(Get-PnpDeviceProperty -InstanceId $_.InstanceId -KeyName DEVPKEY_Device_DriverInfPath).Data}
    })
    pnputil /add-driver $inf /install
    if($LASTEXITCODE -ne 0 -and $LASTEXITCODE -ne 3010){throw "USB driver installation failed: $LASTEXITCODE"}
    $devices=@(Get-PnpDevice -PresentOnly | Where-Object {Test-AddiUsbInstance -InstanceId $_.InstanceId -HardwareIds $hardwareIds} | Where-Object {
        $name=(Get-PnpDeviceProperty -InstanceId $_.InstanceId -KeyName DEVPKEY_Device_DriverInfPath).Data
        $name -match '^oem\d+\.inf$' -and (Get-Content -Raw -LiteralPath (Join-Path $env:WINDIR "INF\$name")) -match '7158D5E5-CFE3-4D7A-9D29-239166E865B4'
    })
    $oem=@($devices | ForEach-Object {(Get-PnpDeviceProperty -InstanceId $_.InstanceId -KeyName DEVPKEY_Device_DriverInfPath).Data} | Sort-Object -Unique)
    if(-not $oem.Count){throw 'USB package staged but no supported interface is bound. Select File transfer and reconnect. This package supports the reviewed POCO/Xiaomi and Vivo startup IDs; other models need a matching driver binding.'}
    [pscustomobject]@{version='0.3.3';original=$before;installedInf=$oem;instances=@($devices.InstanceId);installed=(Get-Date).ToString('o')} |
        ConvertTo-Json -Depth 5 | Set-Content -Encoding UTF8 (Join-Path $reports 'usb-install.json')
    Write-Output 'Direct USB driver installed. File transfer is replaced by the project USB startup interface until this package is removed.'
}finally{Stop-Transcript}
