# Per-user uninstall for the setup distribution only.
$ErrorActionPreference = 'Stop'
function Assert-ApplicationTree([string]$Path) {
    $item = Get-Item -LiteralPath $Path -Force
    if ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw 'Linked folders cannot be removed by setup.' }
    foreach ($child in Get-ChildItem -LiteralPath $Path -Force -Directory) { Assert-ApplicationTree $child.FullName }
}
function Remove-AddiDisplayInstallation([string]$LocalRoot, [string]$Desktop, [string]$RegistryRoot, [scriptblock]$ConfirmRemoval) {
    $target = Join-Path $LocalRoot 'Programs\addiDisplay'
    $registration = Join-Path $RegistryRoot 'Uninstall\addiDisplay'
    $run = Join-Path $RegistryRoot 'Run'
    $exe = Join-Path $target 'addiDisplay.exe'
    if ((Split-Path $PSScriptRoot -Parent) -ne $target -or
        (Get-ItemProperty -LiteralPath $registration).InstallLocation -ne $target -or
        !(Test-Path -LiteralPath (Join-Path $target '.addiDisplay-install') -PathType Leaf)) {
        throw 'Use Windows Installed apps to remove the installed copy. Portable copies have no uninstall registration.'
    }
    $text = "Remove the application folder $target and its shortcuts? Settings, logs, drivers, trusted certificates, firewall rules and the Android app will remain."
    if (!(& $ConfirmRemoval $text)) { return }
    if (Get-Process -Name addiDisplay,addi-host -ErrorAction SilentlyContinue) { throw 'Quit addiDisplay and the host before removing the app.' }
    if ((Resolve-Path -LiteralPath $target).Path -ne $target) { throw 'Unexpected installation path.' }
    Assert-ApplicationTree $target
    if ($Desktop) {
        $shortcut = Join-Path $Desktop 'addiDisplay.lnk'
        if ((Test-Path -LiteralPath $shortcut) -and (New-Object -ComObject WScript.Shell).CreateShortcut($shortcut).TargetPath -eq $exe) {
            Remove-Item -LiteralPath $shortcut
        }
    }
    if ((Get-ItemProperty -LiteralPath $run -ErrorAction SilentlyContinue).addiDisplay -eq ('"' + $exe + '"')) {
        Remove-ItemProperty -LiteralPath $run -Name addiDisplay
    }
    Remove-Item -LiteralPath $target -Force -Recurse
    Remove-Item -LiteralPath $registration
}

if ($MyInvocation.InvocationName -eq '.') { return }
Add-Type -AssemblyName System.Windows.Forms
$title = 'Remove addiDisplay'
try {
    $first = $false
    $setup = [Threading.Mutex]::new($true, 'Local\addiDisplaySetup', [ref]$first)
    if (!$first) { throw 'Setup is already running.' }
    Set-Location -LiteralPath $env:LOCALAPPDATA
    Remove-AddiDisplayInstallation $env:LOCALAPPDATA ([Environment]::GetFolderPath('DesktopDirectory')) 'HKCU:\Software\Microsoft\Windows\CurrentVersion' {
        param($text)
        [Windows.Forms.MessageBox]::Show($text, $title, 'YesNo', 'Question', 'Button2') -eq 'Yes'
    }
} catch {
    [Windows.Forms.MessageBox]::Show($_.Exception.Message, $title, 'OK', 'Error') | Out-Null
    exit 1
} finally {
    if ($setup) { $setup.Dispose() }
}
