#requires -Version 7.0
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Artifact,
    [Parameter(Mandatory)][string]$RuntimeDirectory,
    [string]$OutputDirectory = ('build/f6-presentation-' + (Get-Date -Format 'yyyyMMdd-HHmmss')),
    [switch]$Sentinel,
    [switch]$RawControl,
    [switch]$DetailRetention,
    [switch]$RequireStableNr,
    [switch]$FrameGeneration,
    [switch]$StarRailRecovery,
    [switch]$StarRailResize,
    [ValidateSet('Genshin','StarRail')][string]$FinishedPictureBridge
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$out = [IO.Path]::GetFullPath($OutputDirectory, $root)
if ($FinishedPictureBridge -and ($Sentinel -or $RawControl -or $DetailRetention -or $RequireStableNr -or $StarRailRecovery -or $StarRailResize)) {
    throw '-FinishedPictureBridge uses its own isolated fixture; do not combine it with source/resize/recovery controls'
}
if (Test-Path -LiteralPath $out) { throw 'Use a new fixture directory' }
$null = [IO.Directory]::CreateDirectory($out)
Copy-Item -LiteralPath $Artifact -Destination (Join-Path $out 'OptiScaler.dll')
$runtimeRoot = [IO.Path]::GetFullPath($RuntimeDirectory, $root)
foreach ($name in @('nvngx_dlss.dll','nvngx_dlssnr.dll','nvngx.dll_dlssnr.dll')) {
    # Immutable vendor binaries; avoid duplicating multi-GB NR models for
    # each observation group. Failure is explicit, with no silent copy fallback.
    $null = New-Item -ItemType HardLink -Path (Join-Path $out $name) -Target (Join-Path $runtimeRoot $name)
}
$streamline = Join-Path $RuntimeDirectory 'streamline'
if ($StarRailRecovery -or $StarRailResize) {
    $FrameGeneration = $true
    $streamline = Join-Path $RuntimeDirectory 'streamline-starrail-2.13'
    if (!(Test-Path -LiteralPath $streamline)) { throw 'StarRail 2.13 runtime directory missing' }
}
if ($FinishedPictureBridge -eq 'StarRail' -and $FrameGeneration) {
    $streamline = Join-Path $runtimeRoot 'streamline-starrail-2.13'
    if (!(Test-Path -LiteralPath $streamline)) { throw 'StarRail 2.13 runtime directory missing' }
}
if ($FrameGeneration -and (Test-Path -LiteralPath $streamline)) {
    foreach ($file in Get-ChildItem -LiteralPath $streamline -File -Recurse) {
        $relative = [IO.Path]::GetRelativePath($streamline, $file.FullName)
        $destination = Join-Path (Join-Path $out 'streamline') $relative
        $null = [IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($destination))
        $null = New-Item -ItemType HardLink -Path $destination -Target $file.FullName
    }
}
$exe = Join-Path $out $(if ($StarRailRecovery -or $StarRailResize -or $FinishedPictureBridge -eq 'StarRail') { 'StarRail.exe' } else { 'YuanShen.exe' })
$fg = if ($FrameGeneration) { 'true' } else { 'false' }
$nr = if ($Sentinel -or $RawControl -or $StarRailRecovery -or $StarRailResize) { 'false' } else { 'true' }
$detail = if ($DetailRetention) { 'true' } else { 'false' }
$genshinSource = if ($FinishedPictureBridge) { 'auto' } else { 'true' }
$bridgeNr = if ($FinishedPictureBridge) { "FinishedPicture=true`nReconstruction=true`nReconstructionHistoryMs=1000`nStarRailForceResident=false" } else { '' }
$ini = @"
[Upscalers]
Dx11Upscaler=dlss_12
[FrameGen]
Enabled=$fg
FGInput=Upscaler
FGOutput=DLSSG
External=false
[DlssNr]
Enabled=$nr
GenshinPresentPipeline=$genshinSource
PresentedTemporalDetail=$detail
$bridgeNr
[HoYoShade]
Enabled=false
[CAS]
Enabled=false
[OutputScaling]
Enabled=false
[Plugins]
Path=$out/plugins
LoadAsiPlugins=false
[Libraries]
OptiDllPath=$out
NvngxDlssPath=$out
[Menu]
DisableSplash=true
[Log]
LogLevel=0
LogToFile=true
OpenConsole=false
LogFileName=./OptiScaler.log
"@
[IO.File]::WriteAllText((Join-Path $out 'OptiScaler.ini'), $ini)
$source = Join-Path $root 'OptiScaler/inputs/tests/F6EvalReceiptHost.cpp'
$probePreflight = if ($FinishedPictureBridge) {
    @"
link.exe /dump /exports "$out/OptiScaler.dll" > "$out/exports.log"
if errorlevel 1 exit /b %errorlevel%
findstr /C:"F6_Test_SetPresentationProbe" "$out/exports.log" >nul
if errorlevel 1 (
    echo FinishedPictureBridge requires a dedicated test DLL built with F6PresentationProbe=true; production DLLs intentionally omit the probe.
    exit /b 3
)
"@
} else { '' }
$batch = @"
@echo off
call "D:/VS2022BuildTools/Common7/Tools/VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64
if errorlevel 1 exit /b %errorlevel%
$probePreflight
cl /nologo /utf-8 /std:c++20 /EHsc /Od /DF6_PRESENTATION_HOST /DNOMINMAX /I"$root/external/nvngx_dlss_sdk" "$source" /Fe:"$exe" /Fo:"$out/" /link d3d11.lib d3d12.lib dxgi.lib user32.lib gdi32.lib dwmapi.lib
exit /b %errorlevel%
"@
$compile = Join-Path $out 'compile.cmd'
[IO.File]::WriteAllText($compile, $batch.Replace("`r`n", "`n").Replace("`n", "`r`n"))
& cmd.exe /d /c $compile *> (Join-Path $out 'compile.log')
if ($LASTEXITCODE -ne 0) { Get-Content (Join-Path $out 'compile.log') -Tail 20; throw 'Host compile failed' }
$mode = if ($Sentinel) { 'present-sentinel' } elseif ($RawControl) { 'present-raw' } else { 'present' }
if ($RequireStableNr) { $mode += '-strict' }
if ($StarRailRecovery) { $mode = 'present-starrail-recovery' }
if ($StarRailResize) { $mode = 'present-starrail-resize' }
if ($FinishedPictureBridge) { $mode = 'present-finished-bridge' }
$p = Start-Process -FilePath $exe -ArgumentList @('OptiScaler.dll', $mode) -WorkingDirectory $out -WindowStyle Hidden -PassThru `
    -RedirectStandardOutput (Join-Path $out 'stdout.log') -RedirectStandardError (Join-Path $out 'stderr.log')
$null = $p.Handle
$complete = $p.WaitForExit(180000)
if (!$complete) { $p.Kill(); $p.WaitForExit() } # only this disposable fixture
$stdout = Get-Content -LiteralPath (Join-Path $out 'stdout.log') -Raw
$mode101 = @()
$verified = if ($FinishedPictureBridge) {
    if ($complete -and $p.ExitCode -eq 0 -and $stdout -match 'PASS bridge finished-picture writeback and repeat') {
        $writePattern = '(?m)^bridge-write evaluate=(\d+) present=(\d+) owner=(\d+) color=(\d+) queue=(\d+) fence=(\d+) fenceValue=(\d+) changed=1\r?$'
        $tracePattern = '\bNR mode 101 finished reconstruction: (?:algorithm=FB16 (?:implementation=endpoint-cross )?)?ordinal=(\d+) status=3 width=\d+ height=\d+ encoding=\d+ route=dx11-bridge endpointSerial=(\d+) owner=(\d+) color=(\d+) queue=(\d+) fence=(\d+) fenceValue=(\d+) captureSerial=\d+'
        $writes = [regex]::Matches($stdout, $writePattern)
        $trace = Get-Content -LiteralPath (Join-Path $out 'OptiScaler.log') -Raw
        $mode101 = @(foreach ($observed in [regex]::Matches($trace, $tracePattern)) {
            $matching = @($writes | Where-Object {
                $_.Groups[3].Value -eq $observed.Groups[3].Value -and $_.Groups[4].Value -eq $observed.Groups[4].Value -and
                $_.Groups[5].Value -eq $observed.Groups[5].Value -and $_.Groups[6].Value -eq $observed.Groups[6].Value -and
                $_.Groups[7].Value -eq $observed.Groups[7].Value
            })
            if ($matching.Count -eq 1) {
                [pscustomobject]@{ Evaluate = [uint64]$matching[0].Groups[1].Value; Present = [uint64]$matching[0].Groups[2].Value
                    NrSourceOrdinal = [uint64]$observed.Groups[1].Value; EndpointSerial = [uint64]$observed.Groups[2].Value }
            }
        })
    }
    $mode101.Count -gt 0
} elseif ($StarRailResize) {
    $stdout -match 'PASS StarRail production resize and 20 source Presents'
} elseif ($StarRailRecovery) {
    $trace = Get-Content -LiteralPath (Join-Path $out 'OptiScaler.log') -Raw
    $stdout -match 'PASS StarRail displayed two source frames' -and
        ([regex]::Matches($trace, 'StarRail FG resumed after retained Off retry').Count -eq 1) -and
        $trace -match 'StarRail teardown release Off:.*result=39 completedFence=[1-9]' -and
        $trace -match 'teardown complete: owned queue fence .*slFreeResources=eOk'
} else { $stdout -match 'PASS actual presentation observation' }
$result = [pscustomobject]@{
    Pass=($complete -and $p.ExitCode -eq 0 -and $verified)
    PID=$p.Id; Exit=$p.ExitCode; Timeout=(!$complete); Sentinel=[bool]$Sentinel; RawControl=[bool]$RawControl; DetailRetention=[bool]$DetailRetention; RequireStableNr=[bool]$RequireStableNr; RequestedFG=[bool]$FrameGeneration
    FinishedPictureBridge=$FinishedPictureBridge; Mode101EndpointMatches=@($mode101)
    ArtifactSHA256=(Get-FileHash -LiteralPath (Join-Path $out 'OptiScaler.dll')).Hash
    Runtime=(Get-FileHash -LiteralPath (Join-Path $out 'nvngx_dlssnr.dll')).Hash
    Path=$out
    Scope=$(if ($FinishedPictureBridge) { 'probe DLL: mode 101 route matched to queue-completed bridge writeback and pre-Present pixels; fresh/corrected contribution, SDK consumption and scanout unknown' } elseif ($StarRailResize) { 'production DLL source waitable and real same-size resize' } elseif ($StarRailRecovery) { 'isolated StarRail visible source pixels and resumed SDK Present' } else { 'isolated wrapper FG-input readback; generated/display pixels unknown' })
}
$result | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath (Join-Path $out 'result.json')
$result
if (!$result.Pass) { Get-Content -LiteralPath (Join-Path $out 'stderr.log') -Tail 10; throw 'Presentation fixture failed' }
