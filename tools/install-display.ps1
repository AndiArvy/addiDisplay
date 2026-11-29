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
        . (Join-Path $PSScriptRoot 'root-device.ps1')
        New-AddiRootDevice '4d36e968-e325-11ce-bfc1-08002be10318' 'Display' 'addiDisplay Virtual Monitor' 'Root\ADDI_DISPLAY'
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
