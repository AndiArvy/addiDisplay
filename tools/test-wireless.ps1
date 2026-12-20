param([switch]$SkipNativeEncoder,[string]$JavaHome=$env:JAVA_HOME,
      [ValidateSet('auto','nvenc','nvenc-p1','nvenc-p3','intel','amd')][string]$Encoder='auto')
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot -Parent
if(-not $JavaHome){$JavaHome='C:\Program Files\Zulu\zulu-17'}
$env:DOTNET_CLI_HOME=Join-Path $root '.tools\dotnet'
$env:NUGET_PACKAGES=Join-Path $root '.tools\nuget'
$env:DOTNET_CLI_TELEMETRY_OPTOUT='1'
$arguments=@('run','--project',(Join-Path $root 'tests\wifi-transport\WifiTransport.csproj'),'-c','Release','--',(Join-Path $root 'out\reports\wifi-tests'))
if(-not $SkipNativeEncoder){$arguments+=@((Join-Path $root 'out\build\Release\addi-host.exe'),$Encoder)}
dotnet @arguments
if($LASTEXITCODE -ne 0){throw 'Wi-Fi TLS transport checks failed'}
$output=Join-Path $root 'out\tests\java'
New-Item -ItemType Directory -Force $output | Out-Null
$sources=@('WifiPairing','UsbProfileSelection','UsbPermissionRequest','UsbPacketInputStream','PresentationClock','TouchContacts','VideoBuffer','DecoderRecovery') | ForEach-Object {Join-Path $root "android\app\src\main\java\dev\addidisplay\$_.java"}
$tests=@('WifiPairingTest','UsbProfileSelectionTest','UsbPermissionRequestTest','UsbPacketInputStreamTest','PresentationClockTest','TouchContactsTest','VideoBufferTest','DecoderRecoveryTest')
$sources+=$tests | ForEach-Object {Join-Path $root "tests\$_.java"}
& (Join-Path $JavaHome 'bin\javac.exe') -d $output @sources
if($LASTEXITCODE -ne 0){throw 'Standalone Java checks did not compile'}
foreach($test in $tests){
    $class=if($test -eq 'TouchContactsTest'){'dev.addidisplay.TouchContactsTest'}else{$test}
    & (Join-Path $JavaHome 'bin\java.exe') -cp $output $class
    if($LASTEXITCODE -ne 0){throw "Java check failed: $test"}
}
$qrCore=@(& rg --files (Join-Path $root '.tools\gradle-cache\caches\modules-2\files-2.1\com.google.zxing\core\3.4.1') | Where-Object {$_ -like '*core-3.4.1.jar'})
if($qrCore.Count -ne 1){throw 'Build Android first to populate the pinned ZXing decoder dependency'}
$classpath=$output+';'+$qrCore[0]
& (Join-Path $JavaHome 'bin\javac.exe') -cp $classpath -d $output (Join-Path $root 'tests\WifiQrInteropTest.java')
if($LASTEXITCODE -ne 0){throw 'QR interoperability check did not compile'}
& (Join-Path $JavaHome 'bin\java.exe') -cp $classpath WifiQrInteropTest (Join-Path $root 'out\reports\wifi-tests\pairing-qr.png')
if($LASTEXITCODE -ne 0){throw 'Windows QR / Android scanner interoperability failed'}
dotnet run --project (Join-Path $root 'tests\windows-ui-smoke\UiSmoke.csproj') -c Release -- (Join-Path $root 'out\reports\wifi-ui')
if($LASTEXITCODE -ne 0){throw 'Windows UI regression checks failed'}
Write-Output 'Wireless automated checks passed. Live Android Wi-Fi validation is separate.'
