#requires -Version 7.0
[CmdletBinding()]
param()

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$reader = Join-Path $PSScriptRoot 'Measure-GimiModelWindows.ps1'
$checks = 0
function Check($Condition, [string]$Message) {
    if (!$Condition) { throw $Message }
    ++$script:checks
}
function New-Report([string]$Prefix, [uint64]$Frame, [int]$Elapsed, [string]$Active = '-') {
    $begin = 1000000 + $Frame * 10000
    $gpuBegin = $begin + 1000
    $gpuEnd = $gpuBegin + $Elapsed * 1000
    $end = $gpuEnd + 1000
    $activeValid = ($Active -ne '-').ToString().ToLowerInvariant()
    "$Prefix R858 Reflex raw: pid=81744 frame=$Frame estimated=false raw_units=us report_frame_valid=true gpu_valid=true report_begin_us=$begin report_end_us=$end gpu_begin_us=$gpuBegin gpu_end_us=$gpuEnd gpu_ms=999 queue_ms=500 gpu_active_ms=$Active gpu_active_valid=$activeValid selection=latest_valid_completed report_api=d3d report_device=0x42 report_device_generation=1 present_source=native-boundary simulation_source=application submit_source=first-submit"
}

$scratch = Join-Path $PSScriptRoot '../../build/gimi-flicker-81744/ab'
$null = New-Item -ItemType Directory -Path $scratch -Force
$fixtureId = [guid]::NewGuid().ToString('N')
$log = Join-Path $scratch "synthetic-$fixtureId.log"
$manifestFile = Join-Path $scratch "synthetic-$fixtureId.json"
$params = @{ LogPath = $log; ExpectedPid = 81744; MinimumSamples = 3; OnStart = '2026-11-27T23:59:50+08:00'
    OnEnd = '2026-11-28T00:00:00+08:00'; OffStart = '2026-11-28T00:00:02+08:00'; OffEnd = '2026-11-28T00:00:10+08:00'
    LogStartDate = '2026-11-27'; LogUtcOffset = '+08:00' }
