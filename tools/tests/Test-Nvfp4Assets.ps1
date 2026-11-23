#requires -Version 7.0
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$AssetDirectory,
    [string]$OutputRoot,
    [string]$DevCmd = 'D:/VS2022BuildTools/Common7/Tools/VsDevCmd.bat'
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$assets = (Get-Item -LiteralPath $AssetDirectory).FullName
$output = if ($OutputRoot) {[IO.Path]::GetFullPath($OutputRoot)} else {Join-Path $root 'build/nvfp4-asset-tests'}
$null = [IO.Directory]::CreateDirectory($output)
$exe = Join-Path $output 'AssetManifestTests.exe'
$command = 'call "{0}" -no_logo -arch=x64 -host_arch=x64 && cl /nologo /utf-8 /std:c++20 /EHsc /W3 /Od /I"{1}/OptiScaler" /I"{1}/external/nvapi" /Fe:"{2}" /Fo:"{3}/" "{1}/OptiScaler/dlssnr/tests/nvfp4/AssetManifestTests.cpp" "{1}/OptiScaler/dlssnr/nvfp4/NrFfnV2.cpp" "{1}/OptiScaler/dlssnr/nvfp4/NrSwin4.cpp" "{1}/OptiScaler/dlssnr/nvfp4/NrNet4.cpp" /link d3d12.lib dxgi.lib' -f $DevCmd,$root,$exe,$output
& cmd.exe /d /s /c $command *> (Join-Path $output 'compile.log')
if ($LASTEXITCODE -ne 0) {throw "NVFP4 production-loader test compilation failed; see $output/compile.log"}
& $exe $assets *> (Join-Path $output 'result.log')
if ($LASTEXITCODE -ne 0) {Get-Content -LiteralPath (Join-Path $output 'result.log'); throw 'NVFP4 model assets failed production-loader validation'}
$files = @(Get-ChildItem -LiteralPath $assets -File -Recurse | Sort-Object FullName | ForEach-Object {
    [pscustomobject]@{Path=[IO.Path]::GetRelativePath($assets,$_.FullName);Bytes=$_.Length;SHA256=(Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash}
})
[pscustomobject]@{Passed=$true;Kind='production-manifests-only-no-NVIDIA-execution';Assets=$assets;Sets=@(1,12,13);Files=$files} |
    ConvertTo-Json -Depth 5 | Set-Content -LiteralPath (Join-Path $output 'receipt.json') -Encoding utf8
Get-Content -LiteralPath (Join-Path $output 'result.log')
