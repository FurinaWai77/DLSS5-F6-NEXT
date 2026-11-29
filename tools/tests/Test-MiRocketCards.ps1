#requires -Version 7.0
[CmdletBinding()]
param(
    [string]$OutputRoot,
    [string]$RocketPackage,
    [string]$ModAsi,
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
    "$root/OptiScaler/mods/gimi/GimiPlan.cpp"
    "$root/OptiScaler/mods/gimi/GimiCommands.cpp"
    "$root/OptiScaler/mods/gimi/GimiUserState.cpp"
    "$imgui/imgui.cpp"
    "$imgui/imgui_draw.cpp"
    "$imgui/imgui_widgets.cpp"
    "$imgui/imgui_tables.cpp"
    "$imgui/misc/freetype/imgui_freetype.cpp"
)
$splitDefine = ''
if ($ModAsi) {
    $sources += "$root/OptiScaler/mods/MiAsiHost.cpp"
    $splitDefine = '/MD /DF6_MI_HOST'
    Copy-Item -LiteralPath $ModAsi -Destination (Join-Path $output 'F6Mod.asi')
} elseif (Test-Path -LiteralPath (Join-Path $output 'F6Mod.asi')) {
    throw 'Use an output directory without a staged F6Mod.asi for the static test.'
}
$quotedSources = $sources | ForEach-Object { '"{0}"' -f $_ }
$command = 'call "{0}" -no_logo -arch=x64 -host_arch=x64 && cl /nologo /utf-8 /std:c++20 /EHsc /W3 /Od /DNOMINMAX /D_SILENCE_CXX20_U8PATH_DEPRECATION_WARNING /DIMGUI_DISABLE_WIN32_FUNCTIONS /DIMGUI_DISABLE_DEFAULT_SHELL_FUNCTIONS {6} /I"{1}/OptiScaler" /I"{1}/OptiScaler/include" /I"{2}" /I"{1}/external/freetype" /I"{1}/external/simpleini" /Fo:"{3}/" /Fe:"{4}" {5} /link "{1}/external/freetype/freetype.lib" shell32.lib ole32.lib uuid.lib' -f $DevCmd,$root,$imgui,$output,$exe,($quotedSources -join ' '),$splitDefine
& cmd.exe /d /s /c $command *> (Join-Path $output 'compile.log')
if ($LASTEXITCODE -ne 0) {
    Get-Content -LiteralPath (Join-Path $output 'compile.log')
    throw 'MI Rocket card test compilation failed'
}
$previousTemp = $env:TEMP
$previousTmp = $env:TMP
try {
    $fixtureTemp = [IO.Directory]::CreateDirectory((Join-Path $output 'fixture-temp')).FullName
    $env:TEMP = $env:TMP = $fixtureTemp
    & $exe
    if ($LASTEXITCODE -ne 0) { throw 'MI Rocket card test failed' }
    if ($ModAsi) {
        Push-Location -LiteralPath $output
        try {
            & $exe --mod-asi-abi
            if ($LASTEXITCODE -ne 0) { throw 'Mod ASI ABI test failed' }
        } finally { Pop-Location }
        $missing = Join-Path $output ('missing-asi-' + [Guid]::NewGuid().ToString('N'))
        $null = [IO.Directory]::CreateDirectory($missing)
        $missingExe = Join-Path $missing 'MiRocketCardsTests.exe'
        Copy-Item -LiteralPath $exe -Destination $missingExe
        & $missingExe --missing-mod-asi
        if ($LASTEXITCODE -ne 0) { throw 'Missing Mod ASI test failed' }
    }
} finally {
    $env:TEMP = $previousTemp
    $env:TMP = $previousTmp
}
if ($RocketPackage) {
    & $exe (Get-Item -LiteralPath $RocketPackage).FullName
    if ($LASTEXITCODE -ne 0) { throw 'Actual Rocket catalog test failed' }
}
