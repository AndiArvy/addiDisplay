$ErrorActionPreference = 'Stop'
$projectPath = 'D:\Project\addiDisplay'
$account = 'ARVY\andia'
$reportPath = Join-Path $projectPath 'out\ownership-transfer'
New-Item -ItemType Directory -Path $reportPath -Force | Out-Null
$identity = [Security.Principal.WindowsIdentity]::GetCurrent()
$principal = [Security.Principal.WindowsPrincipal]::new($identity)
if (-not $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
    throw 'Run this helper as administrator.'
}
# /L applies changes to symbolic links themselves rather than their targets.
& icacls.exe $projectPath /setowner $account /T /C /L /Q *> (Join-Path $reportPath 'owner.log')
$ownerResult = $LASTEXITCODE
& icacls.exe $projectPath /grant:r ($account + ':(OI)(CI)F') /T /C /L /Q *> (Join-Path $reportPath 'permissions.log')
$permissionResult = $LASTEXITCODE
@{
    account = $account
    project = $projectPath
    ownerExitCode = $ownerResult
    permissionExitCode = $permissionResult
    projectOwner = (Get-Acl -LiteralPath $projectPath).Owner
    gitOwner = (Get-Acl -LiteralPath (Join-Path $projectPath '.git')).Owner
} | ConvertTo-Json | Set-Content -Encoding UTF8 (Join-Path $reportPath 'result.json')
if ($ownerResult -ne 0 -or $permissionResult -ne 0) { exit 1 }
