#requires -Version 7.0
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$DirectStorageSdkRoot,
    [Parameter(Mandatory)][string]$OutputRoot,
    [string]$DevCmd='D:/VS2022BuildTools/Common7/Tools/VsDevCmd.bat'
)
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
$root=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$output=[IO.Path]::GetFullPath($OutputRoot)
$include=Join-Path ([IO.Path]::GetFullPath($DirectStorageSdkRoot)) 'native/include'
if (!(Test-Path -LiteralPath (Join-Path $include 'dstorage.h'))) { throw 'DirectStorage SDK headers not found' }
$null=[IO.Directory]::CreateDirectory($output)
$sources=@('mods/textures/tests/texture_pack.cpp','mods/textures/MiTextureStorage.cpp','mods/textures/MiTexturePayload.cpp',
    'mods/gimi/GimiDds.cpp','mods/gimi/GimiFormats.cpp','mods/gimi/GimiConfig.cpp','mods/gimi/GimiHostConfig.cpp') |
    ForEach-Object {'"' + (Join-Path "$root/OptiScaler" $_) + '"'}
$command='call "{0}" -no_logo -arch=x64 -host_arch=x64 && cl /nologo /utf-8 /std:c++20 /EHsc /W4 /WX /wd4191 /O2 /DWIN32_LEAN_AND_MEAN /DNOMINMAX /D_SILENCE_CXX20_U8PATH_DEPRECATION_WARNING /DMI_DIRECTSTORAGE_SDK /DMI_TEXTURE_PACKER /I"{1}/OptiScaler" /I"{2}" /Fe:"{3}/F6TexturePacker.exe" /Fo:"{3}/" {4} /link d3d12.lib d3d11.lib dxgi.lib shell32.lib uuid.lib' -f $DevCmd,$root,$include,$output,($sources -join ' ')
& cmd.exe /d /s /c $command
if ($LASTEXITCODE) { throw 'F6 texture packer compilation failed' }
