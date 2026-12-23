param([switch]$SkipNativeBuild,[switch]$SkipAndroidBuild,[switch]$ReuseDriverPackages,[string]$DestinationDirectory,[string]$ArchivePath,
      [ValidatePattern('^[0-9a-f]{40}$')][string]$SourceRevision,[switch]$Stable)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot -Parent
if(-not $SkipNativeBuild){& (Join-Path $PSScriptRoot 'build-windows.ps1')}
if(-not $SkipAndroidBuild){& (Join-Path $PSScriptRoot 'build-android.ps1') -Release:$Stable}
$env:DOTNET_CLI_HOME=Join-Path $root '.tools\dotnet'
$env:NUGET_PACKAGES=Join-Path $root '.tools\nuget'
$env:DOTNET_CLI_TELEMETRY_OPTOUT='1'
$env:DOTNET_GENERATE_ASPNET_CERTIFICATE='false'
$destination=if($DestinationDirectory){[System.IO.Path]::GetFullPath($DestinationDirectory)}else{Join-Path $root 'out\app\addiDisplay'}
# Older development builds left local notes and reports in the publish directory.
$localFiles = Get-ChildItem -LiteralPath $destination -Force -ErrorAction SilentlyContinue |
    Where-Object { $_.Name -match '^(docs|AGENTS\.md|PROGRESS\.md|(?:.*-)?plans?\.md|androidRedesign\.md)$' }
if ($localFiles) {
    if ($DestinationDirectory) { throw 'The destination contains local documentation. Choose a clean output directory.' }
    $backup = Join-Path $root ('out\app\previous-' + [Guid]::NewGuid().ToString('N'))
    Write-Output "Preserving the legacy build with local documentation in $backup"
    Move-Item -LiteralPath $destination -Destination $backup
}
New-Item -ItemType Directory -Force $destination | Out-Null
$publishArguments = @('publish', (Join-Path $root 'windows\server\AddiDisplay.Server.csproj'), '-c', 'Release',
                      '-o', $destination, '--nologo', '--self-contained', 'false')
if ($SourceRevision) { $publishArguments += "-p:SourceRevisionId=$SourceRevision" }
if ($Stable) { $publishArguments += @('-p:DebugType=None', '-p:DebugSymbols=false') }
dotnet @publishArguments
if($LASTEXITCODE -ne 0){throw 'Windows app build failed'}
if(-not $ReuseDriverPackages){
    & (Join-Path $PSScriptRoot 'package-display.ps1')
    & (Join-Path $PSScriptRoot 'package-usb.ps1')
    & (Join-Path $PSScriptRoot 'package-touch.ps1')
}
Copy-Item -LiteralPath (Join-Path $root 'out\build\Release\addi-host.exe') -Destination $destination
$variant=if($Stable){'release'}else{'debug'}
Copy-Item -LiteralPath (Join-Path $root "android\app\build\outputs\apk\$variant\app-$variant.apk") -Destination (Join-Path $destination 'addiDisplay.apk')
$selfTest=Start-Process -FilePath (Join-Path $destination 'addiDisplay.exe') -ArgumentList '--self-test' -WindowStyle Hidden -Wait -PassThru
if($selfTest.ExitCode -ne 0){throw 'Controller self-test failed'}
$report=Join-Path $destination 'self-test.json'
$controller=Get-Content -LiteralPath $report -Raw | ConvertFrom-Json
New-Item -ItemType Directory -Force (Join-Path $root 'out\reports') | Out-Null
Move-Item -LiteralPath $report -Destination (Join-Path $root 'out\reports\package-self-test.json') -Force
$packageInfo=& "$PSScriptRoot\get-android-package.ps1" -Apk (Join-Path $destination 'addiDisplay.apk') -Stable:$Stable
$androidCode=$packageInfo.VersionCode
$androidVersion=$packageInfo.Version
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
if($Stable){
    & "$PSScriptRoot\sign-windows.ps1" -Files @("$destination\addiDisplay.exe", "$destination\addiDisplay.dll",
        "$destination\addi-host.exe", "$toolDir\addi-touch-check.exe")
}
foreach($file in @('LICENSE','NOTICE','README.md')){Copy-Item -LiteralPath (Join-Path $root $file) -Destination $destination}
Copy-Item -LiteralPath (Join-Path $root 'LICENSES') -Destination $destination -Recurse -Force
Copy-Item -LiteralPath (Join-Path $root 'image') -Destination $destination -Recurse -Force
$linux=Join-Path $destination 'linux'
New-Item -ItemType Directory -Force $linux | Out-Null
Copy-Item -LiteralPath (Join-Path $root 'linux\README.md') -Destination $linux
$windowsVersion=([xml](Get-Content -LiteralPath (Join-Path $root 'windows\server\AddiDisplay.Server.csproj') -Raw)).Project.PropertyGroup.Version
$manifest=@{version=$windowsVersion;androidVersion=$androidVersion;androidVersionCode=$androidCode;displayDriverVersion='0.2.1.0';usbDriverVersion='0.3.3';touchDriverVersion='0.1.1';built=(Get-Date).ToString('o');files=@(Get-ChildItem $destination -File -Recurse | Where-Object {$_.Name -ne 'manifest.json'} | ForEach-Object {@{path=$_.FullName.Substring($destination.Length+1);sha256=(Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash}})}
if ($SourceRevision) { $manifest.sourceRevision = $SourceRevision }
$manifest | ConvertTo-Json -Depth 4 | Set-Content -Encoding UTF8 (Join-Path $destination 'manifest.json')
$archive=if($ArchivePath){[System.IO.Path]::GetFullPath($ArchivePath)}else{Join-Path $root "out\app\addiDisplay-$($manifest.version)-win-x64.zip"}
New-Item -ItemType Directory -Force (Split-Path $archive -Parent) | Out-Null
Compress-Archive -LiteralPath $destination -DestinationPath $archive -Force
Write-Output "Windows app: $destination\addiDisplay.exe"
Write-Output "Android app: $destination\addiDisplay.apk"
Write-Output "Windows archive: $archive"
