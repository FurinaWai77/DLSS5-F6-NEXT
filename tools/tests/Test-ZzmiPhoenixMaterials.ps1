#requires -Version 7.0
[CmdletBinding()]
param([Parameter(Mandatory)][string]$PhoenixIni, [switch]$SkipBuild, [string]$Python='D:/APPS/conda/python.exe')

Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
$root=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
if (!$SkipBuild) { & "$PSScriptRoot/Run-CommonCoreTests.ps1" -SuiteName ZzmiDx12MeshWarp -SkipSharedRegression }
$exe=Join-Path $root 'build/common-core-tests/ZzmiDx12MeshWarp.exe'
$source=(Get-Item -LiteralPath $PhoenixIni).FullName
$assets=Split-Path -Parent $source
$output=Join-Path $root ('build/zzmi-dx12/phoenix-material/' + [guid]::NewGuid().ToString('N'))
$null=New-Item -ItemType Directory -Path $output
$hashes=[ordered]@{}
foreach ($name in 'Diffuse','LightMap','MaterialMap','NormalMap') {
    $file="PhoenixBodyA${name}3.dds"
    $origin=Join-Path $assets $file
    $dest=Join-Path $output $file
    Copy-Item -LiteralPath $origin -Destination $dest
    $hashes[$file]=(Get-FileHash -LiteralPath $origin).Hash
    if ((Get-FileHash -LiteralPath $dest).Hash -ne $hashes[$file]) { throw "Asset copy mismatch: $file" }
}
$oracle=@'
import json, pathlib, struct, sys
from PIL import Image
values=[]
for name in ('Diffuse','LightMap','MaterialMap','NormalMap'):
    path=pathlib.Path(sys.argv[1])/('PhoenixBodyA'+name+'3.dds')
    with path.open('rb') as file:
        header=file.read(148)
    fmt=struct.unpack_from('<I',header,128)[0]
    assert header[84:88]==b'DX10' and fmt==(99 if name=='Diffuse' else 98)
    with Image.open(path) as image:
        assert image.size==(8192,4096)
        red=image.getpixel((512,1234))[0]
    if fmt==99:
        channel=red/255
        red=round((channel/12.92 if channel <= 0.04045 else ((channel+0.055)/1.055)**2.4)*255)
    values.append(red)
print(json.dumps(values))
'@
$expected=& $Python -c $oracle $output | ConvertFrom-Json
if ($LASTEXITCODE -ne 0 -or $expected.Count -ne 4) { throw 'Independent BC7 pixel decode failed' }
$lines=@(& $exe --phoenix-materials $output)
if ($LASTEXITCODE -ne 0) { throw "Native material host failed: $output" }
$actual=@(foreach ($line in $lines) {
    if ($line -match '^choice=(\d+) red=(\d+) green=(\d+)$') { [int]$Matches[2]; [int]$Matches[3] }
})
if ($actual.Count -ne 4) { throw 'Two material draws were required' }
for ($index=0;$index -lt 4;++$index) {
    if ([Math]::Abs($actual[$index]-$expected[$index]) -gt 1) { throw "BC7 channel $index GPU=$($actual[$index]), independent=$($expected[$index])" }
}
[ordered]@{Assets=$hashes; SourceIni=(Get-FileHash -LiteralPath $source).Hash; HostSHA256=(Get-FileHash -LiteralPath $exe).Hash;
    XY=@(512,1234); IndependentR=$expected; GpuR=$actual; Adapter='WARP'; SlotMapping='fixture t4,t5';
    FullPackage=$false; GameTested=$false; Passed=$true} | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath (Join-Path $output 'result.json') -Encoding utf8NoBOM
Write-Output "GPU $($actual -join ',') vs independent $($expected -join ','); receipt: $output/result.json"
