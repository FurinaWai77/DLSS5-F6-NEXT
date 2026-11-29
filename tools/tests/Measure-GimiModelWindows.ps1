#requires -Version 7.0
<#
.SYNOPSIS
  Summarize real Reflex base-frame reports observed in explicit same-PID Model on/off windows.
.DESCRIPTION
  Reads only the selected session log. Supply the start/end of both steady windows as
  ISO-8601 timestamps with offsets, not toggle instants. For OptiScaler's local time-only
  prefix, also supply that log's starting local date and fixed offset (e.g. +08:00).
  Both windows are half-open. A log timestamp identifies report observation only; this
  producer does not relate Reflex endpoints to wall clock, so actual-frame A/B is unknown.
  Alternatively pass a manifest with the same PID and four steady Off/On/Off/On windows.
  Optional first-turn and switch windows in the manifest do not enter steady comparisons.
#>
[CmdletBinding(DefaultParameterSetName = 'Pair')]
param(
    [Parameter(Mandatory)][string]$LogPath,
    [Parameter(Mandatory)][ValidateRange(1, [int]::MaxValue)][int]$ExpectedPid,
    [Parameter(Mandatory, ParameterSetName = 'Pair')][string]$OnStart,
    [Parameter(Mandatory, ParameterSetName = 'Pair')][string]$OnEnd,
    [Parameter(Mandatory, ParameterSetName = 'Pair')][string]$OffStart,
    [Parameter(Mandatory, ParameterSetName = 'Pair')][string]$OffEnd,
    [Parameter(Mandatory, ParameterSetName = 'Manifest')][string]$WindowManifest,
    [string]$LogStartDate,
    [string]$LogUtcOffset,
    [ValidateRange(1, [int]::MaxValue)][int]$MinimumSamples = 30,
    [string]$OutputJson
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$culture = [Globalization.CultureInfo]::InvariantCulture
$offsetTimestamp = '\d{4}-\d{2}-\d{2}T\d{2}:\d{2}:\d{2}(?:\.\d{1,7})?(?:Z|[+-]\d{2}:\d{2})'
$rawTag = 'R858 Reflex raw:'
$metrics = 'ElapsedMs', 'ActiveMs'
$statistics = 'P50', 'P95', 'P99', 'Above40Share'

function Read-OffsetTime([string]$Text) {
    $parsed = [datetimeoffset]::MinValue
    if ($Text -cmatch "^$offsetTimestamp$" -and [datetimeoffset]::TryParse($Text, $culture,
        [Globalization.DateTimeStyles]::None, [ref]$parsed)) { return $parsed.ToUniversalTime() }
}

$windowBounds = [ordered]@{}
function Add-Window([string]$Name, [string]$Model, [string]$Kind, [string]$Start, [string]$Finish) {
    if ($Name -notmatch '^[A-Za-z0-9_-]+$' -or $Name -in 'unknown', 'outside' -or $windowBounds.Contains($Name) -or
        $Kind -notin 'steady', 'first-turn', 'switch' -or $Model -notin 'on', 'off', 'unknown' -or
        ($Kind -eq 'steady' -and $Model -eq 'unknown')) { throw "Invalid or duplicate window: $Name." }
    $begin = Read-OffsetTime $Start
    $end = Read-OffsetTime $Finish
    if ($null -eq $begin -or $null -eq $end -or $begin -ge $end) {
        throw "$Name needs increasing ISO-8601 times with an explicit UTC offset."
    }
    $windowBounds[$Name] = @{ Name = $Name; Begin = $begin; End = $end
        Model = $Model.ToLowerInvariant(); Kind = $Kind.ToLowerInvariant() }
}

if ($WindowManifest) {
    $manifest = [Text.Json.JsonDocument]::Parse((Get-Content -Raw -LiteralPath $WindowManifest))
    try {
        if ($manifest.RootElement.GetProperty('ExpectedPid').GetInt32() -ne $ExpectedPid) {
            throw 'Window manifest requires the matching ExpectedPid.'
        }
        foreach ($window in $manifest.RootElement.GetProperty('Windows').EnumerateArray()) {
            Add-Window ($window.GetProperty('Name').GetString()) ($window.GetProperty('Model').GetString()) `
                ($window.GetProperty('Kind').GetString()) ($window.GetProperty('Start').GetString()) ($window.GetProperty('End').GetString())
        }
    } finally { $manifest.Dispose() }
} else {
    Add-Window 'On' 'on' 'steady' $OnStart $OnEnd
    Add-Window 'Off' 'off' 'steady' $OffStart $OffEnd
}
$chronological = @($windowBounds.Values | Sort-Object Begin)
for ($index = 1; $index -lt $chronological.Count; $index++) {
    if ($chronological[$index].Begin -lt $chronological[$index - 1].End) { throw 'Observation windows must not overlap.' }
}
$steady = @($chronological | Where-Object { $_.Kind -eq 'steady' })
if ($WindowManifest -and ($steady.Count -ne 4 -or ($steady.Model -join '/') -ne 'off/on/off/on')) {
    throw 'The steady windows must be chronological Off/On/Off/On.'
}

$localDate = $null
if ($LogStartDate -or $LogUtcOffset) {
    $date = [datetime]::MinValue
    if (![datetime]::TryParseExact($LogStartDate, 'yyyy-MM-dd', $culture, [Globalization.DateTimeStyles]::None,
        [ref]$date) -or $LogUtcOffset -notmatch '^[+-]\d{2}:\d{2}$' -or
        $null -eq (Read-OffsetTime "${LogStartDate}T00:00:00$LogUtcOffset")) {
        throw 'Time-only logs need both LogStartDate (YYYY-MM-DD) and LogUtcOffset (±HH:mm).'
    }
    $localDate = $date.Date
}

function Read-UInt64([string]$Text) {
    $parsed = [uint64]0
    if ([uint64]::TryParse($Text, [Globalization.NumberStyles]::None, $culture, [ref]$parsed) -and
        $parsed -ne 0 -and $parsed -ne [uint64]::MaxValue) { return $parsed }
}

function Measure-Samples($Values) {
    $sorted = @($Values | Sort-Object)
    $above40 = @($sorted | Where-Object { $_ -gt 40 }).Count
    $result = [ordered]@{ Status = 'unknown'; Samples = $sorted.Count; P50 = $null; P95 = $null; P99 = $null
        Above40Count = $above40; Above40Share = $null }
    if ($sorted.Count -ge $MinimumSamples) {
        $result.Status = 'observed'
        $result.Above40Share = $above40 / $sorted.Count
        foreach ($percentile in 50, 95, 99) {
            $rank = [int][math]::Ceiling($sorted.Count * $percentile / 100.0)
            $result["P$percentile"] = $sorted[$rank - 1]
        }
    }
    return $result
}

$item = Get-Item -LiteralPath $LogPath
if ($item -isnot [IO.FileInfo]) { throw 'LogPath must identify one file.' }
if ($OutputJson -and [IO.Path]::GetFullPath($OutputJson, (Get-Location).ProviderPath) -eq $item.FullName) {
    throw 'OutputJson must not overwrite the input log.'
}
$samples = @{}
$counts = [ordered]@{ ReflexRows = 0; UnboundPid = 0; ForeignPid = 0; NonBaseOrEstimated = 0
    InvalidReport = 0; UnknownObservationTime = 0; DuplicateReports = 0; AmbiguousObservationWindow = 0
    ConflictingActiveReports = 0; OutsideWindows = 0 }
$previousClock = $null
foreach ($line in [IO.File]::ReadLines($item.FullName)) {
    $tagStart = $line.IndexOf($rawTag, [StringComparison]::Ordinal)
    $observedAt = $null
    if ($tagStart -ge 0 -and $line -cmatch "^\[?(?<stamp>$offsetTimestamp)(?:\]|\s)") {
        $observedAt = Read-OffsetTime $Matches.stamp
    } elseif ($null -ne $localDate -and $line -match '^\[?(?<clock>\d{2}:\d{2}:\d{2}\.\d{1,7})(?:\]|\t)') {
        $clockText = $Matches.clock
        $clock = [timespan]::Zero
        if ([timespan]::TryParseExact($clockText, 'c', $culture, [ref]$clock) -and $clock.Days -eq 0) {
            $observationDate = $localDate
            if ($null -ne $previousClock -and ($previousClock - $clock).TotalHours -gt 12) {
                $localDate = $localDate.AddDays(1)
                $observationDate = $localDate
                $previousClock = $clock
            } elseif ($localDate -gt $date.Date -and $null -ne $previousClock -and ($clock - $previousClock).TotalHours -gt 12) {
                $observationDate = $localDate.AddDays(-1)
            } elseif ($null -eq $previousClock -or $clock -gt $previousClock) {
                $previousClock = $clock
            }
            if ($tagStart -ge 0) {
                $dateText = $observationDate.ToString('yyyy-MM-dd', $culture)
                $observedAt = Read-OffsetTime "${dateText}T${clockText}$LogUtcOffset"
            }
        }
    }
    if ($tagStart -lt 0) { continue }
    $counts.ReflexRows++
    $fields = @{}
    foreach ($field in [regex]::Matches($line.Substring($tagStart + $rawTag.Length), '(?<!\S)(?<key>[a-z_]+)=(?<value>\S+)')) {
        $fields[$field.Groups['key'].Value] = $field.Groups['value'].Value
    }
    $rowPid = Read-UInt64 $fields['pid']
    if ($null -eq $rowPid) { $counts.UnboundPid++; continue }
    if ($rowPid -ne $ExpectedPid) { $counts.ForeignPid++; continue }
    if ($fields['estimated'] -cne 'false' -or $fields['selection'] -cne 'latest_valid_completed' -or
        $fields['present_source'] -cnotin 'application', 'native-boundary' -or
        'synthetic' -cin ($fields['simulation_source'], $fields['submit_source'], $fields['present_source'])) {
        $counts.NonBaseOrEstimated++
        continue
    }
    $frame = Read-UInt64 $fields['frame']
    $reportBegin = Read-UInt64 $fields['report_begin_us']
    $reportEnd = Read-UInt64 $fields['report_end_us']
    $gpuBegin = Read-UInt64 $fields['gpu_begin_us']
    $gpuEnd = Read-UInt64 $fields['gpu_end_us']
    $generation = Read-UInt64 $fields['report_device_generation']
    $api = $fields['report_api']
    $deviceAddress = $fields['report_device']
    if ($fields['raw_units'] -cne 'us' -or $fields['report_frame_valid'] -cne 'true' -or
        $fields['gpu_valid'] -cne 'true' -or $null -eq $frame -or $null -eq $reportBegin -or
        $null -eq $reportEnd -or $null -eq $gpuBegin -or $null -eq $gpuEnd -or $gpuEnd -le $gpuBegin -or
        $gpuBegin -lt $reportBegin -or $gpuEnd -gt $reportEnd -or $null -eq $generation -or
        $api -cnotin 'd3d', 'vulkan' -or $deviceAddress -notmatch '^0x[0-9a-f]{1,16}$' -or $deviceAddress -match '^0x0+$') {
        $counts.InvalidReport++
        continue
    }
    $deviceId = "${api}:$($deviceAddress.ToLowerInvariant()):$generation"
    $key = "$deviceId|$frame|$reportBegin|$reportEnd|$gpuBegin|$gpuEnd"
    $elapsed = ($gpuEnd - $gpuBegin) / 1000.0
    $active = $null
    $number = 0.0
    if ($api -ceq 'd3d' -and $fields['gpu_active_valid'] -ceq 'true' -and [double]::TryParse($fields['gpu_active_ms'],
        [Globalization.NumberStyles]::Float, $culture, [ref]$number) -and
        [double]::IsFinite($number) -and $number -gt 0 -and $number -le $elapsed) { $active = $number }

    $bucket = 'outside'
    if ($null -eq $observedAt) {
        $counts.UnknownObservationTime++
        $bucket = 'unknown'
    } else {
        foreach ($window in $chronological) {
            if ($observedAt -ge $window.Begin -and $observedAt -lt $window.End) {
                $bucket = $window.Name
                break
            }
        }
    }
    if ($samples.ContainsKey($key)) {
        $counts.DuplicateReports++
        $sample = $samples[$key]
        $null = $sample.Buckets.Add($bucket)
        if ($null -ne $active -and !$sample.ActiveConflict) {
            if ($null -ne $sample.Active -and $sample.Active -ne $active) {
                $sample.Active = $null
                $sample.ActiveConflict = $true
                $counts.ConflictingActiveReports++
            } else { $sample.Active = $active }
        }
    } else {
        $buckets = [Collections.Generic.HashSet[string]]::new()
        $null = $buckets.Add($bucket)
        $samples[$key] = @{ Buckets = $buckets; Device = $deviceId; Elapsed = $elapsed
            Active = $active; ActiveConflict = $false }
    }
}

$windowSamples = @{}
foreach ($name in $windowBounds.Keys) { $windowSamples[$name] = [Collections.Generic.List[object]]::new() }
foreach ($sample in $samples.Values) {
    if ($sample.Buckets.Count -gt 1 -or $sample.Buckets.Contains('unknown')) { $counts.AmbiguousObservationWindow++; continue }
    if ($sample.Buckets.Contains('outside')) { $counts.OutsideWindows++; continue }
    foreach ($bucket in $sample.Buckets) {
        $windowSamples[$bucket].Add($sample)
    }
}

$observations = [ordered]@{}
foreach ($window in $chronological) {
    $name = $window.Name
    $rows = $windowSamples[$name]
    $devices = @($rows | ForEach-Object { $_.Device } | Sort-Object -Unique)
    $byDevice = @($devices | ForEach-Object {
        $device = $_
        $deviceRows = @($rows | Where-Object { $_.Device -eq $device })
        [ordered]@{ Device = $device; Samples = $deviceRows.Count
            ElapsedMs = (Measure-Samples ($deviceRows | ForEach-Object { $_.Elapsed }))
            ActiveMs = (Measure-Samples ($deviceRows | ForEach-Object { $_.Active } | Where-Object { $null -ne $_ })) }
    })
    $observations[$name] = [ordered]@{ Model = $window.Model; Kind = $window.Kind; StartUtc = $window.Begin.ToString('O')
        EndUtc = $window.End.ToString('O'); UniqueReports = $rows.Count; ByDevice = $byDevice }
}

function Compare-Pair([string]$Off, [string]$On) {
    $offDevices = $observations[$Off].ByDevice
    $onDevices = $observations[$On].ByDevice
    $matchedDevice = $offDevices.Count -eq 1 -and $onDevices.Count -eq 1 -and $offDevices[0].Device -eq $onDevices[0].Device
    $comparison = [ordered]@{}
    foreach ($metric in $metrics) {
        $delta = [ordered]@{ Status = 'unknown'; P50 = $null; P95 = $null; P99 = $null; Above40Share = $null }
        if ($matchedDevice) {
            $modelOn = $onDevices[0][$metric]
            $modelOff = $offDevices[0][$metric]
            if ($modelOn.Status -eq 'observed' -and $modelOff.Status -eq 'observed') {
                $delta.Status = 'observed'
                foreach ($stat in $statistics) { $delta[$stat] = [math]::Round($modelOn[$stat] - $modelOff[$stat], 6) }
            }
        }
        $comparison[$metric] = $delta
    }
    return [ordered]@{ Off = $Off; On = $On; Device = $(if ($matchedDevice) { $onDevices[0].Device }); OnMinusOff = $comparison }
}

$repeatability = $null
if ($WindowManifest) {
    $pairs = @((Compare-Pair $steady[0].Name $steady[1].Name), (Compare-Pair $steady[2].Name $steady[3].Name))
    $repeatability = [ordered]@{}
    foreach ($metric in $metrics) {
        $byStatistic = [ordered]@{}
        foreach ($stat in $statistics) {
            $status = 'unknown'
            $sameStateDrift = $null
            if ($pairs[0].Device -and $pairs[0].Device -eq $pairs[1].Device -and
                $pairs[0].OnMinusOff[$metric].Status -eq 'observed' -and $pairs[1].OnMinusOff[$metric].Status -eq 'observed') {
                $first = $pairs[0].OnMinusOff[$metric][$stat]
                $second = $pairs[1].OnMinusOff[$metric][$stat]
                $values = @($steady | ForEach-Object { $observations[$_.Name].ByDevice[0][$metric][$stat] })
                $sameStateDrift = [math]::Round([math]::Max([math]::Abs($values[2] - $values[0]), [math]::Abs($values[3] - $values[1])), 6)
                $status = if ($first -eq 0 -and $second -eq 0) { 'no_observed_difference' }
                    elseif ([math]::Sign($first) -ne [math]::Sign($second)) { 'mixed_or_flat' }
                    elseif ([math]::Min([math]::Abs($first), [math]::Abs($second)) -le $sameStateDrift) { 'within_same_state_drift' }
                    elseif ($first -gt 0) { 'repeated_increase' } else { 'repeated_decrease' }
            }
            $byStatistic[$stat] = @{ Status = $status; MaxSameStateDrift = $sameStateDrift }
        }
        $repeatability[$metric] = $byStatistic
    }
} else {
    $pairs = @((Compare-Pair 'Off' 'On'))
}

$result = [ordered]@{ Schema = 'f6.gimi-model-windows.v2'; Log = $item.FullName; ExpectedPid = $ExpectedPid; WindowManifest = $WindowManifest
    LogStartDate = $LogStartDate; LogUtcOffset = $LogUtcOffset
    MinimumSamplesPerMetric = $MinimumSamples; PercentileMethod = 'nearest-rank'; Counts = $counts
    ReportObservationWindows = $observations; ObservationPairs = $pairs; SteadyRepeatability = $repeatability
    ActualFrameWindowAttribution = @{ Status = 'unknown'; Reason = 'No Reflex report-to-wall-clock mapping or sample-age bound.' }
    BaseFrameInterval = @{ Status = 'unknown'; Reason = 'Sampled GPU report durations or observation spacing are not consecutive base-frame intervals or FPS.' }
    Boundaries = @(
        'Real completed Reflex GPU reports with application or native base present marker provenance only; not FG presentations, GPU queue wait, MI cost, or input-to-photon latency.'
        'Each window uses caller-recorded steady Model state and log observation wall time, not the actual frame time. Samples are rate-limited by the producer, not every rendered frame.'
        'Duplicates are matched by device generation, frame and full report/GPU endpoints. Reports also observed outside a window, in another window, or without a clock are not attributed to that window.'
        'Elapsed comes from SDK GPU endpoints. Active comes independently from the SDK when valid. Missing or insufficient samples stay unknown; device generations are never pooled.'
        'Above40Share is the fraction of valid metric samples strictly above 40 ms, not a frame-time or display threshold. Repeatability requires two same-direction deltas larger than the maximum observed drift between same-state windows; descriptive only, not causality or statistical significance.'
    ) }
$json = $result | ConvertTo-Json -Depth 10
if ($OutputJson) { $json | Set-Content -LiteralPath $OutputJson -Encoding utf8NoBOM }
$json
