param()
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot -Parent
$kit='C:\Program Files (x86)\Windows Kits\10'
$package=Join-Path $root 'out\package\touch'
New-Item -ItemType Directory -Force $package | Out-Null
Copy-Item -LiteralPath (Join-Path $root 'out\build\Release\AddiTouch.sys') -Destination $package
Copy-Item -LiteralPath (Join-Path $root 'windows\touch\AddiTouch.inf') -Destination $package
$inf=Join-Path $package 'AddiTouch.inf'
$binary=Join-Path $package 'AddiTouch.sys'
$catalog=Join-Path $package 'AddiTouch.cat'
& "$kit\Tools\10.0.26100.0\x64\infverif.exe" /w $inf
if($LASTEXITCODE -ne 0){throw 'Touch INF validation failed'}

$signing=Get-Content (Join-Path $root 'out\package\display\signing.json') | ConvertFrom-Json
$cert=Get-Item -LiteralPath "Cert:\CurrentUser\My\$($signing.thumbprint)"
if($cert.Subject -ne 'CN=addiDisplay Development' -or -not $cert.HasPrivateKey){throw 'Project development signing key unavailable'}
Export-Certificate -Cert $cert -FilePath (Join-Path $package 'addiDisplay.cer') | Out-Null
$signtool="$kit\bin\10.0.26100.0\x64\signtool.exe"
& $signtool sign /fd SHA256 /sha1 $cert.Thumbprint /s My $binary
if($LASTEXITCODE -ne 0){throw 'Touch binary signing failed'}
& "$kit\bin\10.0.26100.0\x86\Inf2Cat.exe" "/driver:$package" /os:10_GE_X64 /uselocaltime
if($LASTEXITCODE -ne 0){throw 'Touch catalog creation failed'}
& $signtool sign /fd SHA256 /sha1 $cert.Thumbprint /s My $catalog
if($LASTEXITCODE -ne 0){throw 'Touch catalog signing failed'}
[pscustomobject]@{thumbprint=$cert.Thumbprint;subject=$cert.Subject;version='0.1.1'} |
    ConvertTo-Json | Set-Content -Encoding UTF8 (Join-Path $package 'signing.json')
Write-Output "Validated, test-signed touch package ready: $package"
