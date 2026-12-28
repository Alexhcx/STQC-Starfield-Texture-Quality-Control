# STQC (Starfield Texture Quality Control)  Copyright (C) 2026  Alexhcx
#     This program comes with ABSOLUTELY NO WARRANTY; for details type `show w'.
#     This is free software, and you are welcome to redistribute it
#     under certain conditions.

<#
.SYNOPSIS
    Compiles the native SFSE plugin STQC.dll (C++23 + CommonLibSF + spdlog)
    using CMake + Ninja + MSVC (Visual Studio Build Tools / Community).
#>
[CmdletBinding()]
param(
    [ValidateSet("Release", "RelWithDebInfo", "Debug")]
    [string]$Configuration = "RelWithDebInfo",
    [switch]$Clean,
    [switch]$CheckConfig
)

$ErrorActionPreference = "Stop"

$modRoot  = $PSScriptRoot
$sfseDir  = Join-Path $modRoot "sfse"
$buildDir = Join-Path $sfseDir "out\$Configuration"

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vcvars = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -find 'VC\Auxiliary\Build\vcvars64.bat' | Select-Object -First 1
if (-not $vcvars) {
    throw "vcvars64.bat not found. Install Visual Studio / Build Tools with C++ desktop workload."
}

$cmakeExe = (Get-Command cmake -ErrorAction SilentlyContinue).Source
if (-not $cmakeExe) {
    $vsRoot = Split-Path (Split-Path (Split-Path (Split-Path $vcvars -Parent) -Parent) -Parent) -Parent
    $cmakeExe = Get-ChildItem "$vsRoot\Common7\IDE\CommonExtensions\Microsoft\CMake" -Recurse -Filter "cmake.exe" -ErrorAction SilentlyContinue | Select-Object -First 1 -ExpandProperty FullName
}
if (-not $cmakeExe) {
    throw "cmake.exe not found."
}

$ninjaExe = (Get-Command ninja -ErrorAction SilentlyContinue).Source
if (-not $ninjaExe) {
    $vsRoot = Split-Path (Split-Path (Split-Path (Split-Path $vcvars -Parent) -Parent) -Parent) -Parent
    $ninjaExe = Get-ChildItem "$vsRoot\Common7\IDE\CommonExtensions\Microsoft\CMake" -Recurse -Filter "ninja.exe" -ErrorAction SilentlyContinue | Select-Object -First 1 -ExpandProperty FullName
}

if ($Clean -and (Test-Path $buildDir)) {
    Write-Host "[STQC] Cleaning $buildDir..." -ForegroundColor Yellow
    Remove-Item -Recurse -Force $buildDir
}

Write-Host "[STQC] MSVC:  $vcvars" -ForegroundColor Cyan
Write-Host "[STQC] CMake: $cmakeExe" -ForegroundColor Cyan
if ($ninjaExe) { Write-Host "[STQC] Ninja: $ninjaExe" -ForegroundColor Cyan }

$tempBat = Join-Path $env:TEMP "stqc_$([guid]::NewGuid()).bat"
$generator = '-A x64'
$targets = if ($CheckConfig) { 'stage_stqc check_config' } else { 'stage_stqc' }
if ($ninjaExe) {
    $generator = "-G Ninja -DCMAKE_BUILD_TYPE=$Configuration -DCMAKE_MAKE_PROGRAM=`"$ninjaExe`""
}
$batContent = @"
@echo off
chcp 65001 >nul
set "VSLANG=1033"
call "$vcvars" || exit /b 1
"$cmakeExe" -S "$sfseDir" -B "$buildDir" $generator -DCMAKE_POLICY_DEFAULT_CMP0141=NEW -DCMAKE_MSVC_DEBUG_INFORMATION_FORMAT=Embedded || exit /b 1
"$cmakeExe" --build "$buildDir" --config $Configuration --target $targets --parallel || exit /b 1
"@

[IO.File]::WriteAllText($tempBat, $batContent + "`r`n", [Text.UTF8Encoding]::new($false))
try {
    & cmd.exe /c "`"$tempBat`""
    if ($LASTEXITCODE -ne 0) {
        throw "SFSE C++ build failed with exit code $LASTEXITCODE."
    }
} finally {
    if (Test-Path $tempBat) { Remove-Item $tempBat -Force -ErrorAction SilentlyContinue }
}

$stagedDll = Join-Path $modRoot "build\SFSE\Plugins\STQC.dll"
if (Test-Path $stagedDll) {
    $info = Get-Item $stagedDll
    Write-Host "[STQC] SUCCESS! DLL staged at: $stagedDll ($([math]::Round($info.Length / 1KB, 1)) KB)" -ForegroundColor Green
} else {
    throw "Build finished but STQC.dll was not found at $stagedDll"
}
