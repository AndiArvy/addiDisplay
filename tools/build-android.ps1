param([string]$JavaHome = $env:JAVA_HOME,[switch]$BuildTests)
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
if($BuildTests){$tasks+='assembleDebugAndroidTest'}
& $gradle -p (Join-Path $root 'android') --console=plain @tasks
if ($LASTEXITCODE -ne 0) { throw "Android build failed ($LASTEXITCODE)" }