try {
    $on = New-Report '[23:59:50.000000] [I]' 1 4 '3'
    $cross = New-Report '[23:59:53.000000] [I]' 20 99 '97'
    $outsideAndOn = New-Report '[23:59:49.000000] [I]' 21 100 '90'
    $activeConflict = New-Report '[00:00:04.000000] [I]' 6 5 '3'
    @(
        $outsideAndOn
        $on
        $on.Replace('000000]', '500000]')
        (New-Report '[23:59:51.000000] [I]' 2 6 '5')
        (New-Report '[23:59:52.000000] [I]' 3 8 '7')
        ($outsideAndOn.Replace(':49.', ':52.'))
        $cross
        ((New-Report '[23:59:54.000000] [I]' 100 100 '98').Replace('pid=81744', 'pid=42'))
        ((New-Report '[23:59:54.000000] [I]' 101 100 '98').Replace('pid=81744 ', ''))
        ((New-Report '[23:59:55.000000] [I]' 102 100 '98').Replace('estimated=false', 'estimated=true'))
        ((New-Report '[23:59:56.000000] [I]' 103 100 '98').Replace('present_source=native-boundary', 'present_source=synthetic'))
        ((New-Report '[23:59:57.000000] [I]' 104 100 '98').Replace('present_source=native-boundary', 'present_source=unknown'))
        ((New-Report '[23:59:57.000000] [I]' 105 100 '98').Replace('submit_source=first-submit', 'submit_source=synthetic'))
        ((New-Report '[23:59:58.000000] [I]' 106 100 '98').Replace('gpu_valid=true', 'gpu_valid=false'))
        ((New-Report '[23:59:58.000000] [I]' 107 100 '98') -replace 'report_end_us=\d+', 'report_end_us=0')
        ((New-Report '[23:59:58.000000] [I]' 108 100 '98').Replace('report_device_generation=1', 'report_device_generation=0'))
        (New-Report '[00:00:00.000000] [I]' 22 95 '94')
        (New-Report "00:00:02.000000`tI`t" 4 2 '1')
        (New-Report '[2026-11-27T16:00:03Z] [I]' 5 3 'NaN')
        $activeConflict
        $on.Replace('000000]', '250000]')
        $activeConflict.Replace('gpu_active_ms=3', 'gpu_active_ms=4')
        ($cross.Replace('23:59:53.', '00:00:05.'))
        (New-Report '[00:00:10.000000] [I]' 23 96 '95')
        (New-Report 'missing-clock' 24 97 '96')
        '00:00:11.000000 I CallerCPU span op=gimiReadback pid=81744 frame=99 gpu_ms=999'
    ) | Set-Content -LiteralPath $log -Encoding utf8NoBOM
    $report = & $reader @params | ConvertFrom-Json -AsHashtable
    $windows = $report.ReportObservationWindows
    $counts = $report.Counts
    $delta = $report.ObservationPairs[0].OnMinusOff
    Check ($report.Schema -eq 'f6.gimi-model-windows.v2' -and $report.ExpectedPid -eq 81744) 'Version and requested PID must be explicit.'
    Check ($counts.ForeignPid -eq 1 -and $counts.UnboundPid -eq 1) 'Unbound or foreign rows must not contribute.'
    Check ($counts.NonBaseOrEstimated -eq 4 -and $counts.InvalidReport -eq 3) 'Reject estimates, unproven base markers, missing endpoints and device continuity.'
    Check ($counts.DuplicateReports -eq 5 -and $counts.ConflictingActiveReports -eq 1) 'Collapse duplicates including late prior-day lines and leave conflicting active duration unknown.'
    Check ($counts.AmbiguousObservationWindow -eq 3 -and $counts.OutsideWindows -eq 2 -and $counts.UnknownObservationTime -eq 1) 'Exclude cross-window, timestamp-less and half-open-end rows.'
    Check ($windows.On.UniqueReports -eq 3 -and $windows.Off.UniqueReports -eq 3) 'Convert bracket, TSV and offset-explicit prefixes; carry the date across midnight.'
    Check ($windows.On.ByDevice[0].ElapsedMs.P50 -eq 6 -and $windows.On.ByDevice[0].ElapsedMs.P95 -eq 8 -and $windows.On.ByDevice[0].ElapsedMs.P99 -eq 8) 'Compute nearest-rank elapsed percentiles from GPU endpoints, not GPU/queue aliases.'
    Check ($windows.On.ByDevice[0].ActiveMs.P50 -eq 5 -and $windows.On.ByDevice[0].ActiveMs.P95 -eq 7 -and $windows.On.ByDevice[0].ActiveMs.P99 -eq 7) 'Use independent, validated active percentiles.'
    Check ($windows.Off.ByDevice[0].ActiveMs.Samples -eq 1 -and $null -eq $windows.Off.ByDevice[0].ActiveMs.P50 -and $delta.ActiveMs.Status -eq 'unknown') 'A missing active metric must not erase elapsed samples or produce an active delta.'
    Check ($delta.ElapsedMs.P50 -eq 3 -and $delta.ElapsedMs.P95 -eq 3 -and $delta.ElapsedMs.P99 -eq 3) 'Compare sufficient observations from the same device generation only.'
    Check ($report.ActualFrameWindowAttribution.Status -eq 'unknown' -and $report.BaseFrameInterval.Status -eq 'unknown') 'Report observation must not claim actual frame wall-clock placement or base-frame cadence.'

    Add-Content -LiteralPath $log -Value ((New-Report '[2026-11-27T16:00:08+00:00] [I]' 4 20 '16').Replace('report_device_generation=1', 'report_device_generation=2'))
    $mixed = & $reader @params | ConvertFrom-Json -AsHashtable
    Check ($mixed.ReportObservationWindows.Off.UniqueReports -eq 4 -and $mixed.ReportObservationWindows.Off.ByDevice.Count -eq 2 -and
        $mixed.ObservationPairs[0].OnMinusOff.ElapsedMs.Status -eq 'unknown') 'Different generations cannot collapse on reused frame IDs or be pooled into an A/B delta.'

    $params.ExpectedPid = 321
    $empty = & $reader @params | ConvertFrom-Json -AsHashtable
    Check ($empty.ReportObservationWindows.On.UniqueReports -eq 0 -and $empty.ReportObservationWindows.Off.ByDevice.Count -eq 0 -and
        $empty.ObservationPairs[0].OnMinusOff.ElapsedMs.Status -eq 'unknown') 'No PID match must stay unknown.'

    $params.OffStart = '2026-11-27T23:59:55+08:00'
    $rejected = $false
    try { $null = & $reader @params } catch { $rejected = $_.Exception.Message -match 'must not overlap' }
    Check $rejected 'Overlapping On and Off windows must reject input.'

    $params.OffStart = '2026-11-28T00:00:02'
    $rejected = $false
    try { $null = & $reader @params } catch { $rejected = $_.Exception.Message -match 'explicit UTC offset' }
    Check $rejected 'Never guess the time zone of supplied bounds.'

    $manifest = @{ ExpectedPid = 81744; Windows = @(
        @{ Name = 'Off1'; Model = 'off'; Kind = 'steady'; Start = '2026-11-27T23:00:00+08:00'; End = '2026-11-27T23:00:03+08:00' }
        @{ Name = 'Turn'; Model = 'off'; Kind = 'first-turn'; Start = '2026-11-27T23:00:03+08:00'; End = '2026-11-27T23:00:04+08:00' }
        @{ Name = 'Switch'; Model = 'unknown'; Kind = 'switch'; Start = '2026-11-27T23:00:04+08:00'; End = '2026-11-27T23:00:05+08:00' }
        @{ Name = 'On1'; Model = 'on'; Kind = 'steady'; Start = '2026-11-27T23:00:05+08:00'; End = '2026-11-27T23:00:08+08:00' }
        @{ Name = 'Off2'; Model = 'off'; Kind = 'steady'; Start = '2026-11-27T23:00:08+08:00'; End = '2026-11-27T23:00:11+08:00' }
        @{ Name = 'On2'; Model = 'on'; Kind = 'steady'; Start = '2026-11-27T23:00:11+08:00'; End = '2026-11-27T23:00:14+08:00' }
    ) }
    $manifest | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath $manifestFile
    $elapsed = @(20, 29, 40, 100, 110, 41, 44, 51, 24, 30, 39, 41, 45, 52)
    $active = @(11, 15, 18, 22, 33, 12, 16, 28, 11, 20, 24, 13, 21, 27)
    $manifestArgs = @{ LogPath = $log; ExpectedPid = 81744; WindowManifest = $manifestFile; MinimumSamples = 3 }
    $manifestRows = @(for ($index = 0; $index -lt $elapsed.Count; $index++) {
        New-Report ('[2026-11-27T23:00:{0:00}+08:00] [I]' -f $index) ($index + 1) $elapsed[$index] $active[$index]
    })
    $manifestRows | Set-Content -LiteralPath $log
    $repeat = & $reader @manifestArgs | ConvertFrom-Json -AsHashtable
    $windows = $repeat.ReportObservationWindows
    Check ($repeat.ObservationPairs.Count -eq 2 -and $repeat.ObservationPairs[0].Off -eq 'Off1' -and
        $repeat.ObservationPairs[1].On -eq 'On2') 'Pair consecutive steady Off/On windows by chronology.'
    Check ($windows.Off1.ByDevice[0].ElapsedMs.Above40Share -eq 0 -and $windows.On1.ByDevice[0].ElapsedMs.Above40Share -eq 1 -and
        $windows.On2.ByDevice[0].ActiveMs.Above40Share -eq 0) 'Above40Share is strict, valid-metric-specific, and dimensionless.'
    Check ($windows.Turn.Kind -eq 'first-turn' -and $windows.Switch.Kind -eq 'switch' -and $windows.Turn.UniqueReports -eq 1 -and
        $windows.Switch.UniqueReports -eq 1 -and $windows.On1.ByDevice[0].ElapsedMs.P99 -eq 51) 'Report first turn and switch separately from the steady sample population.'
    Check ($repeat.SteadyRepeatability.ElapsedMs.P95.Status -eq 'repeated_increase' -and
        $repeat.SteadyRepeatability.ElapsedMs.Above40Share.Status -eq 'repeated_increase') 'Detect same-direction differences above same-state drift across both pairs.'
    Check ($repeat.SteadyRepeatability.ActiveMs.P50.Status -eq 'within_same_state_drift' -and
        $repeat.SteadyRepeatability.ActiveMs.Above40Share.Status -eq 'no_observed_difference') 'Avoid claiming differences masked by same-state drift or identical threshold shares.'
    @($manifestRows[0..10]; for ($index = 11; $index -le 13; $index++) {
        New-Report ('[2026-11-27T23:00:{0:00}+08:00] [I]' -f $index) ($index + 1) 20 '12'
    }) | Set-Content -LiteralPath $log
    $mixedDirection = & $reader @manifestArgs | ConvertFrom-Json -AsHashtable
    Check ($mixedDirection.SteadyRepeatability.ElapsedMs.P95.Status -eq 'mixed_or_flat') 'Opposite pair directions do not establish repeatability.'
    $manifestRows[0..10] | Set-Content -LiteralPath $log
    $incomplete = & $reader @manifestArgs | ConvertFrom-Json -AsHashtable
    Check ($incomplete.SteadyRepeatability.ElapsedMs.P95.Status -eq 'unknown') 'One eligible pair does not support repeated-window attribution.'

    $manifest.ExpectedPid = 417
    $manifest | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath $manifestFile
    $rejected = $false
    try { $null = & $reader @manifestArgs } catch { $rejected = $_.Exception.Message -match 'matching ExpectedPid' }
    Check $rejected 'A manifest captured for another PID must be rejected.'

    $manifest.ExpectedPid = 81744
    $manifest.Windows[5].Model = 'off'
    $manifest | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath $manifestFile
    $rejected = $false
    try { $null = & $reader @manifestArgs } catch { $rejected = $_.Exception.Message -match 'chronological Off/On/Off/On' }
    Check $rejected 'Do not silently interpret an invalid steady ordering as repeated Off/On.'
    "Measure-GimiModelWindows: $checks synthetic checks passed"
} finally {
    foreach ($file in $log, $manifestFile) {
        if (Test-Path -LiteralPath $file) { Remove-Item -LiteralPath $file }
    }
}
