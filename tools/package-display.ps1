param()
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot -Parent
$kit='C:\Program Files (x86)\Windows Kits\10'
$package=Join-Path $root 'out\package\display'
New-Item -ItemType Directory -Force $package | Out-Null
Copy-Item -LiteralPath (Join-Path $root 'out\build\Release\AddiDisplay.dll') -Destination $package
Copy-Item -LiteralPath (Join-Path $root 'windows\display\AddiDisplay.inf') -Destination $package
& "$kit\Tools\10.0.26100.0\x64\infverif.exe" /w (Join-Path $package 'AddiDisplay.inf')
if($LASTEXITCODE -ne 0){throw 'INF validation failed'}
$cert=Get-ChildItem Cert:\CurrentUser\My | Where-Object { $_.Subject -eq 'CN=addiDisplay Development' -and $_.HasPrivateKey -and $_.NotAfter -gt (Get-Date).AddDays(7) } | Select-Object -First 1
if(-not $cert){
    $cert=New-SelfSignedCertificate -Type CodeSigningCert -Subject 'CN=addiDisplay Development' -CertStoreLocation Cert:\CurrentUser\My -KeyAlgorithm RSA -KeyLength 3072 -HashAlgorithm SHA256 -NotAfter (Get-Date).AddYears(1)
}
Export-Certificate -Cert $cert -FilePath (Join-Path $package 'addiDisplay.cer') | Out-Null
$signtool="$kit\bin\10.0.26100.0\x64\signtool.exe"
& $signtool sign /fd SHA256 /sha1 $cert.Thumbprint /s My (Join-Path $package 'AddiDisplay.dll')
if($LASTEXITCODE -ne 0){throw 'Binary signing failed'}
& "$kit\bin\10.0.26100.0\x86\Inf2Cat.exe" "/driver:$package" /os:10_GE_X64 /uselocaltime
if($LASTEXITCODE -ne 0){throw 'Catalog creation failed'}
& $signtool sign /fd SHA256 /sha1 $cert.Thumbprint /s My (Join-Path $package 'AddiDisplay.cat')
if($LASTEXITCODE -ne 0){throw 'Catalog signing failed'}
[pscustomobject]@{thumbprint=$cert.Thumbprint;subject=$cert.Subject;package=$package;built=(Get-Date).ToString('o')} | ConvertTo-Json | Set-Content -Encoding UTF8 (Join-Path $package 'signing.json')
Write-Output "Validated, test-signed package ready: $package"
