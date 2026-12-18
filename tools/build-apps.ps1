param([switch]$SkipNativeBuild,[switch]$SkipAndroidBuild,[switch]$ReuseDriverPackages,[string]$DestinationDirectory,[string]$ArchivePath,
      [ValidatePattern('^[0-9a-f]{40}$')][string]$SourceRevision)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot -Parent
if(-not $SkipNativeBuild){& (Join-Path $PSScriptRoot 'build-windows.ps1')}
if(-not $SkipAndroidBuild){& (Join-Path $PSScriptRoot 'build-android.ps1')}
$env:DOTNET_CLI_HOME=Join-Path $root '.tools\dotnet'
$env:NUGET_PACKAGES=Join-Path $root '.tools\nuget'
$env:DOTNET_CLI_TELEMETRY_OPTOUT='1'
$env:DOTNET_GENERATE_ASPNET_CERTIFICATE='false'
$destination=if($DestinationDirectory){[System.IO.Path]::GetFullPath($DestinationDirectory)}else{Join-Path $root 'out\app\addiDisplay'}
New-Item -ItemType Directory -Force $destination | Out-Null
$publishArguments = @('publish', (Join-Path $root 'windows\server\AddiDisplay.Server.csproj'), '-c', 'Release',
                      '-o', $destination, '--nologo', '--self-contained', 'false')
