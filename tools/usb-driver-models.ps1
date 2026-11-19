# Shared by setup and its regression checks. Match exact reviewed INF models,
# never a whole vendor, composite parent, or a neighbouring ADB interface.
function Get-AddiUsbHardwareIds {
    param([Parameter(Mandatory)][string]$InfText)
    $models=[regex]::Match($InfText,'(?ims)^\[Models\.NTamd64\.10\.0\]\s*\r?\n(.*?)(?=^\[|\z)')
    if(-not $models.Success){throw 'USB package has no supported models section'}
    $ids=@([regex]::Matches($models.Groups[1].Value,'(?im)^\s*%[^%]+%\s*=\s*Install\s*,\s*(USB\\VID_[0-9A-F]{4}&PID_[0-9A-F]{4}(?:&MI_[0-9A-F]{2})?)\s*$') |
        ForEach-Object {$_.Groups[1].Value.ToUpperInvariant()} | Sort-Object -Unique)
    if(-not $ids.Count){throw 'USB package has no reviewed USB hardware IDs'}
    return $ids
}
function Test-AddiUsbInstance {
    param([Parameter(Mandatory)][string]$InstanceId,[Parameter(Mandatory)][string[]]$HardwareIds)
    $parts=$InstanceId.Split('\')
    return $parts.Length -eq 3 -and $HardwareIds -contains ($parts[0]+'\'+$parts[1])
}
