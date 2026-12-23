param([switch]$SkipNativeBuild, [switch]$SkipAndroidBuild, [switch]$ReuseDriverPackages,
      [ValidatePattern('^[0-9a-f]{40}$')][string]$SourceRevision,[switch]$Stable, [string]$PreviousPortable)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
if ($Stable -and !$SourceRevision) { throw 'Supply the tested source revision for a stable build' }
$version = ([xml](Get-Content -LiteralPath "$root\windows\server\AddiDisplay.Server.csproj" -Raw)).Project.PropertyGroup.Version
$base = "addiDisplay-v$version"
$work = Join-Path $root ("out\candidate\" + [Guid]::NewGuid().ToString('N'))
$folder = Join-Path $work 'addiDisplay'
$release = Join-Path $work 'artifacts'
New-Item -ItemType Directory -Path $release -Force | Out-Null
$zip = Join-Path $release "$base-win-x64-Portable.zip"
$setup = Join-Path $release "$base-win-x64-Setup.exe"
$apk = Join-Path $release "$base-android.apk"
$buildOptions = @{} + $PSBoundParameters
$buildOptions.Remove('PreviousPortable')
& "$PSScriptRoot\build-apps.ps1" @buildOptions -DestinationDirectory $folder -ArchivePath $zip
Copy-Item -LiteralPath "$folder\addiDisplay.apk" -Destination $apk
$compiler = Join-Path $env:WINDIR 'Microsoft.NET\Framework64\v4.0.30319\csc.exe'
$flags = @('/nologo','/target:winexe','/platform:x64','/optimize+',"/out:$setup","/resource:$zip,portable.zip",
    "/win32icon:$root\windows\server\obj\branding\addiDisplay.ico",
    '/r:System.IO.Compression.dll','/r:System.IO.Compression.FileSystem.dll','/r:Microsoft.CSharp.dll')
& $compiler @flags "$root\windows\setup\Setup.cs"
if ($LASTEXITCODE) { throw 'Setup compilation failed' }
if ($Stable) { & "$PSScriptRoot\sign-windows.ps1" -Files $setup }
$argsTest = @('--self-test')
if ($PreviousPortable) {
    $previous = (Resolve-Path -LiteralPath $PreviousPortable).Path
    if ((Get-FileHash -LiteralPath $previous).Hash -ne 'd6d24f24c08b923605dfe4760645244afdbeef7c90f28718ec839246f0c7c1a5') {
        throw 'Expected the published v0.8.0 portable ZIP'
    }
    Write-Output 'Testing rollback and upgrade from v0.8.0 Stable'
    $argsTest += '"' + $previous + '"'
}
$test = Start-Process -FilePath $setup -ArgumentList $argsTest -WindowStyle Hidden -PassThru -Wait -RedirectStandardError "$work\setup-error.log"
if ($test.ExitCode) { throw "Setup staging, rollback or repair failed. See $work\setup-error.log" }

$extract = Join-Path $work 'extracted elsewhere'
Expand-Archive -LiteralPath $zip -DestinationPath $extract
$copy = Join-Path $extract 'addiDisplay'
$launch = Start-Process -FilePath "$copy\addiDisplay.exe" -ArgumentList '--self-test' -WindowStyle Hidden -PassThru -Wait
if ($launch.ExitCode) { throw 'Extracted portable controller failed' }
Move-Item -LiteralPath "$copy\self-test.json" -Destination "$work\portable-test.json"
$manifest = Get-Content -LiteralPath "$copy\manifest.json" -Raw | ConvertFrom-Json
if ($manifest.version -ne $version -or $manifest.androidVersion -ne $version) { throw 'Version mismatch' }
if ($SourceRevision -and $manifest.sourceRevision -ne $SourceRevision) { throw 'Source revision mismatch' }
if ($Stable) {
    $appVersion = (Get-Item -LiteralPath "$copy\addiDisplay.exe").VersionInfo.ProductVersion
    if ($appVersion -ne "$version+$SourceRevision") { throw 'Controller revision mismatch' }
    if ((Get-Item -LiteralPath $setup).VersionInfo.FileVersion -ne "$version.0") { throw 'Setup version mismatch' }
}
foreach ($required in 'LICENSE', 'NOTICE', 'LICENSES\GPL-3.0-only.txt', 'LICENSES\third-party\README.md', 'README.md', 'linux\README.md') {
    if (!(Test-Path -LiteralPath (Join-Path $copy $required) -PathType Leaf)) { throw "Missing $required" }
}
foreach ($file in $manifest.files) {
    if ((Get-FileHash -LiteralPath (Join-Path $copy $file.path)).Hash -ne $file.sha256) { throw "Hash mismatch for $($file.path)" }
}
if (@(Get-ChildItem -LiteralPath $copy -Recurse -File).Count -ne ($manifest.files.Count + 1)) { throw 'Unexpected archive contents' }
foreach ($driver in 'driver','usb-driver','touch-driver') {
    $catalog = Get-ChildItem -LiteralPath "$copy\$driver" -Filter '*.cat'
    $signature = Get-AuthenticodeSignature -LiteralPath $catalog.FullName
    $expected = Get-Content -LiteralPath "$copy\$driver\signing.json" -Raw | ConvertFrom-Json
    if ($signature.Status -ne 'Valid' -or $signature.SignerCertificate.Thumbprint -ne $expected.thumbprint) {
        throw "Check the development signature on $driver before distributing."
    }
}
if ((Get-FileHash -LiteralPath "$copy\addiDisplay.apk").Hash -ne (Get-FileHash -LiteralPath $apk).Hash) { throw 'APK mismatch' }
$checksums = foreach ($path in $setup, $zip, $apk) {
    $hash = (Get-FileHash -LiteralPath $path).Hash.ToLowerInvariant()
    "$hash  $(Split-Path $path -Leaf)"
}
$checksums | Set-Content -Encoding ASCII -LiteralPath "$release\SHA256SUMS.txt"
Write-Output "Verified $($manifest.files.Count) payload files, three development catalogs, APK, setup and portable launch."
Write-Output "Candidate files in $release"
