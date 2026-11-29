#requires -Version 7.0
[CmdletBinding()]
param(
    [string]$DevCmd = 'D:/VS2022BuildTools/Common7/Tools/VsDevCmd.bat',
    [string]$AcceptedShader,
    [string]$DeployedShader,
    [string]$ExactCandidateShader
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $true
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$output = Join-Path $root 'build/nr-scene-visibility-sol'
$null = [IO.Directory]::CreateDirectory($output)
$source = Join-Path $root 'OptiScaler/runtime/tests/NrSceneVisibilityWarpTests.cpp'
$candidate = Join-Path $root 'OptiScaler/shaders/dlssnr/precompile/dlssnr_scene_history.hlsl'
$fixture = Join-Path $output 'NrSceneVisibilityWarpTests.exe'
$command = 'call "{0}" -no_logo -arch=x64 -host_arch=x64 >nul && cl /nologo /std:c++20 /W4 /WX /EHsc /utf-8 /I"{1}" /I"{2}" /Fo:"{3}" /Fe:"{4}" "{5}" d3d11.lib d3dcompiler.lib' -f `
    $DevCmd, (Join-Path $root 'OptiScaler'), (Join-Path $root 'external/nvngx_dlss_sdk'), `
    (Join-Path $output 'NrSceneVisibilityWarpTests.obj'), $fixture, $source
& cmd.exe /d /s /c $command
foreach ($case in @(@{Name='accepted'; Path=$AcceptedShader}, @{Name='deployed'; Path=$DeployedShader},
                    @{Name='working'; Path=$candidate; Mode='verify'}, @{Name='exact'; Path=$ExactCandidateShader; Mode='verify-exact'})) {
    if (!$case.Path) { continue }
    $arguments = @((Resolve-Path -LiteralPath $case.Path).Path)
    if ($case.Mode) { $arguments += $case.Mode }
    Write-Output "$($case.Name): log2 gain at fixed output pixel; deployed/accepted profile, then guarded deployed/accepted profile"
    & $fixture @arguments 2> (Join-Path $output "$($case.Name)-warp.log")
}
