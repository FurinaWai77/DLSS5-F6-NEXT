#requires -Version 7.0
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$PackageIni,
    [Parameter(Mandatory)][string]$CoreRoot,
    [string]$OutputRoot,
    [string]$SourceRoot=(Join-Path $PSScriptRoot '../..'),
    [string]$DevCmd='D:/VS2022BuildTools/Common7/Tools/VsDevCmd.bat'
)
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
$root=[IO.Path]::GetFullPath($SourceRoot)
$output=if ($OutputRoot) {[IO.Path]::GetFullPath($OutputRoot)} else {Join-Path $root 'build/srmi-mesh-inputs'}
$null=[IO.Directory]::CreateDirectory($output)
$ini=Get-Item -LiteralPath $PackageIni
$text=[IO.File]::ReadAllText($ini.FullName)
$records=@()
$records+=Get-FileHash -LiteralPath $ini.FullName
$sections=foreach ($part in 'Hair','Face','Body') {
    foreach ($role in 'PositionCS','BlendCS') {
        $match=[regex]::Match($text,"(?ms)^\[ResourceRobin•Summeretto$part$role\][^\[]*?(?=^\[|\z)")
        if (!$match.Success) {throw "Original resource not found: $part$role"}
        $filename=[regex]::Match($match.Value,'(?im)^filename\s*=\s*(.+?)\s*$').Groups[1].Value
        $original=Join-Path $ini.DirectoryName $filename
        $copy=Join-Path $output $filename
        Copy-Item -LiteralPath $original -Destination $copy
        $record=Get-FileHash -LiteralPath $original
        if ((Get-FileHash -LiteralPath $copy).Hash -ne $record.Hash) {throw "Copy differs: $filename"}
        $records+=$record
        $match.Value
    }
}
$references=foreach ($part in 'Hair','Face','Body') {foreach ($role in 'PositionCS','BlendCS') {"ResourceSelected=ref ResourceRobin•Summeretto$part$role"}}
[IO.File]::WriteAllText((Join-Path $output 'mesh.ini'), ((@('[CommandListInputs]')+$references+'[ResourceSelected]'+$sections) -join "`n"))
$shader=Get-Item -LiteralPath (Join-Path $CoreRoot 'Shaders/MultiSkinning4VG.hlsl')
$records+=Get-FileHash -LiteralPath $shader.FullName
$source='GimiConfig.cpp','GimiHostConfig.cpp','GimiPlan.cpp','GimiCommands.cpp','GimiResources.cpp','GimiFormats.cpp','GimiIdentity.cpp','GimiDds.cpp','GimiDebugOverlay.cpp' |
    ForEach-Object {'"{0}/OptiScaler/mods/gimi/{1}"' -f $root,$_}
$hostSource=Join-Path $PSScriptRoot '../../OptiScaler/mods/gimi/tests/srmi_mesh_inputs.cpp'
$exe=Join-Path $output 'SrmiMeshInputs.exe'
$command='call "{0}" -no_logo -arch=x64 -host_arch=x64 && cl /nologo /MP4 /utf-8 /std:c++20 /EHsc /W4 /WX /wd4389 /O2 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /D_SILENCE_CXX20_U8PATH_DEPRECATION_WARNING /I"{1}/OptiScaler" /I"{1}/OptiScaler/include" /Fe:"{2}" /Fo:"{3}/" "{4}" {5} /link d3d11.lib dxgi.lib d3dcompiler.lib' -f $DevCmd,$root,$exe,$output,$hostSource,($source -join ' ')
& cmd.exe /d /s /c $command *> (Join-Path $output 'compile.log')
if ($LASTEXITCODE) {Get-Content (Join-Path $output 'compile.log') -Tail 16; throw 'Mesh fixture compilation failed'}
$cases=foreach ($driver in 'hardware','warp') {
    $log=Join-Path $output "$driver.log"
    & $exe $output $shader.FullName $driver > $log 2>&1
    if ($LASTEXITCODE) {Get-Content -LiteralPath $log -Tail 4; throw "Mesh fixture failed: $driver"}
    [pscustomobject]@{Driver=$driver;Measurements=@(Get-Content -LiteralPath $log)}
}
[pscustomobject]@{InputHashes=$records;HostSha256=(Get-FileHash $exe).Hash;SourceRoot=$root;RealGame=$false;WholePackage=$false;InterceptsDispatch=$false;Cases=$cases} |
    ConvertTo-Json -Depth 5 | Set-Content -LiteralPath (Join-Path $output 'results.json') -Encoding utf8NoBOM
$cases | Format-List
