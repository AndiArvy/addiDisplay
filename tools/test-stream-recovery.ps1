param([ValidateRange(1,5)][int]$Cycles=2)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot -Parent
$hostPath=Join-Path $root 'out\app\addiDisplay\addi-host.exe'
$logPath=Join-Path $env:LOCALAPPDATA 'addiDisplay\server.log'
$saved=Get-Content -Raw -Encoding UTF8 (Join-Path $env:LOCALAPPDATA 'addiDisplay\settings.json') | ConvertFrom-Json
$adb='C:\Program Files\obs-studio\data\obs-plugins\droidcam-obs\adb\adb.exe'
$running=@(Get-Process addi-host -ErrorAction SilentlyContinue | Where-Object {$_.Path -eq $hostPath})
if($running.Count -ne 1){throw 'Exactly one packaged host must be running'}
$hostId=$running[0].Id
$results=@()
for($cycle=1;$cycle -le $Cycles;$cycle++){
    $offset=@(Get-Content -Encoding UTF8 -LiteralPath $logPath).Count
    & $adb -s $saved.Serial shell am force-stop dev.addidisplay | Out-Null
    if($LASTEXITCODE -ne 0){throw 'Could not stop the project viewer'}
    Start-Sleep -Seconds 1
    $start=Get-Date
    & $adb -s $saved.Serial shell am start -W -n dev.addidisplay/.MainActivity | Out-Null
    if($LASTEXITCODE -ne 0){throw 'Could not restart the project viewer'}
    $connected=$false
    for($attempt=0;$attempt -lt 80;$attempt++){
        Start-Sleep -Milliseconds 250
        if(-not (Get-Process -Id $hostId -ErrorAction SilentlyContinue)){throw 'Host exited during receiver recovery'}
        $segment=@(Get-Content -Encoding UTF8 -LiteralPath $logPath | Select-Object -Skip $offset)
        $connection=-1
        for($line=0;$line -lt $segment.Count;$line++){if($segment[$line] -match 'Connected: '){$connection=$line}}
        if($connection -ge 0 -and ($segment | Select-Object -Skip ($connection+1) | Where-Object {$_ -match 'recent_fps='})){$connected=$true;break}
    }
    if(-not $connected){throw 'Viewer failed to resume streaming within the recovery window'}
    $result=[pscustomobject]@{cycle=$cycle;hostSurvived=$true;secondsUntilFirstStatistics=((Get-Date)-$start).TotalSeconds
        hostEvidence=@($segment | Where-Object {$_ -match 'Session:|Connected:|Encoder:|recent_fps='} | ForEach-Object {"$_"})
        note='Forced termination of only the Android project viewer; token reused from its saved preferences. No physical cable-disconnect test.'}
    $results+=$result
    $results | ConvertTo-Json -Depth 6 | Set-Content -Encoding UTF8 (Join-Path $root 'out\reports\stream-recovery-pipeline-2026-10-30.json')
    [pscustomobject]@{cycle=$cycle;hostSurvived=$true;secondsUntilFirstStatistics=$result.secondsUntilFirstStatistics} | ConvertTo-Json -Compress
}
