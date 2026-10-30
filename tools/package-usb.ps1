param()
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot -Parent
$package=Join-Path $root 'out\package\usb'
$kit='C:\Program Files (x86)\Windows Kits\10'
New-Item -ItemType Directory -Force $package | Out-Null
Copy-Item -LiteralPath (Join-Path $root 'windows\usb\AddiUsb.inf') -Destination $package -Force
& "$kit\Tools\10.0.26100.0\x64\infverif.exe" /w (Join-Path $package 'AddiUsb.inf')
if($LASTEXITCODE -ne 0){throw 'USB INF validation failed'}
& "$kit\bin\10.0.26100.0\x86\Inf2Cat.exe" "/driver:$package" /os:10_GE_X64 /uselocaltime
if($LASTEXITCODE -ne 0){throw 'USB catalog generation failed'}
$cert=Get-ChildItem Cert:\CurrentUser\My | Where-Object {$_.Subject -eq 'CN=addiDisplay Development' -and $_.HasPrivateKey -and $_.NotAfter -gt (Get-Date).AddDays(7)} | Select-Object -First 1
if(-not $cert){throw 'Existing addiDisplay development signing certificate is required; no new trust is created by this script'}
Export-Certificate -Cert $cert -FilePath (Join-Path $package 'addiDisplay.cer') | Out-Null
& "$kit\bin\10.0.26100.0\x64\signtool.exe" sign /fd SHA256 /sha1 $cert.Thumbprint /s My (Join-Path $package 'AddiUsb.cat')
if($LASTEXITCODE -ne 0){throw 'USB catalog signing failed'}
[pscustomobject]@{thumbprint=$cert.Thumbprint;subject=$cert.Subject;package=$package;built=(Get-Date).ToString('o')} | ConvertTo-Json | Set-Content -Encoding UTF8 (Join-Path $package 'signing.json')
Write-Output "Prepared direct USB package: $package"
