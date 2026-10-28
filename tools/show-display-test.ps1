param([Parameter(Mandatory=$true)][string]$ScreenName,[int]$Seconds=45)
Add-Type -AssemblyName System.Windows.Forms,System.Drawing
$screen=[Windows.Forms.Screen]::AllScreens | Where-Object {$_.DeviceName -eq $ScreenName -and -not $_.Primary}
if(-not $screen){throw 'Requested secondary screen is not active'}
$form=New-Object Windows.Forms.Form
$form.Text='addiDisplay extended desktop verification'
$form.StartPosition='Manual';$form.Bounds=$screen.Bounds;$form.FormBorderStyle='None'
$form.BackColor=[Drawing.Color]::FromArgb(18,30,48)
$label=New-Object Windows.Forms.Label
$label.Dock='Fill';$label.TextAlign='MiddleCenter';$label.ForeColor=[Drawing.Color]::White
$label.Font=New-Object Drawing.Font('Segoe UI',38)
$label.Text="addiDisplay`nEXTENDED DESKTOP`nThis Windows window is on the tablet monitor."
$form.Controls.Add($label)
$watch=[Diagnostics.Stopwatch]::StartNew()
$timer=New-Object Windows.Forms.Timer;$timer.Interval=100
$timer.Add_Tick({
    $label.Text="addiDisplay`nEXTENDED DESKTOP`n$($screen.Bounds.Width) x $($screen.Bounds.Height)`nElapsed: $($watch.Elapsed.TotalSeconds.ToString('F2')) s`nThis window is on the tablet monitor."
    if($watch.Elapsed.TotalSeconds -ge $Seconds){$form.Close()}
})
$timer.Start()
try {[Windows.Forms.Application]::Run($form)} finally {$timer.Dispose();$label.Font.Dispose();$form.Dispose()}
