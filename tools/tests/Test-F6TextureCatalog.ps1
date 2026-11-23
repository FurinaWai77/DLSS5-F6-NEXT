#requires -Version 7.0
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$MiniIni,
    [Parameter(Mandatory)][string]$CoreIni,
    [Parameter(Mandatory)][string]$OutputRoot,
    [string]$DevCmd='D:/VS2022BuildTools/Common7/Tools/VsDevCmd.bat'
)
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
$root=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$output=[IO.Path]::GetFullPath($OutputRoot)
$null=[IO.Directory]::CreateDirectory($output)
$sources=@('mods/textures/tests/catalog.cpp','mods/textures/MiTextureCatalog.cpp','mods/gimi/GimiConfig.cpp','mods/gimi/GimiHostConfig.cpp') |
    ForEach-Object {'"' + (Join-Path "$root/OptiScaler" $_) + '"'}
$command='call "{0}" -no_logo -arch=x64 -host_arch=x64 && cl /nologo /utf-8 /std:c++20 /EHsc /W4 /WX /O2 /DWIN32_LEAN_AND_MEAN /DNOMINMAX /D_SILENCE_CXX20_U8PATH_DEPRECATION_WARNING /I"{1}/OptiScaler" /Fe:"{2}/F6TextureCatalogTest.exe" /Fo:"{2}/" {3}' -f $DevCmd,$root,$output,($sources -join ' ')
& cmd.exe /d /s /c $command *> (Join-Path $output 'compile.log')
if($LASTEXITCODE){Get-Content -LiteralPath (Join-Path $output 'compile.log'); throw 'Texture catalog test compilation failed'}
& (Join-Path $output 'F6TextureCatalogTest.exe') (Resolve-Path -LiteralPath $MiniIni).Path (Resolve-Path -LiteralPath $CoreIni).Path $output
if($LASTEXITCODE){throw 'Texture catalog test failed'}
