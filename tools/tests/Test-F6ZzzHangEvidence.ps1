#requires -Version 7.0
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$scriptPath = Join-Path $PSScriptRoot '../runtime/Get-F6ZzzHangEvidence.ps1'
$build = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../../build'))
$fixture = Join-Path $build ('zzz-hang-fixture-' + [guid]::NewGuid().ToString('N'))
$null = [IO.Directory]::CreateDirectory($fixture)
$createdFiles = [Collections.Generic.List[string]]::new()
$checks = 0

function Check($Condition,[string]$Description) {
    if (!$Condition) { throw $Description }
    ++$script:checks
}

function Create-Input([string]$Name,[string[]]$Lines) {
    $path = Join-Path $fixture $Name
    $createdFiles.Add($path)
    Set-Content -LiteralPath $path -Value $Lines -Encoding utf8
    $path
}

function Analyze($Options) {
    & $scriptPath @Options | ConvertFrom-Json -AsHashtable
}

function Refused($Options) {
    try { $null = Analyze $Options; return $false } catch { return $true }
}

function Hang-Event([int]$Target,[long]$Creation,[int]$Record) {
    $targetHex = '{0:x}' -f $Target; $creationHex = '{0:x}' -f $Creation
    "<Event><System><Provider Name='Application Hang'/><EventID>1002</EventID><TimeCreated SystemTime='2026-11-27T16:01:25Z'/><EventRecordID>$Record</EventRecordID><Execution ProcessID='99'/><Channel>Application</Channel></System><EventData><Data Name='AppName'>ZenlessZoneZero.exe</Data><Data Name='ProcessId'>0x$targetHex</Data><Data Name='StartTime'>0x$creationHex</Data></EventData></Event>"
}

