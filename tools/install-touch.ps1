#Requires -RunAsAdministrator
param([string]$PackageDirectory,[string]$ReportDirectory)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot -Parent
$package=if($PackageDirectory){$PackageDirectory}elseif(Test-Path (Join-Path $root 'touch-driver')){Join-Path $root 'touch-driver'}else{Join-Path $root 'out\package\touch'}
$reports=if($ReportDirectory){$ReportDirectory}else{Join-Path $env:LOCALAPPDATA 'addiDisplay'}
$hardwareId='Root\ADDI_TOUCH'
. (Join-Path $PSScriptRoot 'root-device.ps1')
function Get-TouchDevnode {
    Get-PnpDevice | Where-Object InstanceId -Like 'ROOT\HIDCLASS\*' | Where-Object {
        (Get-PnpDeviceProperty -InstanceId $_.InstanceId -KeyName DEVPKEY_Device_HardwareIds -ErrorAction SilentlyContinue).Data -contains $hardwareId
    }
}
New-Item -ItemType Directory -Force $reports | Out-Null
Start-Transcript -Path (Join-Path $reports 'touch-install.log') -Force
try {
    $signing=Get-Content (Join-Path $package 'signing.json') | ConvertFrom-Json
    $cer=Join-Path $package 'addiDisplay.cer'
    $certificate=[System.Security.Cryptography.X509Certificates.X509Certificate2]::new($cer)
    if($certificate.Thumbprint -ne $signing.thumbprint -or $certificate.Subject -ne 'CN=addiDisplay Development'){throw 'Unexpected touch signing certificate'}
    $devices=@(Get-TouchDevnode)
    if($devices.Count -gt 1){throw 'Multiple addiDisplay touch devices exist'}
    Import-Certificate -FilePath $cer -CertStoreLocation Cert:\LocalMachine\Root | Out-Null
    Import-Certificate -FilePath $cer -CertStoreLocation Cert:\LocalMachine\TrustedPublisher | Out-Null
    if($devices.Count -eq 0){New-AddiRootDevice '745a17a0-74d3-11d0-b6fe-00a0c90f57da' 'HIDClass' 'addiDisplay Virtual Touchscreen' $hardwareId}
    pnputil /add-driver (Join-Path $package 'AddiTouch.inf') /install
    $result=$LASTEXITCODE
    $device=Get-TouchDevnode
    if(-not $device){throw 'The addiDisplay touch device was not registered'}
    $receipt=[pscustomobject]@{
        instanceId=$device.InstanceId;status=$device.Status
        problemCode=(Get-PnpDeviceProperty -InstanceId $device.InstanceId -KeyName DEVPKEY_Device_ProblemCode).Data
        driverInf=(Get-PnpDeviceProperty -InstanceId $device.InstanceId -KeyName DEVPKEY_Device_DriverInfPath -ErrorAction SilentlyContinue).Data
    }
    $receipt | ConvertTo-Json | Set-Content -Encoding UTF8 (Join-Path $reports 'touch-install.json')
    $receipt | Format-List
    if($receipt.problemCode -eq 52){
        Write-Host 'Windows blocked the native touch driver signature (Code 52). See the touch test guide.'
        exit 52
    }
    if($result -ne 0 -and $result -ne 3010){throw "Touch driver installation failed: $result"}
    if($result -eq 3010){throw 'Windows requires a restart before it can start the touch driver'}
    if($receipt.problemCode -ne 0){throw "Touch driver did not start (PnP problem $($receipt.problemCode)). Use a Windows test system configured to load development-signed kernel drivers."}
} finally {Stop-Transcript}
