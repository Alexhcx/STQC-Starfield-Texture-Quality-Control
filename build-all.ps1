# STQC (Starfield Texture Quality Control)  Copyright (C) 2026  Alexhcx
#     This program comes with ABSOLUTELY NO WARRANTY; for details type `show w'.
#     This is free software, and you are welcome to redistribute it
#     under certain conditions.

<#
.SYNOPSIS
    Builds the SFSE DLL, localized ESM and BA2. See README.md for tool locations.
#>
[CmdletBinding()]
param(
    [ValidatePattern('^[A-Za-z0-9_-]+$')]
    [string]$PluginName = "STQC",
    [string]$StarfieldDir = $env:STARFIELD_DIR,
    [string]$PapyrusBase = $env:STQC_PAPYRUS_BASE,
    [string]$SpriggitCli = $env:STQC_SPRIGGIT_CLI,
    [switch]$SkipCpp,
    [switch]$CleanCpp,
    [switch]$DeployToData
)

$ErrorActionPreference = "Stop"
if (!$StarfieldDir) { throw "Set STARFIELD_DIR or pass -StarfieldDir." }
$data = Join-Path $StarfieldDir 'Data'
$compiler = Join-Path $StarfieldDir 'Tools\Papyrus Compiler\PapyrusCompiler.exe'
$archive = Join-Path $StarfieldDir 'Tools\Archive2\Archive2.exe'
if (!$PapyrusBase) { $PapyrusBase = Join-Path $data 'Scripts\Source\Base' }
$flags = Join-Path $PapyrusBase 'Starfield_Papyrus_Flags.flg'
if (!$SpriggitCli) { $SpriggitCli = (Get-Command Spriggit.CLI.exe -ErrorAction Stop).Source }
foreach ($path in @($data, $compiler, $archive, $flags, $SpriggitCli)) {
    if (!(Test-Path -LiteralPath $path)) { throw "Required build input missing: $path" }
}
if (!(dotnet --list-sdks)) { throw "Spriggit needs the .NET SDK on PATH to install its Starfield translator." }

if (!$SkipCpp) { & "$PSScriptRoot\build-sfse.ps1" -Clean:$CleanCpp }
$build = Join-Path $PSScriptRoot 'build'
$native = Join-Path $build 'SFSE\Plugins'
$sources = Join-Path $PSScriptRoot 'papyrus'
# Keep the published ModKey (STQC.esm) stable across all releases and isolate custom builds.
$yaml = if ($PluginName -ceq 'STQC') { Join-Path $PSScriptRoot 'spriggit' } else { Join-Path $build "yaml-$PluginName" }
& "$PSScriptRoot\generate-stqc-yaml.ps1" -PluginName $PluginName -OutputDir $yaml

# Package only this build's files. An old .pex or localization table must never enter the BA2.
$stage = Join-Path $build "package-$([guid]::NewGuid())"
$scripts = Join-Path $stage 'Scripts'
$strings = Join-Path $stage 'Strings'
$esm = "$PluginName.esm"
$ba2 = "$PluginName - Main.ba2"
New-Item -ItemType Directory -Path $scripts -Force | Out-Null
try {
    & $compiler $sources "-f=$flags" "-i=$sources;$PapyrusBase" "-o=$scripts" -op -all
    if ($LASTEXITCODE -ne 0) { throw "Papyrus compilation failed ($LASTEXITCODE)." }
    & $SpriggitCli deserialize -i $yaml -o "$stage\$esm" -d $data
    if ($LASTEXITCODE -ne 0 -or !(Test-Path "$stage\$esm") -or !(Test-Path "$strings\*.strings")) {
        throw "Spriggit failed to produce a localized ESM ($LASTEXITCODE)."
    }
    & $archive "$scripts,$strings" "-create=$stage\$ba2" "-root=$stage" "-format=General" "-compression=None"
    if ($LASTEXITCODE -ne 0 -or !(Test-Path "$stage\$ba2")) { throw "Archive2 failed ($LASTEXITCODE)." }
    Copy-Item -LiteralPath "$stage\$esm","$stage\$ba2" -Destination $build -Force
} finally {
    Remove-Item -LiteralPath $stage -Recurse -Force
}

if ($DeployToData) {
    $dest = Join-Path $data 'SFSE\Plugins'
    if (!(Test-Path "$native\STQC.dll")) { throw "Build the SFSE plugin before deployment." }
    New-Item -ItemType Directory -Force -Path $dest | Out-Null
    Copy-Item -LiteralPath "$build\$esm","$build\$ba2" -Destination $data -Force
    Copy-Item -LiteralPath "$native\STQC.dll" -Destination $dest -Force
    if (!(Test-Path "$dest\STQC.ini")) {
        Copy-Item -LiteralPath "$PSScriptRoot\sfse\STQC.ini" -Destination $dest
    }
}
Write-Host "[STQC] Build complete: $build" -ForegroundColor Green
