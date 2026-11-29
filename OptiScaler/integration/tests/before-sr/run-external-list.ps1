#requires -Version 7.0
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$CorePath,
    [Parameter(Mandatory)][string]$IncludeDirectory,
    [Parameter(Mandatory)][string]$OutputDirectory,
    [string]$DevCmd = 'D:/VS2022BuildTools/Common7/Tools/VsDevCmd.bat'
)
$ErrorActionPreference = 'Stop'
$core = (Get-Item -LiteralPath $CorePath).FullName
$include = (Get-Item -LiteralPath $IncludeDirectory).FullName
$source = Join-Path $PSScriptRoot 'ExternalListProbe.cpp'
$shader = Join-Path $PSScriptRoot 'ExternalColorDepth.fx'
$output = [IO.Directory]::CreateDirectory([IO.Path]::GetFullPath($OutputDirectory)).FullName
foreach ($path in @($DevCmd, $source, $include)) {
    if ($path -match '["%\r\n]') { throw "Unsupported compiler path: $path" }
}
$compile = 'call "{0}" -no_logo -arch=x64 -host_arch=x64 && cl /nologo /EHsc /std:c++20 /utf-8 /I"{1}" "{2}" /Fe:external-list-probe.exe /link d3d12.lib dxgi.lib' -f $DevCmd,$include,$source
Push-Location -LiteralPath $output
try {
    & cmd.exe /d /s /c $compile
    if ($LASTEXITCODE) { throw "External-list host compilation failed: $LASTEXITCODE" }
    & .\external-list-probe.exe $core $shader *> external-color-depth.log
    $result = $LASTEXITCODE
    Get-Content -LiteralPath 'external-color-depth.log'
    if ($result) { throw "External-list color/depth host failed: $result" }
    [ordered]@{
        core = $core
        coreSha256 = (Get-FileHash -LiteralPath $core).Hash
        shaderSha256 = (Get-FileHash -LiteralPath $shader).Hash
        test = 'external color and depth to caller readback'
        verifiedPixels = 24576
        backend = 'D3D12 WARP'
    } | ConvertTo-Json | Set-Content -LiteralPath 'result.json' -Encoding utf8NoBOM
} finally { Pop-Location }
