param(
    [ValidateSet('native60','half120')][string]$Profile='native60',
    [ValidateSet('native','scale85','scale75','scale67','half','quarter','hd','fhd','qhd','uhd')][string]$Resolution,
    [ValidateSet(0,30,40,45,60,72,90,120,144,165)][int]$Fps=60,
    [string]$Serial=$env:ANDROID_SERIAL,
    [string]$Adb,
    [switch]$TestPattern,
    [int]$Seconds=0,
    [switch]$InstallApk
)
$ErrorActionPreference='Stop'
if(-not $Resolution){$Resolution=if($Profile -eq 'half120'){'half'}else{'native'};if($Profile -eq 'half120'){$Fps=120}}
$root=Split-Path $PSScriptRoot -Parent
if(-not $Adb){
    $Adb=Join-Path $root '.tools\android-sdk\platform-tools\adb.exe'
    if(-not (Test-Path -LiteralPath $Adb)){ $Adb='adb' }
}
$hostExe=Join-Path $root 'out\build\Release\addi-host.exe'
$sessionFile=Join-Path $root 'out\session.json'
if(-not(Test-Path $hostExe)){throw 'Build Windows binaries first'}
if(Test-Path $sessionFile){
    $old=Get-Content $sessionFile | ConvertFrom-Json
    $process=Get-Process -Id $old.pid -ErrorAction SilentlyContinue
    if($process -and $process.Path -eq $hostExe){throw 'addiDisplay is running; use tools/stop-display.ps1 first'}
}
if(-not $Serial){
    $Serial = & $Adb get-serialno
    if($LASTEXITCODE -ne 0 -or -not $Serial -or $Serial -eq 'unknown'){
        throw 'Connect one authorized device or select it with -Serial.'
    }
}
& $Adb -s $Serial get-state
if($LASTEXITCODE -ne 0){throw 'Device is not connected/authorized'}
if($InstallApk){
    & $Adb -s $Serial install -r (Join-Path $root 'android\app\build\outputs\apk\debug\app-debug.apk')
    if($LASTEXITCODE -ne 0){throw 'APK installation failed'}
}
$random=New-Object byte[] 16
$rng=[Security.Cryptography.RandomNumberGenerator]::Create();$rng.GetBytes($random);$rng.Dispose()
$token=([BitConverter]::ToString($random)).Replace('-','').ToLowerInvariant()
$stamp=Get-Date -Format 'yyyyMMdd-HHmmss'
$stdout=Join-Path $root "out\reports\host-$stamp.log"
$stderr=Join-Path $root "out\reports\host-$stamp-errors.log"
$hostArgs=@('--token',$token,'--seconds',"$Seconds")
if($TestPattern){$hostArgs+='--test-pattern'}
$process=Start-Process -FilePath $hostExe -ArgumentList $hostArgs -WorkingDirectory $root -WindowStyle Hidden -PassThru -RedirectStandardOutput $stdout -RedirectStandardError $stderr
[pscustomobject]@{pid=$process.Id;profile="$Resolution$Fps";serial=$Serial;adb=$Adb;stdout=$stdout;stderr=$stderr;testPattern=[bool]$TestPattern} | ConvertTo-Json | Set-Content -Encoding UTF8 $sessionFile
& $Adb -s $Serial reverse tcp:27183 tcp:27183
if($LASTEXITCODE -ne 0){throw 'USB reverse forwarding failed; run stop-display.ps1'}
& $Adb -s $Serial shell am force-stop dev.addidisplay
& $Adb -s $Serial shell am start -W -n dev.addidisplay/.MainActivity --es resolution $Resolution --ei fps $Fps --es token $token | Select-String 'Status:|Activity:|TotalTime:'
if($LASTEXITCODE -ne 0){throw 'Could not launch device app; run stop-display.ps1'}
Write-Output "Started addiDisplay host PID $($process.Id), profile $Profile. Logs: $stdout"
