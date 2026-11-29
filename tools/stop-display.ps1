param()
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot -Parent
$sessionFile=Join-Path $root 'out\session.json'
if(-not(Test-Path $sessionFile)){Write-Output 'No recorded session';return}
$session=Get-Content $sessionFile | ConvertFrom-Json
$process=Get-Process -Id $session.pid -ErrorAction SilentlyContinue
$expected=Join-Path $root 'out\build\Release\addi-host.exe'
if($process){
    if($process.Path -ne $expected){throw 'Recorded PID belongs to another process; refusing to stop it'}
    $signal=[Threading.EventWaitHandle]::OpenExisting("Local\addiDisplayStop-$($session.pid)")
    $signal.Set() | Out-Null;$signal.Dispose()
    if(-not $process.WaitForExit(10000)){throw 'Host did not stop; inspect the session logs'}
}
& $session.adb -s $session.serial shell am force-stop dev.addidisplay
& $session.adb -s $session.serial reverse --remove tcp:27183
Write-Output 'addiDisplay stopped; its USB forwarding was removed.'