try {
    $start = [datetimeoffset]'2026-11-27T23:59:55.250+08:00'
    $creation = $start.ToFileTime() + 1010
    $manifest = Create-Input 'session.txt' @('HSH-SESSION 2','t0=2026-11-27 23:59:55.250+08:00','pid=42 exe=ZenlessZoneZero.exe game=nap_cn hub=1.4.9',
        '@0=D:\fixture','L 05 opti.log D:\fixture\OptiScaler.log','C 14 cfg.ini @0\OptiScaler.ini','L 06 clean.log D:\fixture\OptiScaler.log','C 15 off.ini @0\OptiScaler.ini')
    $config = Create-Input 'cfg.ini' @('[FrameGen]','Enabled = true ; selected by user','External = false','FGInput = Upscaler','FGOutput = DLSSG',
        '[DLSSG]','InterpolationCount = 5','OverrideInterpolationCount = 5','[Log]','LogFileName = D:\fixture\OptiScaler.log','UserTag = private-fixture')
    $disabled = Create-Input 'off.ini' @('[FrameGen]','Enabled = false','External = false','FGInput = Upscaler','FGOutput = DLSSG','[Log]','LogFileName = D:\fixture\OptiScaler.log')
    $marker = '[23:59:55.345678] [I] R040 HoYoShade startup {"pid":42,"processStartFileTime":"' + $creation + '","loaded":true,"iniPath":"D:\\fixture\\OptiScaler.ini"}'
    $runtime = Create-Input 'opti.log' @('[23:59:55.341] [W] OptiScaler v0.1.29-final (abcdef1) loaded',$marker,
        '[00:00:01.020] [I] F6 FG capability: result=0 known=true raw_max_generated=5 selectable_max_generated=5 dynamic_supported=true; generated=UNKNOWN',
        '[00:00:01.021] [I] F6 FG configuration: source=114 requested_generated=5 attempted_generated=5 options_result=0 submitted=true accepted_known=true accepted_generated=5 configured_fixed_total=6; generated=UNKNOWN',
        '[00:00:07.203] [D] DLSSG_Dx12::Dispatch Result: Ok','[00:00:07.205] [D] LocalPresent 45',
        '[00:00:07.704910] [W] SL Log: [00-00-07][streamline][warn][tid:55][12s:10ms]d3d12.cpp:1427[waitCPUFence] Wait on gpu fence timed out after 500ms value 44',
        '[00:00:07.704920] [W] SL Log: [00-00-07][streamline][warn][tid:98][12s:10ms]d3d12.cpp:1427[waitCPUFence] Wait on gpu fence timed out after 500ms value 666',
        '[00:00:07.704980] [W] FGPresent slow SDK Present: pid=42 tid=55 sc=FADE frame=45 flags=200 fallback=false sdk_wall_ms=501.005 hr=0x00000000',
        '[00:00:08.205] [W] SL Log: [00-00-08][streamline][warn][tid:71][12s:10ms]dlfg.cpp:787[processFrame] Pacer flush has timed out on frame 45.')
    $clean = Create-Input 'clean.log' @('[23:59:55.341] [W] OptiScaler v0.1.29-final (abcdef1) loaded',$marker)
    $wrongManifest = Create-Input 'wrong-session.txt' ((Get-Content -LiteralPath $manifest) -replace 'C 14 cfg.ini @0\\OptiScaler.ini','C 14 cfg.ini @0\Other.ini')
    $sourceCrash = '[GPUCrash] ID3D12Resource::Map (timestamp query buffer) failed (0x887a0005) at D:\test\private.cpp:42; device removed reason 0x887a0006.'
    $confirm = '[GPUCrash] GPU crash confirmed (hang, reason=0x887a0006).'
    $targetUnity = Create-Input 'Player-prev.log' @('Compressed File Name 2026-11-27T15-59-56.zip','Forcing GfxDevice: Direct3D 12',$sourceCrash,$confirm)
    $otherUnity = Create-Input 'Player.log' @('Compressed File Name 2026-11-27T16-02-56.zip','Forcing GfxDevice: Direct3D 12',$sourceCrash,$confirm)
    $stableUnity = Create-Input 'saved-player.log' @('Compressed File Name 2026-11-27T15-59-56.zip','d3d12: loaded!')
    $wrongRenderer = Create-Input 'wrong-renderer.log' @('Compressed File Name 2026-11-27T15-59-56.zip','Forcing GfxDevice: Direct3D 11',$sourceCrash)
    [IO.File]::SetLastWriteTimeUtc($targetUnity,[datetime]'2026-11-27T16:01:15Z')
    [IO.File]::SetLastWriteTimeUtc($otherUnity,[datetime]'2026-11-27T16:03:15Z')
    [IO.File]::SetLastWriteTimeUtc($stableUnity,[datetime]'2026-11-27T16:01:15Z')
    $driverEvent = "<Event><System><Provider Name='nvlddmkm'/><EventID>153</EventID><EventRecordID>19</EventRecordID><TimeCreated SystemTime='2026-11-27T16:00:07.907Z'/><Execution ProcessID='4'/><Channel>System</Channel></System><EventData><Data>\Device\Video3</Data><Data>Error occurred on GPUID: 100</Data></EventData></Event>"
    $events = Create-Input 'events.xml' @('<Events xmlns="http://schemas.microsoft.com/win/2004/08/events/event">',
        (Hang-Event 42 $creation 17),(Hang-Event 43 $creation 18),(Hang-Event 42 ($creation - 500) 20),$driverEvent,
        $driverEvent.Replace('16:00:07.907Z','16:05:00Z').Replace('>19<','>21<'),'</Events>')
    $params = @{ ExpectedPid = 42; Session = $manifest; OptiLog = $runtime; Config = $config;
        UnityLog = @($otherUnity,$targetUnity); UntilUtc = '2026-11-27T16:01:30Z'; EventXml = @($events);
        RecordedDiskSha256 = ('A' * 64); BuildId = 'local/F6-ASI' }
    $report = Analyze $params
    $present = $report.FG.SdkPresent[0]
    Check ($report.Classification -eq 'GPU_HUNG' -and $report.Unity.Binding -eq 'UniqueEmbeddedStartupUtcNearSessionStart') 'Match UTC across rotation and retain GPU hang classification.'
    Check ($report.Unity.Candidates[0].MatchesRun -eq $false -and $report.Unity.Candidates[1].MatchesRun -eq $true) 'The Player/prev filename must not control the join.'
    Check ($report.Unity.TimestampQueryMap.Line -eq 3 -and $report.Unity.TimestampQueryMap.DeviceReason -eq '0x887A0006' -and
        $report.Unity.TimestampQueryMap.MapResult -eq '0x887A0005' -and $null -eq $report.Unity.TimestampQueryMap.ExactUtc) 'Preserve Map result and removed reason separately without inventing UTC.'
    Check (([datetimeoffset]$present.Utc).UtcDateTime.Hour -eq 16 -and $present.Fields.hr -eq '0x00000000' -and
        $present.Fields.SameThreadTimeout.Fields.Target -eq '44' -and $present.Fields.SameThreadTimeout.Fields.Tid -eq 55) 'Handle local midnight and bind a same-thread timeout, not a nearby worker.'
    Check ($report.FG.Counts.CorrelatedWait -eq 1 -and $report.FG.Counts.SdkFenceTimeout -eq 2 -and
        $report.FG.PacerFlushTimeout[0].Fields.Frame -eq '45' -and $null -eq $report.FaultingQueueOrList) 'Count independent SDK and pacer evidence without naming a faulting queue.'
    Check ($report.FG.LocalPresent.Count -eq 1 -and $report.FG.LocalPresent[0].Fields.Frame -eq '45') 'Retain physical/source ambiguous LocalPresent observations separately.'
    Check ($report.Events.ApplicationHang1002.Count -eq 1 -and $report.Events.ApplicationHang1002[0].Record -eq '17') 'Use EventData PID and exact process creation; reject other/reused PID records.'
    Check ($report.Events.Nvidia153.Count -eq 1 -and $report.Events.Nvidia153[0].NearCorrelatedSdkPresent -and
        $report.Events.Nvidia153[0].GpuId -eq 100 -and $null -eq $report.Events.Nvidia153[0].Pid) 'Keep within-window driver event as unowned system evidence.'
    Check ($report.Config.Requested['FrameGen.Enabled'] -eq 'true' -and $report.Config.Requested['DLSSG.InterpolationCount'] -eq '5' -and
        $report.FG.Configuration.Fields.accepted_generated -eq '5' -and $report.Opti.ConfiguredLogPathMatches -and $report.Opti.LoadedIniPathMatches) 'Separate captured INI requests from SDK acceptance and check the reported input path.'
    Check ($report.Config.Sha256 -eq (Get-FileHash -LiteralPath $config).Hash -and !$report.Opti.LoadedDllSha256Verified -and
        $report.Opti.RecordedDiskDllSha256 -eq ('A' * 64)) 'Report captured config bytes and keep disk DLL identity separate from loaded bytes.'
    Check (($report | ConvertTo-Json -Depth 10) -notmatch 'private-fixture|private\.cpp|D:\\fixture') 'Do not pass through arbitrary config fields or private stack/file paths.'

    $variant = $params.Clone(); $variant.UnityLog = @($targetUnity,$stableUnity)
    $ambiguous = Analyze $variant
    Check ($ambiguous.Unity.Binding -eq 'Ambiguous' -and $null -eq $ambiguous.Unity.TimestampQueryMap -and
        $ambiguous.Classification -eq 'APP_HANG_OBSERVED') 'Refuse to assign two matching same-window Unity logs.'
    $variant.UnityLog = @($otherUnity,$wrongRenderer)
    Check ((Analyze $variant).Unity.Binding -eq 'Unmatched') 'Do not bind rotated wrong-run data or the wrong renderer.'
    $variant = $params.Clone(); $variant.UnityLog = @($targetUnity); $variant.UntilUtc = '2026-11-27T16:00:10Z'
    $tooEarly = Analyze $variant
    Check ($tooEarly.Unity.Binding -eq 'SnapshotTimeOutsideWindow' -and $tooEarly.Classification -eq 'SDK_FENCE_TIMEOUT_OBSERVED') 'Do not overclaim before the Unity snapshot cutoff.'
    $variant = $params.Clone(); $variant.OptiLog = $clean; $variant.Config = $disabled; $variant.UnityLog = @($stableUnity); $variant.Remove('EventXml')
    $noFailure = Analyze $variant
    Check ($noFailure.Classification -eq 'NO_FAILURE_OBSERVED_IN_INPUTS' -and $noFailure.Config.Requested['FrameGen.Enabled'] -eq 'false' -and
        $null -eq $noFailure.FG.Configuration -and $noFailure.Events.Source -eq 'NotSupplied') 'Support FG-off B runs with no observed failure without claiming a pass.'
    $variant = $params.Clone(); $variant.ExpectedPid = 43
    Check (Refused $variant) 'Reject wrong PID before reading game logs.'
    $variant = $params.Clone(); $variant.Session = $wrongManifest
    Check (Refused $variant) 'Refuse the wrong INI source even if the supplied snapshot has the right name.'
    $variant = $params.Clone(); $variant.Output = $runtime
    Check (Refused $variant) 'Refuse to overwrite an evidence input.'
    $variant = $params.Clone(); $variant.EventXml = @(Create-Input 'dtd.xml' @('<!DOCTYPE r [ <!ENTITY item "X"> ]><Events>&item;</Events>'))
    Check (Refused $variant) 'Reject XML external-entity/DTD processing at the reader.'
    "F6 ZZZ hang evidence: $checks checks passed."
} finally {
    foreach ($path in $createdFiles) { Remove-Item -LiteralPath $path -Force }
    Remove-Item -LiteralPath $fixture -Force
}
