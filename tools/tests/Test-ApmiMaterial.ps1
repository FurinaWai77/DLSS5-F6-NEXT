#requires -Version 7.0
[CmdletBinding()]
param([Parameter(Mandatory)][string]$OriginalIni, [string]$RocketBacking)

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path "$PSScriptRoot/../..").Path
$original = (Get-Item -LiteralPath $OriginalIni).FullName
$backing = if ($RocketBacking) { (Get-Item -LiteralPath $RocketBacking).FullName }
$out = [IO.Directory]::CreateDirectory("$root/build/apmi-material-test").FullName
$dev = 'D:/VS2022BuildTools/Common7/Tools/VsDevCmd.bat'
$sources = @('GimiBufferCompute.cpp','GimiResources.cpp','GimiFormats.cpp','GimiDds.cpp','GimiIdentity.cpp','GimiConfig.cpp','GimiCommands.cpp','GimiPlan.cpp','GimiHostConfig.cpp','GimiDebugOverlay.cpp','GimiDrawCache.cpp','GimiDx11Executor.cpp','tests/apmi/material_gpu.cpp') |
    ForEach-Object { '"{0}/OptiScaler/mods/gimi/{1}"' -f $root,$_ }
$command = 'call "{0}" -no_logo -arch=x64 -host_arch=x64 && cl /nologo /EHsc /O2 /W3 /MP8 /std:c++20 /utf-8 /DNOMINMAX /D_SILENCE_CXX20_U8PATH_DEPRECATION_WARNING /I"{1}/OptiScaler" /I"{1}/OptiScaler/include" /I"{1}/OptiScaler/mods/gimi" /I"{1}/external/nvngx_dlss_sdk" /I"{1}/external/unordered_dense/include" /I"{1}/external/spdlog/include" {2} /Fe:material_gpu.exe /link d3d11.lib dxgi.lib dxguid.lib d3dcompiler.lib' -f $dev,$root,($sources -join ' ')
Push-Location -LiteralPath $out
try {
    & cmd.exe /d /s /c $command *> compile.log
    if ($LASTEXITCODE) { throw "Material probe compilation failed: $out/compile.log" }
    foreach ($driver in 'warp','hardware') {
        if ($backing) {
            & .\material_gpu.exe $original $driver $backing 2>&1 | Tee-Object -FilePath "$driver.txt"
        } else {
            & .\material_gpu.exe $original $driver 2>&1 | Tee-Object -FilePath "$driver.txt"
        }
        if ($LASTEXITCODE) { throw "Material probe failed on $driver" }
    }
} finally { Pop-Location }