if ($SourceRevision) { $publishArguments += "-p:SourceRevisionId=$SourceRevision" }
dotnet @publishArguments
if($LASTEXITCODE -ne 0){throw 'Windows app build failed'}
if(-not $ReuseDriverPackages){
    & (Join-Path $PSScriptRoot 'package-display.ps1')
    & (Join-Path $PSScriptRoot 'package-usb.ps1')
    & (Join-Path $PSScriptRoot 'package-touch.ps1')
}
Copy-Item -LiteralPath (Join-Path $root 'out\build\Release\addi-host.exe') -Destination $destination
Copy-Item -LiteralPath (Join-Path $root 'android\app\build\outputs\apk\debug\app-debug.apk') -Destination (Join-Path $destination 'addiDisplay.apk')
$selfTest=Start-Process -FilePath (Join-Path $destination 'addiDisplay.exe') -ArgumentList '--self-test' -WindowStyle Hidden -Wait -PassThru
if($selfTest.ExitCode -ne 0){throw 'Controller self-test failed'}
$report=Join-Path $destination 'self-test.json'
$controller=Get-Content -LiteralPath $report -Raw | ConvertFrom-Json
New-Item -ItemType Directory -Force (Join-Path $root 'out\reports') | Out-Null
Move-Item -LiteralPath $report -Destination (Join-Path $root 'out\reports\package-self-test.json') -Force
$packageInfo=& (Join-Path $root '.tools\android-sdk\build-tools\35.0.0\aapt.exe') dump badging (Join-Path $destination 'addiDisplay.apk')
if($LASTEXITCODE -or $packageInfo[0] -notmatch "^package: name='dev\.addidisplay' versionCode='(\d+)' versionName='([^']+)'"){throw 'Cannot read Android APK metadata'}
$androidCode=[int]$Matches[1]
$androidVersion=$Matches[2]
if(!$controller.passed -or $controller.androidVersionCode -ne $androidCode -or $controller.androidVersion -ne $androidVersion){
    throw 'Controller ADB version does not match the bundled APK'
}
$driver=Join-Path $destination 'driver';$toolDir=Join-Path $destination 'tools';$usbDriver=Join-Path $destination 'usb-driver'
$touchDriver=Join-Path $destination 'touch-driver'
New-Item -ItemType Directory -Force $driver,$toolDir,$usbDriver,$touchDriver | Out-Null
foreach($file in @('AddiDisplay.dll','AddiDisplay.inf','AddiDisplay.cat','addiDisplay.cer','signing.json')){
    Copy-Item -LiteralPath (Join-Path $root "out\package\display\$file") -Destination $driver
}
foreach($file in @('AddiUsb.inf','AddiUsb.cat','addiDisplay.cer','signing.json')){Copy-Item -LiteralPath (Join-Path $root "out\package\usb\$file") -Destination $usbDriver}
foreach($file in @('AddiTouch.sys','AddiTouch.inf','AddiTouch.cat','addiDisplay.cer','signing.json')){Copy-Item -LiteralPath (Join-Path $root "out\package\touch\$file") -Destination $touchDriver}
foreach($file in @('remove-app.ps1','install-display.ps1','uninstall-display.ps1','root-device.ps1','install-touch.ps1','uninstall-touch.ps1','install-usb.ps1','uninstall-usb.ps1','usb-driver-models.ps1','install-wifi-firewall.ps1')){Copy-Item -LiteralPath (Join-Path $PSScriptRoot $file) -Destination $toolDir}
Copy-Item -LiteralPath (Join-Path $root 'out\build\Release\addi-touch-check.exe') -Destination $toolDir
foreach($file in @('LICENSE','README.md')){Copy-Item -LiteralPath (Join-Path $root $file) -Destination $destination}
Copy-Item -LiteralPath (Join-Path $root 'LICENSES') -Destination $destination -Recurse -Force
Copy-Item -LiteralPath (Join-Path $root 'image') -Destination $destination -Recurse -Force
$docs=Join-Path $destination 'docs';$reports=Join-Path $docs 'reports'
New-Item -ItemType Directory -Force $docs,$reports | Out-Null
foreach($file in @('linux-usb.md','protocol.md','driver-status.md','testing-summary-2026-10-30.md','120-fps-optimization-2026-10-30.md','usb-accessory-2026-10-30.md','android-profile-fix-2026-10-30.md','ui-refresh-2026-10-30.md','stutter-investigation-2026-10-30.md','presentation-pacing-2026-10-30.md','image-quality-2026-10-30.md')){Copy-Item -LiteralPath (Join-Path $root "docs\$file") -Destination $docs}
Copy-Item -LiteralPath (Join-Path $root 'docs\native-touch-testing.md') -Destination $docs
Copy-Item -LiteralPath (Join-Path $root 'docs\usb-performance.md') -Destination $docs
Copy-Item -LiteralPath (Join-Path $root 'docs\releasing.md') -Destination $docs
Copy-Item -LiteralPath (Join-Path $root 'docs\releases') -Destination $docs -Recurse -Force
Copy-Item -LiteralPath (Join-Path $root 'docs\images') -Destination $docs -Recurse -Force
Copy-Item -LiteralPath (Join-Path $root 'docs\usb-vivo-2026-11-19.md') -Destination $docs
Copy-Item -LiteralPath (Join-Path $root 'docs\reports\usb-vivo-2026-11-19.json') -Destination $reports
Copy-Item -LiteralPath (Join-Path $root 'docs\wifi-0.7.0.md') -Destination $docs
Copy-Item -LiteralPath (Join-Path $root 'docs\reports\wifi-0.7.0.json') -Destination $reports
Copy-Item -LiteralPath (Join-Path $root 'docs\wifi-repair-2026-11-19.md') -Destination $docs
Copy-Item -LiteralPath (Join-Path $root 'docs\reports\wifi-repair-2026-11-19.json') -Destination $reports
Copy-Item -LiteralPath (Join-Path $root 'docs\wifi-performance-2026-11-19.md') -Destination $docs
Copy-Item -LiteralPath (Join-Path $root 'docs\reports\wifi-performance-2026-11-19.json') -Destination $reports
Copy-Item -LiteralPath (Join-Path $root 'docs\third-party') -Destination $docs -Recurse -Force
Copy-Item -LiteralPath (Join-Path $root 'docs\reports\app-modes-0.2.0.json') -Destination $reports
Copy-Item -LiteralPath (Join-Path $root 'docs\reports\capture-fps-2026-10-30.json') -Destination $reports
Copy-Item -LiteralPath (Join-Path $root 'docs\reports\capture-host-samples-2026-10-30.log') -Destination $reports
Copy-Item -LiteralPath (Join-Path $root 'docs\reports\fps120-optimization-2026-10-30.json') -Destination $reports
Copy-Item -LiteralPath (Join-Path $root 'docs\reports\fps120-host-samples-2026-10-30.log') -Destination $reports
foreach($file in @('usb-accessory-2026-10-30.json','usb-accessory-host-2026-10-30.log')){Copy-Item -LiteralPath (Join-Path $root "docs\reports\$file") -Destination $reports}
foreach($file in @('android-profile-fix-2026-10-30.json','android-profile-host-2026-10-30.log','android-profile-connection-events-2026-10-30.log')){Copy-Item -LiteralPath (Join-Path $root "docs\reports\$file") -Destination $reports}
Copy-Item -LiteralPath (Join-Path $root 'docs\reports\presentation-pacing-2026-10-30.json') -Destination $reports
Copy-Item -LiteralPath (Join-Path $root 'docs\reports\image-quality-2026-10-30.json') -Destination $reports
Copy-Item -LiteralPath (Join-Path $root 'docs\reports\usb-cable-2026-10-30.json') -Destination $reports
$windowsVersion=([xml](Get-Content -LiteralPath (Join-Path $root 'windows\server\AddiDisplay.Server.csproj') -Raw)).Project.PropertyGroup.Version
$manifest=@{version=$windowsVersion;androidVersion=$androidVersion;androidVersionCode=$androidCode;usbDriverVersion='0.3.3';touchDriverVersion='0.1.1';built=(Get-Date).ToString('o');files=@(Get-ChildItem $destination -File -Recurse | Where-Object {$_.Name -ne 'manifest.json'} | ForEach-Object {@{path=$_.FullName.Substring($destination.Length+1);sha256=(Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash}})}
if ($SourceRevision) { $manifest.sourceRevision = $SourceRevision }
$manifest | ConvertTo-Json -Depth 4 | Set-Content -Encoding UTF8 (Join-Path $destination 'manifest.json')
$archive=if($ArchivePath){[System.IO.Path]::GetFullPath($ArchivePath)}else{Join-Path $root "out\app\addiDisplay-$($manifest.version)-win-x64.zip"}
New-Item -ItemType Directory -Force (Split-Path $archive -Parent) | Out-Null
Compress-Archive -LiteralPath $destination -DestinationPath $archive -Force
Write-Output "Windows app: $destination\addiDisplay.exe"
Write-Output "Android app: $destination\addiDisplay.apk"
Write-Output "Development archive: $archive"
