$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$id = 'addiDisplayRemovalTest-' + [Guid]::NewGuid().ToString('N')
$local = Join-Path $root "out\tests\$id"
$registry = "HKCU:\Software\$id"
$registration = Join-Path $registry 'Uninstall\addiDisplay'
$run = Join-Path $registry 'Run'
$target = Join-Path $local 'Programs\addiDisplay'
$link = Join-Path $local 'addiDisplay.lnk'
$settings = Join-Path $local 'settings.json'
$shell = New-Object -ComObject WScript.Shell
try {
    New-Item -ItemType Directory -Path $local | Out-Null
    Set-Content -LiteralPath $settings -Value 'preserve'
    New-Item -Path $registry | Out-Null
    New-Item -Path $run | Out-Null
    foreach ($portable in $false, $true) {
        $tools = New-Item -ItemType Directory -Path "$target\tools" -Force
        Copy-Item -LiteralPath "$root\tools\remove-app.ps1" -Destination $tools.FullName
        . "$target\tools\remove-app.ps1"
        New-Item -Path $registration -Force | Out-Null
        Set-ItemProperty -LiteralPath $registration -Name InstallLocation -Value $target
        $exe = if ($portable) { "$local\portable\addiDisplay.exe" } else { "$target\addiDisplay.exe" }
        $shortcut = $shell.CreateShortcut($link)
        $shortcut.TargetPath = $exe
        $shortcut.Save()
        Set-ItemProperty -LiteralPath $run -Name addiDisplay -Value ('"' + $exe + '"')
        try {
            Remove-AddiDisplayInstallation $local $local $registry { $true }
            throw 'Missing marker was accepted.'
        } catch {
            if ($_.Exception.Message -notlike 'Use Windows Installed apps*') { throw }
        }
        Set-Content -LiteralPath "$target\.addiDisplay-install" -Value '0.8.0'
        Remove-AddiDisplayInstallation $local $local $registry { $false }
        if (!(Test-Path -LiteralPath $target)) { throw 'Cancel removed files.' }
        Remove-AddiDisplayInstallation $local $local $registry { $true }
        if ((Test-Path -LiteralPath $target) -or (Test-Path -LiteralPath $registration) -or
            (Test-Path -LiteralPath $link) -ne $portable -or
            [bool](Get-ItemProperty -LiteralPath $run).addiDisplay -ne $portable -or
            (Get-Content -LiteralPath $settings) -ne 'preserve') { throw 'Unexpected uninstall result.' }
    }
    Write-Output 'Removal checks passed for the marker, cancellation, settings, registration, startup and shortcut ownership.'
} finally {
    if ((Test-Path -LiteralPath $registry) -and (Get-Item -LiteralPath $registry).Name -eq "HKEY_CURRENT_USER\Software\$id") {
        Remove-Item -LiteralPath $registry -Recurse -Force
    }
    if ((Test-Path -LiteralPath $local) -and (Resolve-Path -LiteralPath $local).Path -eq "$root\out\tests\$id") {
        Remove-Item -LiteralPath $local -Recurse -Force
    }
}
