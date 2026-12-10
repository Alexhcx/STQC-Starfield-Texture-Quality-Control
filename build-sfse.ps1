<#
.SYNOPSIS
    Compiles the native SFSE plugin STQC.dll (C++23 + CommonLibSF + spdlog)
    using CMake + Ninja + MSVC (Visual Studio Build Tools / Community).
#>
[CmdletBinding()]
param(
    [ValidateSet("Release", "RelWithDebInfo", "Debug")]
    [string]$Configuration = "RelWithDebInfo",
    [switch]$Clean
)

$ErrorActionPreference = "Stop"

$modRoot  = $PSScriptRoot
$sfseDir  = Join-Path $modRoot "sfse"
$buildDir = Join-Path $sfseDir "out\$Configuration"

$vcvarsCandidates = @(
    "${env:ProgramFiles(x86)}\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat",
    "${env:ProgramFiles}\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat",
    "${env:ProgramFiles}\Microsoft Visual Studio\18\Professional\VC\Auxiliary\Build\vcvars64.bat",
    "${env:ProgramFiles}\Microsoft Visual Studio\18\Enterprise\VC\Auxiliary\Build\vcvars64.bat",
    "${env:ProgramFiles(x86)}\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat",
    "${env:ProgramFiles}\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat",
    "${env:ProgramFiles}\Microsoft Visual Studio\2022\Professional\VC\Auxiliary\Build\vcvars64.bat",
    "${env:ProgramFiles}\Microsoft Visual Studio\2022\Enterprise\VC\Auxiliary\Build\vcvars64.bat"
)

$vcvars = $vcvarsCandidates | Where-Object { Test-Path $_ } | Select-Object -First 1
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
} else {
    $stqcObjDir = Join-Path $buildDir "CMakeFiles\STQC.dir\src"
    if (Test-Path $stqcObjDir) {
        Remove-Item -Recurse -Force $stqcObjDir
    }
}

Write-Host "[STQC] MSVC:  $vcvars" -ForegroundColor Cyan
Write-Host "[STQC] CMake: $cmakeExe" -ForegroundColor Cyan
if ($ninjaExe) { Write-Host "[STQC] Ninja: $ninjaExe" -ForegroundColor Cyan }

$tempBat = Join-Path $env:TEMP "stqc_build_sfse.bat"
if ($ninjaExe) {
    $ninjaDir = Split-Path $ninjaExe -Parent
    $batContent = @"
@echo off
set "VSLANG=1033"
call "$vcvars" || exit /b 1
set "PATH=$ninjaDir;%PATH%"
"$cmakeExe" -S "$sfseDir" -B "$buildDir" -G Ninja -DCMAKE_BUILD_TYPE=$Configuration -DCMAKE_MAKE_PROGRAM="$ninjaExe" -DCMAKE_POLICY_DEFAULT_CMP0141=NEW -DCMAKE_MSVC_DEBUG_INFORMATION_FORMAT=Embedded || exit /b 1
"$cmakeExe" --build "$buildDir" --target STQC --parallel || exit /b 1
"@
} else {
    $batContent = @"
@echo off
call "$vcvars" || exit /b 1
"$cmakeExe" -S "$sfseDir" -B "$buildDir" || exit /b 1
"$cmakeExe" --build "$buildDir" --config $Configuration --target STQC --parallel || exit /b 1
"@
}

Set-Content -Path $tempBat -Value $batContent -Encoding ASCII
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
