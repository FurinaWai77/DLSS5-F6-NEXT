#requires -Version 7.4
[CmdletBinding()]
param([Parameter(Mandatory)][string]$CorePath)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../../..'))
$core = (Get-Item -LiteralPath $CorePath).FullName
if ((Get-FileHash -LiteralPath $core).Hash -notin @('3C981B4E0F85441AC3A3E91F8FBEC9CC0526DFC6E4F6AA83FFAE121E14BDA8D3', '0CEE63F9C9F13F3AC909C5B4903F4DBB4B719A7AB3B4F13B0DEAF83C814B94F7')) { throw 'Pinned core identity differs' }
$runId = [guid]::NewGuid().ToString('N')
$output = [IO.Directory]::CreateDirectory((Join-Path $root "build/owned-runtime-tests-$runId")).FullName
$fixture = [IO.Directory]::CreateDirectory((Join-Path $env:TEMP "f6-owned-runtime-tests-$runId")).FullName
$config = @'
[GENERAL]
EffectSearchPaths=.
TextureSearchPaths=.
PresetPath=.\test-preset.ini
[OVERLAY]
TutorialProgress=4
'@
[IO.File]::WriteAllText((Join-Path $fixture 'ReShade.ini'), $config)
[IO.File]::WriteAllText((Join-Path $fixture 'Sibling.ini'), $config.Replace('test-preset.ini','sibling-preset.ini'))
[IO.File]::WriteAllText((Join-Path $fixture 'sibling-preset.ini'), "Techniques=`nTechniqueSorting=`n")
[IO.File]::WriteAllText((Join-Path $fixture 'test-preset.ini'), "Techniques=`nTechniqueSorting=`n")
$compile = @"
@echo off
call "D:/VS2022BuildTools/Common7/Tools/VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++20 /EHsc /MD /utf-8 /DNOMINMAX /I"$root/OptiScaler" /I"$root/OptiScaler/include" /I"$root/external/simpleini" "$PSScriptRoot/HoYoShadeSatelliteEditorTests.cpp" /Fe:satellite-editor-tests.exe
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++20 /EHsc /MD /utf-8 /DNOMINMAX /DHOYOSHADE_OWNED_RUNTIME_TEST /DHOYOSHADE_OWNED_RUNTIME_STANDALONE /I"$root/OptiScaler" "$root/OptiScaler/integration/HoYoShadeOwnedRuntime.cpp" "$PSScriptRoot/HoYoShadeOwnedRuntimeTests.cpp" /Fe:owned-runtime-tests.exe /link d3d12.lib dxgi.lib user32.lib
exit /b %errorlevel%
"@
[IO.File]::WriteAllText((Join-Path $output 'compile.cmd'), $compile.Replace("`r`n", "`n").Replace("`n", "`r`n"))
Push-Location -LiteralPath $output
try {
    & cmd.exe /d /c compile.cmd *> compile.log
    if ($LASTEXITCODE) {
        Get-Content -LiteralPath compile.log -Tail 30
        throw 'Owned runtime tests failed to compile'
    }
    $testExe = Join-Path $fixture 'owned-runtime-tests.exe'
    & ./satellite-editor-tests.exe
    if ($LASTEXITCODE) { throw 'Satellite editor tests failed' }
    Copy-Item -LiteralPath (Join-Path $output 'owned-runtime-tests.exe') -Destination $testExe
    $process = Start-Process -FilePath $testExe -ArgumentList ('"{0}" "{1}"' -f $core, $fixture) -WorkingDirectory $fixture `
        -Environment @{ LOCALAPPDATA = $fixture } -WindowStyle Hidden -PassThru `
        -RedirectStandardOutput (Join-Path $output 'result.log') -RedirectStandardError (Join-Path $output 'error.log')
    try {
        if (!$process.WaitForExit(45000)) {
            $process.Kill()
            $process.WaitForExit()
            throw 'Owned runtime tests timed out'
        }
        Get-Content -LiteralPath result.log, error.log -Tail 30
        if ($process.ExitCode) { throw "Owned runtime tests exited $($process.ExitCode)" }
        Write-Output "Receipt: $output"
    } finally { $process.Dispose() }
} finally { Pop-Location }
