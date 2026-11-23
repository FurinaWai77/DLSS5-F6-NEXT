#requires -Version 7.0
[CmdletBinding()]
param([Parameter(Mandatory)][string]$PhoenixIni, [switch]$SkipBuild)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
if (!$SkipBuild) { & "$PSScriptRoot/Run-CommonCoreTests.ps1" -SuiteName ZzmiDx12MeshWarp -SkipSharedRegression }
$exe = Join-Path $root 'build/common-core-tests/ZzmiDx12MeshWarp.exe'
if (!(Test-Path -LiteralPath $exe -PathType Leaf)) { throw "Missing WARP host: $exe" }
$source = (Get-Item -LiteralPath $PhoenixIni).FullName
$text = [IO.File]::ReadAllText($source)
$output = Join-Path $root ('build/zzmi-dx12/phoenix-body-d/' + [guid]::NewGuid().ToString('N'))
$null = [IO.Directory]::CreateDirectory($output)

function Get-Section([string]$Name) {
    $pattern = '(?ims)^\[' + [regex]::Escape($Name) + '\][^\S\r\n]*\r?\n(?<body>.*?)(?=^\[|\z)'
    $found = [regex]::Matches($text, $pattern)
    if ($found.Count -ne 1) { throw "Expected one original [$Name]" }
    $found[0].Groups['body'].Value.TrimEnd()
}
$body = Get-Section 'TextureOverridePhoenixBodyD'
$metadata = '(?im)^\s*(?:hash|match_first_index|match_index_count)\s*=.*$'
$commands = [regex]::Replace($body, $metadata, '').Trim()
$fileHashes = [ordered]@{}
$resources = foreach ($name in 'ResourcePhoenixBodyPosition', 'ResourcePhoenixBodyDIB', 'ResourcePhoenixBodyBlend') {
    $section = Get-Section $name
    $fileName = [regex]::Match($section,'(?im)^filename\s*=\s*(\S+)\s*$').Groups[1].Value
    if ($fileName -notin 'PhoenixBodyPosition.buf','PhoenixBodyD.ib','PhoenixBodyBlend.buf') { throw "Unexpected [$name] asset" }
    $original = Join-Path (Split-Path -Parent $source) $fileName
    $copy = Join-Path $output $fileName
    Copy-Item -LiteralPath $original -Destination $copy
    $fileHashes[$fileName] = (Get-FileHash -LiteralPath $original).Hash
    if ($fileHashes[$fileName] -ne (Get-FileHash -LiteralPath $copy).Hash) { throw "Asset mismatch: $fileName" }
    if ($name -eq 'ResourcePhoenixBodyBlend') { "`n[$name]`n$section" | Set-Content -LiteralPath (Join-Path $output 'native-blend.template') -Encoding utf8NoBOM }
    else { "[$name]`n$section" }
}
$fixture = @"
[Constants]
global `$swapvar_0=0
global `$swapvar_1=0
global `$swapvar_2=0
[KeyChoice]
key=no_modifiers F6
type=cycle
`$swapvar_0=0,0,3
`$swapvar_1=0,0,1
`$swapvar_2=0,1,0
$($resources -join "`n")
[TextureOverrideSource]
hash=DXIA_KEY
match_first_index=56844
match_index_count=16194
vb0=ResourcePhoenixBodyPosition
run=CommandListPhoenixBodyD
[CommandListPhoenixBodyD]
$commands
"@
$fixture | Set-Content -LiteralPath (Join-Path $output 'native-body-d.template') -Encoding utf8NoBOM
$lines = @(& $exe --phoenix-body-d $output)
$exit = $LASTEXITCODE
$lines | Tee-Object -FilePath (Join-Path $output 'stdout.log') | Out-Host
if ($exit -ne 0 -or @($lines -match 'reference_equal=true').Count -ne 3) { throw "Body D slice failed: $output" }
$poses = @(& $exe --phoenix-poses $output 2>&1)
$poseExit = $LASTEXITCODE
$poses | Tee-Object -FilePath (Join-Path $output 'poses.log') | Out-Host
if ($poseExit -ne 0 -or @($poses -match '^posed=').Count -ne 3) { throw "Body D pose check failed: $output" }
[ordered]@{ SourceIni=$source; SourceIniSHA256=(Get-FileHash -LiteralPath $source).Hash; Assets=$fileHashes;
    Entry='TextureOverridePhoenixBodyD'; SourceMatch='9040e2c4/56844/16194';
    ChangedForFixture=@('native identity','input and position producer','diagnostic shader','isolated command-list root');
    Images=$lines; Poses=$poses; PoseSource='host-provided translations at vs-b2; CPU-skinned reference'; Adapter='WARP'; HostSHA256=(Get-FileHash -LiteralPath $exe).Hash; FullPackage=$false; GameTested=$false } |
    ConvertTo-Json -Depth 4 | Set-Content -LiteralPath (Join-Path $output 'result.json') -Encoding utf8NoBOM
Write-Output "Receipt: $output/result.json"
