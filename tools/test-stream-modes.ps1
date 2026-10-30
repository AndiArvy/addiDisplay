param([ValidateRange(6,30)][int]$Seconds=9)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot -Parent
$appPath=Join-Path $root 'out\app\addiDisplay\addiDisplay.exe'
$probe=Join-Path $root 'out\build\Release\addi-capture-probe.exe'
$logPath=Join-Path $env:LOCALAPPDATA 'addiDisplay\server.log'
$saved=Get-Content -Raw -Encoding UTF8 (Join-Path $env:LOCALAPPDATA 'addiDisplay\settings.json') | ConvertFrom-Json
$adb='C:\Program Files\obs-studio\data\obs-plugins\droidcam-obs\adb\adb.exe'
$reportPath=Join-Path $root 'out\reports\stream-modes-pipeline-2026-10-30.json'
$results=@()
function Close-Controller {
    foreach($app in @(Get-Process -Name addiDisplay -ErrorAction SilentlyContinue | Where-Object {$_.Path -eq $appPath})){
        if(-not $app.CloseMainWindow()){throw 'Could not request graceful controller shutdown'}
        if(-not $app.WaitForExit(20000)){throw 'Controller still busy; mode check stopped'}
    }
}
function Start-Controller([string]$resolution,[int]$fps){
    Start-Process -FilePath $appPath -ArgumentList @('--auto-start','--resolution',$resolution,'--fps',"$fps") -WindowStyle Hidden
}
try {
    foreach($resolution in @('native','half','quarter')){foreach($fps in @(60,90,120)){
        Close-Controller
        $offset=@(Get-Content -Encoding UTF8 -LiteralPath $logPath).Count
        Start-Controller $resolution $fps
        $ready=$false
        for($attempt=0;$attempt -lt 60;$attempt++){
            Start-Sleep -Milliseconds 250
            $segment=@(Get-Content -Encoding UTF8 -LiteralPath $logPath | Select-Object -Skip $offset)
            if($segment | Where-Object {$_ -match "Connected: .* @ $fps HEVC"}){$ready=$true;break}
            if($segment | Where-Object {$_ -match 'Start failed:|Session: '}){throw 'Stream startup failed; inspect the session log'}
        }
        if(-not $ready){throw "Timed out starting $resolution $fps"}
        Start-Sleep -Seconds 3
        $captureJson=& $probe --seconds $Seconds --animate
        if($LASTEXITCODE -ne 0){throw 'Generated-motion capture probe failed'}
        $capture=$captureJson | ConvertFrom-Json
        $androidJson=& $adb -s $saved.Serial shell run-as dev.addidisplay cat files/stream-stats.json
        if($LASTEXITCODE -ne 0){throw 'Could not read decoder statistics'}
        $android=$androidJson | ConvertFrom-Json
        $segment=@(Get-Content -Encoding UTF8 -LiteralPath $logPath | Select-Object -Skip $offset)
        $intervals=@($segment | Where-Object {$_ -match 'recent_fps='} | ForEach-Object {
            $row=[ordered]@{localTime=$_.Substring(0,19)}
            foreach($match in [regex]::Matches($_,'\b([a-z_]+)=([\d.]+)')){
                $row[$match.Groups[1].Value]=[double]::Parse($match.Groups[2].Value,[Globalization.CultureInfo]::InvariantCulture)
            }
            [pscustomobject]$row
        })
        if(-not $intervals.Count){throw 'No host interval statistics available'}
        $last=$intervals[-1]
        $result=[pscustomobject]@{resolution=$resolution;requestedFps=$fps;probe=$capture;android=$android;hostIntervals=$intervals
            withinFivePercent=([Math]::Abs($last.recent_fps-$fps)/$fps -le 0.05)
            note='Short generated-motion sample. Software counters are not physical scanout or visual validation.'}
        $results+=$result
        $results | ConvertTo-Json -Depth 12 | Set-Content -Encoding UTF8 -LiteralPath $reportPath
        [pscustomobject]@{resolution=$resolution;target=$fps;sent=$last.recent_fps;capture=$last.recent_capture_fps
            repeated=$last.repeated_fps;droppedRaw=$last.dropped_raw;decoderAverage=$android.averageOutputFps} | ConvertTo-Json -Compress
    }}
}finally{
    Close-Controller
    Start-Controller $saved.Resolution $saved.Fps
}
Write-Output "Mode report: $reportPath; restored original stream settings."
