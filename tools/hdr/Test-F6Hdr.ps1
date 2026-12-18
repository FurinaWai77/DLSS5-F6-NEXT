# Run in VS 2022 x64 Developer PowerShell with Windows SDK installed.
[CmdletBinding()]
param([int[]]$Adapters = @(), [string]$XeSSBin)
$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path "$PSScriptRoot/../..").Path
$src = "$repo/OptiScaler/with_dx12/tests"
$out = "$repo/build/hdr-tests"
$null = New-Item -ItemType Directory -Path $out -Force
function Invoke-Checked([string]$Program, [string[]]$Options) {
    & $Program @Options
    if ($LASTEXITCODE -ne 0) { throw "$Program failed with exit code $LASTEXITCODE" }
}
if ($XeSSBin) { $XeSSBin = (Resolve-Path -LiteralPath $XeSSBin).Path }
Push-Location $out
try {
    Copy-Item -LiteralPath "$repo/configs/genshin/F6-HDR.ini" -Destination "$out/F6-HDR.ini" -Force
    $common = @('/nologo', '/std:c++20', '/O2', '/EHsc', '/utf-8', '/W4', '/WX', '/fp:fast',
        "/I$repo/external/simpleini", "/I$repo/external/xess/inc")
    foreach ($suite in 'Config','Lut','Gpu','Interop','XeFg') {
        $name = "F6Hdr$($suite)Tests"
        $link = @('/link', 'dxgi.lib', 'd3d12.lib', 'd3dcompiler.lib')
        if ($suite -eq 'XeFg') {
            if (!$XeSSBin) { Write-Output 'XeFG test skipped. Supply -XeSSBin for the official XeSS 3 bin directory.'; continue }
            foreach ($dll in 'libxell.dll', 'libxess_fg.dll') {
                $file = Join-Path $XeSSBin $dll
                $signature = Get-AuthenticodeSignature -LiteralPath $file
                if ($signature.Status -ne 'Valid' -or $signature.SignerCertificate.Subject -notmatch 'Intel Corporation') {
                    throw "Intel signature verification failed for $file"
                }
                Copy-Item -LiteralPath $file -Destination $out -Force
            }
            $link += "/LIBPATH:$repo/external/xess/lib"
        }
        Invoke-Checked 'cl.exe' ($common + @("$src/$name.cpp") + $link)
        $exe = "$out/$name.exe"
        if ($suite -in 'Gpu', 'Interop') {
            Invoke-Checked $exe @('--warp')
            foreach ($index in $Adapters) { Invoke-Checked $exe @('--adapter', $index) }
        } elseif ($suite -eq 'Config') {
            Invoke-Checked $exe @("F6-HDR.ini")
        } else {
            Invoke-Checked $exe @()
        }
    }
} finally {
    Pop-Location
}
