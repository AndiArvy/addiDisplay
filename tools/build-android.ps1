param([string]$JavaHome = $env:JAVA_HOME,[switch]$BuildTests,[switch]$Release)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
if (-not $JavaHome) { $JavaHome = 'C:\Program Files\Zulu\zulu-17' }
$env:JAVA_HOME = $JavaHome
$env:ANDROID_HOME = Join-Path $root '.tools\android-sdk'
$env:ANDROID_USER_HOME = Join-Path $root '.tools\android-user'
$env:GRADLE_USER_HOME = Join-Path $root '.tools\gradle-cache'
$gradle = Join-Path $root '.tools\gradle-8.11.1\bin\gradle.bat'
if (-not (Test-Path $gradle)) { throw 'Run python tools/bootstrap.py first.' }
$tasks=@('assembleDebug')
if($Release){$tasks=@('assembleRelease')}
if($BuildTests){$tasks+='assembleDebugAndroidTest'}
& $gradle -p (Join-Path $root 'android') --console=plain @tasks
if ($LASTEXITCODE -ne 0) { throw "Android build failed ($LASTEXITCODE)" }
if ($Release) {
    $output = Join-Path $root 'android\app\build\outputs\apk\release'
    $keys = Join-Path $env:LOCALAPPDATA 'addiDisplaySigning'
    $password = Get-Content -LiteralPath "$keys\android-release.dpapi" | ConvertTo-SecureString
    try {
        $env:ADDI_APK_PASSWORD = [System.Net.NetworkCredential]::new('', $password).Password
        & "$env:ANDROID_HOME\build-tools\35.0.0\apksigner.bat" sign --ks "$keys\android-release.p12" `
            --ks-key-alias addidisplay --ks-pass env:ADDI_APK_PASSWORD --v4-signing-enabled false `
            --out "$output\app-release.apk" "$output\app-release-unsigned.apk"
        if ($LASTEXITCODE) { throw 'Android release signing failed' }
    } finally {
        $env:ADDI_APK_PASSWORD = $null
        $password.Dispose()
    }
}
