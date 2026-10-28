#Requires -RunAsAdministrator
param()
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot -Parent
$package=Join-Path $root 'out\package\display'
$log=Join-Path $root 'out\reports\display-install.log'
Start-Transcript -Path $log -Force
try {
    $signing=Get-Content (Join-Path $package 'signing.json') | ConvertFrom-Json
    $certificate=New-Object System.Security.Cryptography.X509Certificates.X509Certificate2((Join-Path $package 'addiDisplay.cer'))
    if($certificate.Thumbprint -ne $signing.thumbprint -or $certificate.Subject -ne 'CN=addiDisplay Development'){throw 'Unexpected signing certificate'}
    Import-Certificate -FilePath (Join-Path $package 'addiDisplay.cer') -CertStoreLocation Cert:\LocalMachine\Root | Out-Null
    Import-Certificate -FilePath (Join-Path $package 'addiDisplay.cer') -CertStoreLocation Cert:\LocalMachine\TrustedPublisher | Out-Null
    $devcon='C:\Program Files (x86)\Windows Kits\10\Tools\10.0.26100.0\x64\devcon.exe'
    $existing=@(Get-PnpDevice -Class Display | Where-Object {
        $ids=(Get-PnpDeviceProperty -InstanceId $_.InstanceId -KeyName DEVPKEY_Device_HardwareIds -ErrorAction SilentlyContinue).Data
        $ids -contains 'Root\ADDI_DISPLAY'
    })
    if($existing.Count -gt 1){throw 'Multiple addiDisplay devices exist; inspect before installing'}
    if($existing.Count -eq 1){& $devcon update (Join-Path $package 'AddiDisplay.inf') 'Root\ADDI_DISPLAY'}
    else {& $devcon install (Join-Path $package 'AddiDisplay.inf') 'Root\ADDI_DISPLAY'}
    $result=$LASTEXITCODE
    if($result -gt 1){throw "Display driver installation failed: $result"}
    $devices=@(Get-PnpDevice -Class Display | Where-Object {
        (Get-PnpDeviceProperty -InstanceId $_.InstanceId -KeyName DEVPKEY_Device_HardwareIds -ErrorAction SilentlyContinue).Data -contains 'Root\ADDI_DISPLAY'
    })
    $receipt=@($devices | ForEach-Object { [pscustomobject]@{
        instanceId=$_.InstanceId;status=$_.Status
        problemCode=(Get-PnpDeviceProperty -InstanceId $_.InstanceId -KeyName DEVPKEY_Device_ProblemCode).Data
        driverInf=(Get-PnpDeviceProperty -InstanceId $_.InstanceId -KeyName DEVPKEY_Device_DriverInfPath).Data
        certificate=$signing.thumbprint
    }})
    $receipt | ConvertTo-Json | Set-Content -Encoding UTF8 (Join-Path $root 'out\reports\display-install.json')
    $receipt | Format-List
} finally { Stop-Transcript }
