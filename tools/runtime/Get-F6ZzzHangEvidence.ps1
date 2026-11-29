#requires -Version 7.0
[CmdletBinding(DefaultParameterSetName = 'Offline')]
param(
    [Parameter(Mandatory)][ValidateRange(1,2147483647)][int]$ExpectedPid,
    [Parameter(Mandatory)][string]$Session,
    [Parameter(Mandatory)][string]$OptiLog,
    [Parameter(Mandatory)][string]$Config,
    [Parameter(Mandatory)][ValidateCount(1,4)][string[]]$UnityLog,
    [Parameter(Mandatory)][string]$UntilUtc,
    [Parameter(ParameterSetName = 'Offline')][ValidateCount(1,4)][string[]]$EventXml,
    [Parameter(Mandatory,ParameterSetName = 'Windows')][switch]$QueryWindowsEvents,
    [ValidatePattern('^[a-fA-F0-9]{64}$')][string]$RecordedDiskSha256,
    [ValidatePattern('^[a-zA-Z0-9_.-]+/[a-zA-Z0-9_.-]+$')][string]$BuildId,
    [ValidateRange(1,64)][int]$SampleLimit = 12,
    [string]$Output
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$culture = [Globalization.CultureInfo]::InvariantCulture
$timestamps = 'yyyy-MM-ddTHH:mm:ss.FFFFFFFZ'
$inputPaths = [Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)

function UtcText($Value) {
    if ($null -ne $Value) { $Value.UtcDateTime.ToString($timestamps,$culture) }
}

function Read-Artifact([string]$Path,[int]$MaxMiB) {
    $file = Get-Item -LiteralPath $Path
    if ($file -isnot [IO.FileInfo] -or $file.Length -gt $MaxMiB * 1MB) { throw "Not a file within the ${MaxMiB} MiB input limit: $Path" }
    $null = $inputPaths.Add($file.FullName)
    $stream = [IO.File]::Open($file.FullName,[IO.FileMode]::Open,[IO.FileAccess]::Read,[IO.FileShare]::Read)
    try {
        if ($stream.Length -gt $MaxMiB * 1MB) { throw "Input grew beyond the ${MaxMiB} MiB limit: $Path" }
        $file.Refresh()
        $length = $stream.Length
        $lastWrite = [datetimeoffset]$file.LastWriteTimeUtc
        $sha256 = [Security.Cryptography.SHA256]::Create()
        try { $hash = [BitConverter]::ToString($sha256.ComputeHash($stream)).Replace('-','') }
        finally { $sha256.Dispose() }
        $stream.Position = 0
        $reader = [IO.StreamReader]::new($stream,[Text.Encoding]::UTF8,$true)
        try { $text = $reader.ReadToEnd() } finally { $reader.Dispose() }
    } finally { $stream.Dispose() }
    [pscustomobject]@{ Name = $file.Name; Text = $text; Sha256 = $hash; Bytes = $length; LastWriteUtc = $lastWrite }
}

function Get-Fields([string]$Line,[string[]]$Allowed) {
    $fields = [ordered]@{}
    foreach ($token in [regex]::Matches($Line,'(?<!\S)([a-zA-Z0-9_]+)=([^\s;]+)')) {
        if ($token.Groups[1].Value -in $Allowed) { $fields[$token.Groups[1].Value] = $token.Groups[2].Value }
    }
    $fields
}

function Save-Sample($Queue,$Value,[int]$Limit = $SampleLimit) {
    if ($Queue.Count -eq $Limit) { $null = $Queue.Dequeue() }
    $Queue.Enqueue($Value)
}

function Report-Sample($Entry) {
    if ($null -ne $Entry) { [ordered]@{ Line = $Entry.Line; Utc = UtcText $Entry.When; Fields = $Entry.Fields } }
}

function Read-EventXml([string]$Text) {
    $settings = [Xml.XmlReaderSettings]::new()
    $settings.DtdProcessing = [Xml.DtdProcessing]::Prohibit
    $settings.MaxCharactersInDocument = 2MB
    $reader = [Xml.XmlReader]::Create([IO.StringReader]::new($Text),$settings)
    try {
        $document = [Xml.XmlDocument]::new()
        $document.XmlResolver = $null
        $document.Load($reader)
        return ,$document
    } finally { $reader.Dispose() }
}

function Manifest-Source([string]$Source,[string]$ManifestText) {
    if ($Source -notmatch '^@(\d+)[\\/](.+)$') { return $Source }
    $number = $Matches[1]; $relative = $Matches[2]
    $base = [regex]::Match($ManifestText,"(?m)^@$number=([^\r\n]+)")
    if ($base.Success) { return $base.Groups[1].Value.TrimEnd('\','/') + '\' + $relative }
}

function Compare-AbsolutePaths([string]$Reported,[string]$Manifested) {
    if ($Reported -and $Manifested -and [IO.Path]::IsPathFullyQualified($Reported) -and [IO.Path]::IsPathFullyQualified($Manifested)) {
        return $Reported.Replace('/','\') -ieq $Manifested.Replace('/','\')
    }
}

if ($UntilUtc -notmatch 'T\d\d:\d\d:\d\d(?:\.\d{1,7})?Z$') { throw 'UntilUtc must be an ISO-8601 UTC value ending in Z.' }
$until = [datetimeoffset]::Parse($UntilUtc,$culture)
$manifest = Read-Artifact $Session 1
$sessionMatch = [regex]::Match($manifest.Text,'(?m)^pid=(\d+) exe=ZenlessZoneZero(?:\.exe)? game=nap_cn(?:\s|$)')
$startMatch = [regex]::Match($manifest.Text,'(?m)^t0=([^\r\n]+)')
if (!$manifest.Text.StartsWith('HSH-SESSION 2') -or !$sessionMatch.Success -or [int]$sessionMatch.Groups[1].Value -ne $ExpectedPid -or !$startMatch.Success -or
    $startMatch.Groups[1].Value -notmatch '(?:Z|[+-]\d\d:\d\d)$') { throw 'Missing or conflicting ZZZ PID/offset-qualified start in the HSH-SESSION 2 manifest.' }
$start = [datetimeoffset]::Parse($startMatch.Groups[1].Value,$culture)
if ($until -le $start -or ($until - $start).TotalHours -gt 6) { throw 'The evidence window must end within six hours of the session start.' }
$nearStart = $start.AddSeconds(-5)
$log = Read-Artifact $OptiLog 128
$ini = Read-Artifact $Config 2
$manifestLog = [regex]::Match($manifest.Text,'(?im)^L \d+ ' + [regex]::Escape($log.Name) + ' ([^\r\n]+)')
$manifestConfig = [regex]::Match($manifest.Text,'(?im)^C \d+ ' + [regex]::Escape($ini.Name) + ' ([^\r\n]+)')
if (!$manifestLog.Success -or !$manifestConfig.Success) { throw 'OptiScaler log and INI must match the snapshot names declared in the selected session manifest.' }
$sections = @{ FrameGen = @('Enabled','External','FGInput','FGOutput'); DLSSG = @('InterpolationCount','OverrideInterpolationCount','ForceDMFG','OverrideForceDMFG','GeneratedFramePacing') }
$iniValues = [ordered]@{}; $section = ''; $activeLog = $null
foreach ($line in ($ini.Text -split '\r?\n')) {
    if ($line -match '^\s*\[([^\]]+)\]') { $section = $Matches[1]; continue }
    if ($line -notmatch '^\s*([A-Za-z][A-Za-z0-9_]*)\s*=\s*([^;]*?)\s*(?:;.*)?$') { continue }
    $key = $Matches[1]; $value = $Matches[2]
    if ($section -eq 'Log' -and $key -eq 'LogFileName') { $activeLog = $value.Trim('"') }
    if ($sections.ContainsKey($section) -and $key -in $sections[$section] -and $value -match '^[-a-zA-Z0-9_.]+$') {
        $iniValues["$section.$key"] = $value
    }
}
$activeLogMatches = Compare-AbsolutePaths $activeLog (Manifest-Source $manifestLog.Groups[1].Value $manifest.Text)
if ($activeLogMatches -eq $false) {
    throw 'The manifested OptiScaler log and the INI [Log] LogFileName point to different absolute paths.'
}

$pendingWait = @{}; $presentRows = [Collections.Generic.Queue[object]]::new(); $waitRows = [Collections.Generic.Queue[object]]::new()
$pacerRows = [Collections.Generic.Queue[object]]::new(); $localRows = [Collections.Generic.Queue[object]]::new()
$pidSet = [Collections.Generic.HashSet[int]]::new(); $startSet = [Collections.Generic.HashSet[long]]::new()
$commitSet = [Collections.Generic.HashSet[string]]::new(); $dispatch = $null; $fgConfiguration = $null; $fgCapability = $null; $lastSdk = $null; $runtimeIni = $null; $lineNumber = 0
$counts = [ordered]@{ DispatchOk = 0; SdkFenceTimeout = 0; SlowSdkPresent = 0; CorrelatedWait = 0; PacerFlushTimeout = 0 }
$reader = [IO.StringReader]::new($log.Text)
try { while ($null -ne ($line = $reader.ReadLine())) {
    ++$lineNumber
    if ($line -cnotmatch 'OptiScaler v|R040 HoYoShade startup|FGPresent (?:slow SDK Present|non-OK):|\[waitCPUFence\]|Pacer flush|DLSSG_Dx12::Dispatch Result: Ok|F6 FG (?:configuration|capability):|F6 ZZZ source SDK Present:|\bLocalPresent \d+') { continue }
    if ($line -notmatch '^\[(\d{2}:\d{2}:\d{2}(?:\.\d{1,7})?)\]') { continue }
    $logTime = [timespan]::Parse($Matches[1],$culture)
    $when = [datetimeoffset]::new($start.Date.Add($logTime),$start.Offset)
    if (($start - $when).TotalHours -gt 12) { $when = $when.AddDays(1) }
    if ($when -lt $nearStart -or $when -gt $until) { continue }
    if ($line -match 'OptiScaler v\S+ \(([a-fA-F0-9]{7,40})\) loaded') { $null = $commitSet.Add($Matches[1].ToLowerInvariant()); continue }
    if ($line -match 'R040 HoYoShade startup .*?"pid"\s*:\s*(\d+).*?"processStartFileTime"\s*:\s*"(\d+)"') {
        $null = $pidSet.Add([int]$Matches[1]); $null = $startSet.Add([long]$Matches[2])
        $startup = $line.Substring($line.IndexOf('{')) | ConvertFrom-Json -AsHashtable
        if ($startup['loaded'] -eq $true -and $startup['iniPath']) { $runtimeIni = $startup['iniPath'] }
        continue
    }
    $row = [pscustomobject]@{ Line = $lineNumber; When = $when; Fields = [ordered]@{} }
    if ($line -match 'FGPresent (?:slow SDK Present|non-OK):') {
        $row.Fields = Get-Fields $line @('pid','tid','sc','frame','flags','fallback','sdk_returned','sdk_wall_ms','hr','class')
        if (!$row.Fields.Contains('pid')) { continue }
        $null = $pidSet.Add([int]$row.Fields.pid)
        if ($row.Fields.pid -ne $ExpectedPid) { continue }
        if ($line.Contains('FGPresent slow SDK Present:')) { ++$counts.SlowSdkPresent }
        $wait = $pendingWait[[string]$row.Fields['tid']]
        if ($null -ne $wait -and $lineNumber - $wait.Line -le 32 -and ($when - $wait.When).TotalMilliseconds -ge 0 -and
            ($when - $wait.When).TotalMilliseconds -le 10 -and [double]$row.Fields['sdk_wall_ms'] + 5 -ge $wait.Fields.TimeoutMs -and
            $row.Fields['sdk_returned'] -ne 'false') {
            $row.Fields['SameThreadTimeout'] = Report-Sample $wait
            $pendingWait.Remove([string]$row.Fields['tid'])
            ++$counts.CorrelatedWait
        }
        Save-Sample $presentRows $row
    } elseif ($line -match 'SL Log: .*?\[tid:(\d+)\].*?\[waitCPUFence\] Wait on gpu fence timed out after (\d+)\s*ms value\s*[=:]?\s*(\d+)') {
        $row.Fields = [ordered]@{ Tid = [int]$Matches[1]; TimeoutMs = [int]$Matches[2]; Target = $Matches[3]; FenceAddress = $null; SignalQueue = $null }
        $pendingWait[[string]$row.Fields.Tid] = $row
        Save-Sample $waitRows $row
        ++$counts.SdkFenceTimeout
    } elseif ($line -match 'Pacer flush (?:has timed out|timeout)(?: on frame (\d+))?') {
        if ($Matches[1]) { $row.Fields['Frame'] = $Matches[1] }
        Save-Sample $pacerRows $row
        ++$counts.PacerFlushTimeout
    } elseif ($line.Contains('DLSSG_Dx12::Dispatch Result: Ok')) {
        $dispatch = $row; ++$counts.DispatchOk
    } elseif ($line.Contains('F6 FG configuration:')) {
        $row.Fields = Get-Fields $line @('source','requested_generated','attempted_generated','options_result','admission_result','submitted','accepted_known','accepted_generated','accepted_mode','configured_fixed_total','capability_known','raw_max_generated','sdk_interval_presented')
        $fgConfiguration = $row
    } elseif ($line.Contains('F6 FG capability:')) {
        $row.Fields = Get-Fields $line @('result','known','raw_max_generated','selectable_max_generated','dynamic_supported')
        $fgCapability = $row
    } elseif ($line.Contains('F6 ZZZ source SDK Present:')) {
        $row.Fields = Get-Fields $line @('frame','serial','sdk_frame','admitted','result','game_viewport','provider_viewport','gpu_complete','generated')
        $lastSdk = $row
    } elseif ($line -match '\bLocalPresent (\d+)') {
        $row.Fields['Frame'] = $Matches[1]; Save-Sample $localRows $row 64
    }
} } finally { $reader.Dispose() }
if ($pidSet.Count -ne 1 -or !$pidSet.Contains($ExpectedPid) -or $commitSet.Count -ne 1 -or $startSet.Count -gt 1) {
    throw 'OptiScaler log does not establish one matching PID and loaded commit in the session time window.'
}
$processStart = if ($startSet.Count -eq 1) { [datetimeoffset][datetime]::FromFileTimeUtc(@($startSet)[0]) }
if ($null -ne $processStart -and ($processStart - $start).Duration().TotalSeconds -gt 1) {
    throw 'OptiScaler process start does not match the session manifest.'
}
$activeIniMatches = Compare-AbsolutePaths $runtimeIni (Manifest-Source $manifestConfig.Groups[1].Value $manifest.Text)
if ($activeIniMatches -eq $false) { throw 'The INI snapshot source differs from the runtime-reported loaded INI path.' }

$unityCandidates = @(foreach ($path in $UnityLog) {
    $file = Read-Artifact $path 32
    $anchors = [regex]::Matches($file.Text,'(?m)^Compressed File Name (\d{4}-\d{2}-\d{2}T\d{2}-\d{2}-\d{2})\.zip\s*$')
    $anchor = if ($anchors.Count -eq 1) {
        [datetimeoffset]::ParseExact($anchors[0].Groups[1].Value,'yyyy-MM-ddTHH-mm-ss',$culture,[Globalization.DateTimeStyles]::AssumeUniversal)
    }
    $dx12 = $file.Text -match '(?m)^(?:Forcing GfxDevice: Direct3D 12|d3d12: loaded!)\s*$'
    $matchesRun = $null -ne $anchor -and ($anchor - $start).Duration().TotalSeconds -le 5 -and $anchor -le $until -and $dx12
    $withinCutoff = $null -ne $anchor -and $file.LastWriteUtc -ge $anchor -and $file.LastWriteUtc -le $until
    [pscustomobject]@{ File = $file; Anchor = $anchor; MatchesRun = $matchesRun; Dx12 = $dx12; WithinCutoff = $withinCutoff }
})
$unityMatches = @($unityCandidates | Where-Object MatchesRun)
$unityMap = $null; $unityHang = $null
if ($unityMatches.Count -eq 1 -and $unityMatches[0].WithinCutoff) {
    $lineNumber = 0
    foreach ($line in ($unityMatches[0].File.Text -split '\r?\n')) {
        ++$lineNumber
        if ($line -match '\[GPUCrash\] ID3D12Resource::Map \(timestamp query buffer\) failed \((0x[0-9a-f]+)\).*?device removed reason (0x[0-9a-f]+)') {
            $unityMap = [ordered]@{ Line = $lineNumber; MapResult = '0x' + $Matches[1].Substring(2).ToUpperInvariant(); DeviceReason = '0x' + $Matches[2].Substring(2).ToUpperInvariant(); ExactUtc = $null }
        }
        if ($line -match '\[GPUCrash\] GPU crash confirmed \(hang, reason=(0x[0-9a-f]+)\)') {
            $unityHang = [ordered]@{ Line = $lineNumber; DeviceReason = '0x' + $Matches[1].Substring(2).ToUpperInvariant(); ExactUtc = $null }
        }
    }
}

$eventLimit = 64
$eventDocuments = @(if ($QueryWindowsEvents) {
    foreach ($filter in @(@{LogName='Application';ProviderName='Application Hang';Id=1002},@{LogName='System';ProviderName='nvlddmkm';Id=153})) {
        $filter.StartTime = $nearStart.LocalDateTime; $filter.EndTime = $until.LocalDateTime
        try { $events = @(Get-WinEvent -FilterHashtable $filter -MaxEvents ($eventLimit + 1)) }
        catch { if ($_.FullyQualifiedErrorId -notlike 'NoMatchingEventsFound*') { throw }; $events = @() }
        if ($events.Count -gt $eventLimit) { throw 'Too many Windows events in the selected window; use a filtered event XML snapshot.' }
        foreach ($event in $events) { Read-EventXml $event.ToXml() }
    }
} else {
    foreach ($path in $EventXml) { Read-EventXml (Read-Artifact $path 2).Text }
})
$appHangs = [Collections.Generic.List[object]]::new(); $driverEvents = [Collections.Generic.List[object]]::new()
$eventCount = 0
foreach ($document in $eventDocuments) {
    foreach ($event in $document.SelectNodes('/*[local-name()="Event"] | /*[local-name()="Events"]/*[local-name()="Event"]')) {
        if (++$eventCount -gt 2 * $eventLimit) { throw 'Too many event records in the supplied evidence.' }
        $system = $event.SelectSingleNode('*[local-name()="System"]')
        if (!$system) { continue }
        $providerNode = $system.SelectSingleNode('*[local-name()="Provider"]/@Name')
        $idNode = $system.SelectSingleNode('*[local-name()="EventID"]')
        $recordNode = $system.SelectSingleNode('*[local-name()="EventRecordID"]')
        $timeNode = $system.SelectSingleNode('*[local-name()="TimeCreated"]/@SystemTime')
        $channelNode = $system.SelectSingleNode('*[local-name()="Channel"]')
        if (!$providerNode -or !$idNode -or !$recordNode -or !$timeNode -or !$channelNode -or $timeNode.Value -notmatch 'Z$') { continue }
        $eventWhen = [datetimeoffset]::Parse($timeNode.Value,$culture)
        if ($eventWhen -lt $nearStart -or $eventWhen -gt $until) { continue }
        $data = @($event.SelectNodes('*[local-name()="EventData"]/*[local-name()="Data"]'))
        $eventRow = [ordered]@{ Record = $recordNode.InnerText; Utc = UtcText $eventWhen }
        if ($providerNode.Value -eq 'Application Hang' -and $idNode.InnerText -eq '1002' -and $channelNode.InnerText -eq 'Application') {
            $pidNode = $data | Where-Object { $_.GetAttribute('Name') -eq 'ProcessId' } | Select-Object -First 1
            $imageNode = $data | Where-Object { $_.GetAttribute('Name') -in @('AppName','ExeFileName') -and $_.InnerText -match '(?:^|[\\/])ZenlessZoneZero(?:\.exe)?$' } | Select-Object -First 1
            $creationNode = $data | Where-Object { $_.GetAttribute('Name') -eq 'StartTime' } | Select-Object -First 1
            if (!$pidNode -or !$imageNode -or !$creationNode -or $creationNode.InnerText -notmatch '^0x[0-9a-f]{1,16}$' -or
                $pidNode.InnerText -notmatch '^(?:0x[0-9a-f]{1,8}|\d{1,10})$') { continue }
            $eventPid = if ($pidNode.InnerText.StartsWith('0x')) { [Convert]::ToInt64($pidNode.InnerText.Substring(2),16) } else { [long]$pidNode.InnerText }
            if ($eventPid -ne $ExpectedPid) { continue }
            try { $creation = [datetimeoffset][datetime]::FromFileTimeUtc([Convert]::ToInt64($creationNode.InnerText.Substring(2),16)) }
            catch [ArgumentOutOfRangeException] { continue }
            if (($null -ne $processStart -and $creation -ne $processStart) -or ($creation - $start).Duration().TotalSeconds -gt 1) { continue }
            $eventRow.Pid = $eventPid; $eventRow.ProcessStartUtc = UtcText $creation
            $appHangs.Add($eventRow)
        } elseif ($providerNode.Value -eq 'nvlddmkm' -and $idNode.InnerText -eq '153' -and $channelNode.InnerText -eq 'System') {
            $eventRow.Pid = $null
            $eventRow.GpuId = $null; $eventRow.Device = $null
            foreach ($item in $data) {
                if ($item.InnerText -match '^Error occurred on GPUID:\s*(\d+)$') { $eventRow.GpuId = [int]$Matches[1] }
                if ($item.InnerText -match '^\\Device\\Video(\d+)$') { $eventRow.Device = "Video$($Matches[1])" }
            }
            $eventRow.NearCorrelatedSdkPresent = @($presentRows | Where-Object { $_.Fields.Contains('SameThreadTimeout') -and ($_.When - $eventWhen).Duration().TotalSeconds -le 2 }).Count -gt 0
            $driverEvents.Add($eventRow)
        }
    }
}
$status = if (($unityHang -and $unityHang.DeviceReason -eq '0x887A0006') -or ($unityMap -and $unityMap.DeviceReason -eq '0x887A0006')) { 'GPU_HUNG' }
    elseif ($unityMap) { 'DEVICE_REMOVAL_OBSERVED' }
    elseif ($appHangs.Count) { 'APP_HANG_OBSERVED' }
    elseif ($counts.SdkFenceTimeout) { 'SDK_FENCE_TIMEOUT_OBSERVED' }
    else { 'NO_FAILURE_OBSERVED_IN_INPUTS' }
$report = [ordered]@{
    Pid = $ExpectedPid; StartUtc = UtcText $start; UntilUtc = UtcText $until; Classification = $status; FaultingQueueOrList = $null
    Opti = [ordered]@{ Commit = @($commitSet)[0]; LogSha256 = $log.Sha256; SessionSha256 = $manifest.Sha256; StartFileTimeVerified = $startSet.Count -eq 1; ConfiguredLogPathMatches = $activeLogMatches; LoadedIniPathMatches = $activeIniMatches; BuildId = $BuildId; RecordedDiskDllSha256 = $RecordedDiskSha256; LoadedDllSha256Verified = $false }
    Config = [ordered]@{ Sha256 = $ini.Sha256; Requested = $iniValues }
    FG = [ordered]@{ Counts = $counts; Capability = Report-Sample $fgCapability; Configuration = Report-Sample $fgConfiguration; LastDispatchOk = Report-Sample $dispatch; LastSourceSdkPresent = Report-Sample $lastSdk;
        SdkPresent = @($presentRows | ForEach-Object { Report-Sample $_ }); SdkFenceTimeout = @($waitRows | ForEach-Object { Report-Sample $_ }); PacerFlushTimeout = @($pacerRows | ForEach-Object { Report-Sample $_ });
        LocalPresent = @($localRows | Where-Object { $_.Fields.Frame -in @($presentRows | ForEach-Object { $_.Fields['frame'] }) } | ForEach-Object { Report-Sample $_ }) }
    Unity = [ordered]@{ Binding = if ($unityMatches.Count -gt 1) { 'Ambiguous' } elseif (!$unityMatches.Count) { 'Unmatched' } elseif (!$unityMatches[0].WithinCutoff) { 'SnapshotTimeOutsideWindow' } else { 'UniqueEmbeddedStartupUtcNearSessionStart' };
        Candidates = @($unityCandidates | ForEach-Object { [ordered]@{ Name = $_.File.Name; Sha256 = $_.File.Sha256; LastWriteUtc = UtcText $_.File.LastWriteUtc; StartupUtc = UtcText $_.Anchor; Dx12 = $_.Dx12; MatchesRun = $_.MatchesRun } }); TimestampQueryMap = $unityMap; HangConfirmed = $unityHang }
    Events = [ordered]@{ Source = if ($QueryWindowsEvents) { 'WindowsEventLog' } elseif ($EventXml) { 'SavedXml' } else { 'NotSupplied' }; ApplicationHang1002 = @($appHangs); Nvidia153 = @($driverEvents) }
    Limits = @('Unity attribution uses a unique embedded startup UTC near the launcher start, not a PID in Unity or Player/prev naming; its crash lines have no exact UTC.',
        'SDK Present S_OK is only a call result. A same-thread timeout is an adjacent observation, not identification of the SDK fence or the faulting queue. LocalPresent can be a physical output callback.',
        'Application Hang is PID and creation-time matched; NVIDIA 153 is system evidence without a game PID. Neither identifies a culprit. Requested and accepted FG do not prove generated/displayed frames.',
        'The INI SHA identifies the supplied session snapshot; the supplied disk DLL SHA is not verification of loaded bytes. No game, ETW, or registry changes were made.')
}
$json = $report | ConvertTo-Json -Depth 10
if ($Output) {
    $destination = [IO.Path]::GetFullPath($Output)
    if ($inputPaths.Contains($destination)) { throw 'Output must not replace an evidence input.' }
    $stream = [IO.File]::Open($destination,[IO.FileMode]::CreateNew,[IO.FileAccess]::Write,[IO.FileShare]::None)
    try {
        $writer = [IO.StreamWriter]::new($stream,[Text.UTF8Encoding]::new($false))
        try { $writer.WriteLine($json) } finally { $writer.Dispose() }
    } finally { $stream.Dispose() }
}
$json
