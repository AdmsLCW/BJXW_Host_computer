<#!
.SYNOPSIS
Builds a portable Windows x64 release package for HistRamTool.

.DESCRIPTION
Run from a Windows PowerShell session where Qt 6 (Widgets + SerialPort),
CMake, and the MSVC build tools are available. The output folder contains the
EXE, Qt DLLs, the Windows platform plugin, and the MSVC runtime, so end users
do not need to install Qt.
#>

[CmdletBinding()]
param(
    [string]$QtRoot = $env:QT_ROOT_DIR,
    [string]$BuildDir = "build-windows",
    [string]$OutputDir = "dist/HistRamTool-windows-x64"
)

$ErrorActionPreference = "Stop"
$projectRoot = Split-Path -Parent $PSScriptRoot
$buildPath = Join-Path $projectRoot $BuildDir
$outputPath = Join-Path $projectRoot $OutputDir

cmake -S $projectRoot -B $buildPath -A x64
cmake --build $buildPath --config Release --parallel

$exe = Join-Path $buildPath "Release/HistRamTool.exe"
if (-not (Test-Path $exe)) {
    throw "Release executable not found: $exe"
}

$windeployqt = Get-Command windeployqt.exe -ErrorAction SilentlyContinue
if (-not $windeployqt -and $QtRoot) {
    $candidate = Join-Path $QtRoot "bin/windeployqt.exe"
    if (Test-Path $candidate) { $windeployqt = Get-Item $candidate }
}
if (-not $windeployqt) {
    throw "windeployqt.exe was not found. Start the Qt 6 MSVC x64 command prompt or set -QtRoot."
}

Remove-Item $outputPath -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Path $outputPath | Out-Null
Copy-Item $exe (Join-Path $outputPath "HistRamTool.exe")

& $windeployqt.Source --release --compiler-runtime --no-translations --no-system-d3d-compiler --dir $outputPath (Join-Path $outputPath "HistRamTool.exe")
if ($LASTEXITCODE -ne 0) { throw "windeployqt failed with exit code $LASTEXITCODE" }

$zipPath = Join-Path $projectRoot "dist/HistRamTool-windows-x64.zip"
Remove-Item $zipPath -Force -ErrorAction SilentlyContinue
Compress-Archive -Path (Join-Path $outputPath "*") -DestinationPath $zipPath
Write-Host "Portable Windows package created: $zipPath"
