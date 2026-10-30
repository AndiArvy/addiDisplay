#Requires -RunAsAdministrator
param([string]$ReceiptPath,[string]$ReportDirectory)
$ErrorActionPreference='Stop'
if(-not $ReportDirectory){$ReportDirectory=Join-Path (Split-Path $PSScriptRoot -Parent) 'out\reports'}
New-Item -ItemType Directory -Force $ReportDirectory | Out-Null
Start-Transcript -Path (Join-Path $ReportDirectory 'usb-uninstall.log') -Force
try {
if(-not $ReceiptPath){$ReceiptPath=Join-Path $ReportDirectory 'usb-install.json'}
# Discover only this project's signed package, including when setup was performed
# by another copy of the app. A receipt alone must never authorize driver removal.
$names=@(Get-ChildItem -LiteralPath (Join-Path $env:WINDIR 'INF') -Filter 'oem*.inf' | Where-Object {
    $content=Get-Content -Raw -LiteralPath $_.FullName
    $content -match '7158D5E5-CFE3-4D7A-9D29-239166E865B4' -and $content -match 'addiDisplay USB'
} | ForEach-Object {$_.Name})
foreach($name in $names){
    if($name -notmatch '^oem\d+\.inf$'){throw 'Unexpected USB receipt INF name'}
    $path=Join-Path $env:WINDIR "INF\$name"
    $text=Get-Content -Raw -LiteralPath $path
    if($text -notmatch '7158D5E5-CFE3-4D7A-9D29-239166E865B4' -or $text -notmatch 'addiDisplay USB'){
        throw "Refusing to remove an unrelated driver: $name"
    }
    pnputil /delete-driver $name /uninstall
    if($LASTEXITCODE -ne 0 -and $LASTEXITCODE -ne 3010){throw "Could not remove the project USB package: $LASTEXITCODE"}
}
pnputil /scan-devices
if($LASTEXITCODE -ne 0){throw "USB rescan failed: $LASTEXITCODE"}
[pscustomobject]@{version='0.3.0';removedInf=$names;disabled=(Get-Date).ToString('o');reconnectRequired=$true} |
    ConvertTo-Json -Depth 4 | Set-Content -Encoding UTF8 (Join-Path $ReportDirectory 'usb-uninstall.json')
Write-Output 'Project USB binding removed. Unplug/replug the tablet to leave accessory mode and restore normal USB functions.'
}finally{Stop-Transcript}
