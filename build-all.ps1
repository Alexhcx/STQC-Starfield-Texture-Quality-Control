<#
.SYNOPSIS
    Unified build pipeline for STQC v3.1.2 (SFSE Native C++23 + stqc-v-3-1-2.esm + BA2).
    Usage:
      powershell -ExecutionPolicy Bypass -File build-all.ps1
      powershell -ExecutionPolicy Bypass -File build-all.ps1 -SkipCpp
      powershell -ExecutionPolicy Bypass -File build-all.ps1 -DeployToData
#>
[CmdletBinding()]
param(
    [string]$PluginName = "stqc-v-3-1-2",
    [switch]$SkipCpp,
    [switch]$CleanCpp,
    [switch]$DeployToData
)

$ErrorActionPreference = "Stop"

$modRoot     = $PSScriptRoot
$projectRoot = Split-Path -Parent (Split-Path -Parent $modRoot)

if (-not $SkipCpp) {
    Write-Host "[STQC v3.1.2] 1/3 Building native SFSE DLL (STQC.dll)..." -ForegroundColor Cyan
    if ($CleanCpp) {
        & (Join-Path $modRoot "build-sfse.ps1") -Clean
    } else {
        & (Join-Path $modRoot "build-sfse.ps1")
    }
}

Write-Host "[STQC v3.1.2] 2/3 Generating minimal zero-conflict ESM YAML ($PluginName.esm)..." -ForegroundColor Cyan
& (Join-Path $modRoot "generate-stqc-yaml.ps1") -PluginName $PluginName

Write-Host "[STQC v3.1.2] 3/3 Compiling Papyrus, building $PluginName.esm & packing $PluginName - Main.ba2..." -ForegroundColor Cyan
if ($DeployToData) {
    & (Join-Path $projectRoot "scripts\build-mod.ps1") -ModName "STQC" -PluginName $PluginName -DeployToData
    $config = Get-Content (Join-Path $projectRoot "config.json") -Raw | ConvertFrom-Json
    $sfseDest = Join-Path $config.paths.starfieldData "SFSE\Plugins"
    New-Item -ItemType Directory -Force -Path $sfseDest | Out-Null
    Copy-Item -Path (Join-Path $modRoot "build\SFSE\Plugins\STQC.dll") -Destination (Join-Path $sfseDest "STQC.dll") -Force
    $iniDest = Join-Path $sfseDest "STQC.ini"
    if (-not (Test-Path $iniDest)) {
        Copy-Item -Path (Join-Path $modRoot "build\SFSE\Plugins\STQC.ini") -Destination $iniDest -Force
    }
    Write-Host "[STQC v3.1.2] Deployed SFSE plugin to $sfseDest" -ForegroundColor Yellow
} else {
    & (Join-Path $projectRoot "scripts\build-mod.ps1") -ModName "STQC" -PluginName $PluginName
}

Write-Host "[STQC v3.1.2] Full build complete! Artifacts in $modRoot\build" -ForegroundColor Green
