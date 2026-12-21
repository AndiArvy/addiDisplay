param([Parameter(Mandatory)][string]$Apk, [switch]$Stable)
$ErrorActionPreference = 'Stop'
$tools = Join-Path (Split-Path $PSScriptRoot -Parent) '.tools\android-sdk\build-tools\35.0.0'
$info = & "$tools\aapt.exe" dump badging $Apk
if ($LASTEXITCODE -or $info[0] -notmatch "^package: name='dev\.addidisplay' versionCode='(\d+)' versionName='([^']+)'") {
    throw 'Cannot read addiDisplay APK metadata'
}
$versionCode = [int]$Matches[1]
$version = $Matches[2]
if ($Stable) {
    if ($info -contains 'application-debuggable') { throw 'Debuggable APK in stable package' }
    & "$tools\zipalign.exe" -c -P 16 4 $Apk
    if ($LASTEXITCODE) { throw 'Unaligned APK in stable package' }
}
if (!$env:JAVA_HOME) { $env:JAVA_HOME = 'C:\Program Files\Zulu\zulu-17' }
$signers = & "$tools\apksigner.bat" verify --print-certs $Apk
if ($LASTEXITCODE) { throw 'APK signature verification failed' }
if ($Stable) {
    $fingerprint = '6B541F15983284452DB89CF4A21B83969509523EB836E40281E1077CE3ED2A20'
    $digests = @($signers | Where-Object { $_ -match '^Signer #\d+ certificate SHA-256 digest:' })
    if ($digests.Count -ne 1 -or $digests[0] -ne "Signer #1 certificate SHA-256 digest: $fingerprint") {
        throw 'Unexpected Android release signing certificate'
    }
}
[pscustomobject]@{ VersionCode = $versionCode; Version = $version }
