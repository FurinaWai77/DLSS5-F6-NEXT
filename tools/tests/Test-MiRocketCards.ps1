#requires -Version 7.0
[CmdletBinding()]
param(
    [string]$OutputRoot,
    [string]$RocketPackage,
    [string]$DevCmd = 'D:/VS2022BuildTools/Common7/Tools/VsDevCmd.bat'
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$output = if ($OutputRoot) { [IO.Path]::GetFullPath($OutputRoot) } else { Join-Path $root 'build/mi-rocket-cards' }
$null = [IO.Directory]::CreateDirectory($output)
$imgui = Join-Path $root 'OptiScaler/include/imgui'
$exe = Join-Path $output 'MiRocketCardsTests.exe'
$sources = @(
    "$root/OptiScaler/menu/tests/MiRocketCardsTests.cpp"
    "$root/OptiScaler/mods/gimi/MiRocketCatalog.cpp"
    "$root/OptiScaler/mods/gimi/GimiConfig.cpp"
    "$root/OptiScaler/mods/gimi/GimiHostConfig.cpp"
    "$imgui/imgui.cpp"
    "$imgui/imgui_draw.cpp"
    "$imgui/imgui_widgets.cpp"
    "$imgui/imgui_tables.cpp"
    "$imgui/misc/freetype/imgui_freetype.cpp"
) | ForEach-Object { '"{0}"' -f $_ }
$command = 'call "{0}" -no_logo -arch=x64 -host_arch=x64 && cl /nologo /utf-8 /std:c++20 /EHsc /W3 /Od /DNOMINMAX /D_SILENCE_CXX20_U8PATH_DEPRECATION_WARNING /DIMGUI_DISABLE_WIN32_FUNCTIONS /DIMGUI_DISABLE_DEFAULT_SHELL_FUNCTIONS /I"{1}/OptiScaler" /I"{1}/OptiScaler/include" /I"{2}" /I"{1}/external/freetype" /Fo:"{3}/" /Fe:"{4}" {5} /link "{1}/external/freetype/freetype.lib"' -f $DevCmd,$root,$imgui,$output,$exe,($sources -join ' ')
& cmd.exe /d /s /c $command *> (Join-Path $output 'compile.log')
if ($LASTEXITCODE -ne 0) {
    Get-Content -LiteralPath (Join-Path $output 'compile.log')
    throw 'MI Rocket card test compilation failed'
}
& $exe
if ($LASTEXITCODE -ne 0) { throw 'MI Rocket card test failed' }
if ($RocketPackage) {
    & $exe (Get-Item -LiteralPath $RocketPackage).FullName
    if ($LASTEXITCODE -ne 0) { throw 'Actual Rocket catalog test failed' }
}
