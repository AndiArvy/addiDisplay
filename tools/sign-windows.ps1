param([Parameter(Mandatory)][string[]]$Files)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$thumbprint = (Get-Content "$root\out\package\display\signing.json" -Raw | ConvertFrom-Json).thumbprint
if ($thumbprint -notmatch '^[a-f0-9]{40}$') { throw 'Missing driver signing identity' }
$cert = Get-Item -LiteralPath "Cert:\CurrentUser\My\$thumbprint"
if (!$cert.HasPrivateKey -or $cert.Subject -ne 'CN=addiDisplay Development' -or $cert.NotAfter -le (Get-Date)) {
    throw 'The addiDisplay development certificate is unavailable or expired.'
}
$tool = "${env:ProgramFiles(x86)}\Windows Kits\10\bin\10.0.26100.0\x64\signtool.exe"
& $tool sign /fd SHA256 /sha1 $thumbprint /s My /tr http://timestamp.digicert.com /td SHA256 @Files
if ($LASTEXITCODE) { throw 'Authenticode signing or timestamping failed' }
foreach ($file in $Files) {
    $signature = Get-AuthenticodeSignature -LiteralPath $file
    if ($signature.Status -ne 'Valid' -or $signature.SignerCertificate.Thumbprint -ne $thumbprint -or
        !$signature.TimeStamperCertificate) { throw "Check the signature and timestamp of $file" }
}
