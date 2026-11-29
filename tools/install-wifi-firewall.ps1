#Requires -RunAsAdministrator
param([Parameter(Mandatory)][string]$ApplicationPath,[switch]$AllowPublicNetworks)
$ErrorActionPreference='Stop'
$application=[System.IO.Path]::GetFullPath($ApplicationPath)
if([System.IO.Path]::GetFileName($application) -ne 'addiDisplay.exe' -or -not (Test-Path -LiteralPath $application -PathType Leaf)){
    throw 'Select the packaged addiDisplay.exe application'
}
$rules=@(
    @{Name='addiDisplay-Wifi-TLS';DisplayName='addiDisplay Wi-Fi encrypted video';Protocol='TCP';Port=27184},
    @{Name='addiDisplay-Wifi-Discovery';DisplayName='addiDisplay Wi-Fi discovery';Protocol='UDP';Port=27185}
)
$profiles=if($AllowPublicNetworks){@('Private','Public')}else{@('Private')}
foreach($rule in $rules){
    $existing=Get-NetFirewallRule -Name $rule.Name -ErrorAction SilentlyContinue
    if($existing){$existing | Remove-NetFirewallRule}
    New-NetFirewallRule -Name $rule.Name -DisplayName $rule.DisplayName -Group 'addiDisplay' -Direction Inbound -Action Allow `
        -Program $application -Protocol $rule.Protocol -LocalPort $rule.Port -Profile $profiles -RemoteAddress LocalSubnet | Out-Null
}
Write-Output "addiDisplay Wi-Fi is allowed only for this application and its two ports, from the local subnet, on $($profiles -join ', ') networks."
