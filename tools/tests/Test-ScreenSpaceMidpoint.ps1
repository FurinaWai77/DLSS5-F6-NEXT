#requires -Version 7.0
[CmdletBinding()]
param(
    [string]$OutputDirectory = ('build/screen-space-midpoint-' + (Get-Date -Format 'yyyyMMdd-HHmmss')),
    [switch]$Hardware
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$source = Join-Path $root 'OptiScaler'
$out = [IO.Path]::GetFullPath($OutputDirectory, $root)
$null = [IO.Directory]::CreateDirectory($out)
$batch = @"
@echo off
call "D:/VS2022BuildTools/Common7/Tools/VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64
if errorlevel 1 exit /b %errorlevel%
cl /nologo /utf-8 /std:c++20 /EHsc /O2 /DNOMINMAX /I"$source" "$source/framegen/tests/ScreenSpaceMidpointWarpTests.cpp" "$source/framegen/ScreenSpaceMidpoint.cpp" "$source/motion/OpticalFlow_Dx12.cpp" "$source/motion/SceneCut_Dx12.cpp" /Fe:"$out/ScreenSpaceMidpointWarpTests.exe" /Fo:"$out/" /link d3d12.lib dxgi.lib d3dcompiler.lib
exit /b %errorlevel%
"@
$compile = Join-Path $out 'compile.cmd'
[IO.File]::WriteAllText($compile, $batch.Replace("`r`n", "`n").Replace("`n", "`r`n"))
& cmd.exe /d /c $compile
if ($LASTEXITCODE -ne 0) { throw 'Midpoint host compile failed' }
$arguments = @()
if ($Hardware) { $arguments += '--hardware' }
& (Join-Path $out 'ScreenSpaceMidpointWarpTests.exe') @arguments
if ($LASTEXITCODE -ne 0) { throw ('Midpoint host failed: 0x{0:X8}' -f $LASTEXITCODE) }
