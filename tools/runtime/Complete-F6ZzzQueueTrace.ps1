#requires -Version 7.0
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Capture,
    [Parameter(Mandatory)][string]$Session,
    [string]$UnityDirectory,
    [string]$OptiLogName,
    [ValidateCount(1,4)][string[]]$EventXml
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$culture = [Globalization.CultureInfo]::InvariantCulture
$jsonOptions = @{ AsHashtable = $true; NoEnumerate = $true }
if ((Get-Command ConvertFrom-Json).Parameters.ContainsKey('DateKind')) { $jsonOptions.DateKind = 'String' }

function Read-Json([string]$Text) {
    $document = ConvertFrom-Json -InputObject $Text @jsonOptions
    if ($document -isnot [Collections.IDictionary]) { throw 'Expected a JSON object.' }
    $document
}

function Utc-Text([datetimeoffset]$Instant) {
    $Instant.UtcDateTime.ToString('o', $culture)
}

function Read-Timestamp($Value, [string]$Pattern, [string]$Label) {
    if ($Value -isnot [string] -or $Value -cnotmatch $Pattern) { throw "Invalid $Label timestamp." }
    [datetimeoffset]::Parse($Value, $culture)
}

function Get-File([string]$Path) {
    $file = Get-Item -LiteralPath $Path
    if ($file -isnot [IO.FileInfo] -or ($file.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        throw "Expected a regular file: $Path"
    }
    $file
}

function Get-Sha256([IO.Stream]$Stream) {
    $sha256 = [Security.Cryptography.SHA256]::Create()
    try { [BitConverter]::ToString($sha256.ComputeHash($Stream)).Replace('-', '') }
    finally { $sha256.Dispose() }
}

function Save-Artifact([IO.FileInfo]$File, [string]$Name, [long]$MaxBytes) {
    $target = Join-Path $staging $Name
    $inputStream = [IO.File]::Open($File.FullName, 'Open', 'Read', 'Read')
    try {
        $size = $inputStream.Length
        if ($size -eq 0 -or $size -gt $MaxBytes) { throw "Unexpected size for artifact: $($File.Name)" }
        $lastWrite = [IO.File]::GetLastWriteTimeUtc($File.FullName)
        $outputStream = [IO.File]::Open($target, 'CreateNew', 'Write', 'None')
        $written.Add($target)
        try { $inputStream.CopyTo($outputStream) } finally { $outputStream.Dispose() }
    } finally { $inputStream.Dispose() }
    [IO.File]::SetLastWriteTimeUtc($target, $lastWrite)
    $snapshot = [IO.File]::Open($target, 'Open', 'Read', 'Read')
    try { $hash = Get-Sha256 $snapshot } finally { $snapshot.Dispose() }
    [ordered]@{ Name = $Name; Bytes = $size; LastWriteUtc = Utc-Text $lastWrite; Sha256 = $hash }
}

function Write-JsonFile([string]$Name, [string]$Json) {
    $path = Join-Path $staging $Name
    $stream = [IO.File]::Open($path, 'CreateNew', 'Write', 'None')
    $written.Add($path)
    try {
        $writer = [IO.StreamWriter]::new($stream, [Text.UTF8Encoding]::new($false))
        try { $writer.WriteLine($Json) } finally { $writer.Dispose() }
    } finally { $stream.Dispose() }
}

function Full-SourcePath($Path) {
    if ($Path -isnot [string] -or ![IO.Path]::IsPathFullyQualified($Path)) { throw 'Expected an absolute source path.' }
    [IO.Path]::GetFullPath($Path)
}

function Resolve-ManifestSource([string]$Source) {
    if ($Source -match '^@(?<key>\d+)[\\/](?<relative>.+)$') {
        $relative = $Matches.relative
        $anchor = [regex]::Matches($manifestText, '(?m)^@' + $Matches.key + '=([^\r\n]+)')
        if ($anchor.Count -ne 1 -or [IO.Path]::IsPathRooted($relative)) { throw 'Missing or ambiguous HSH source path base.' }
        $Source = [IO.Path]::Combine((Full-SourcePath $anchor[0].Groups[1].Value), $relative)
    }
    Full-SourcePath $Source
}

function Read-OptiStartup([string]$Path) {
    $reader = [IO.File]::OpenText($Path)
    $startup = $null
    try {
        while ($null -ne ($line = $reader.ReadLine())) {
            $marker = $line.IndexOf('R040 HoYoShade startup {', [StringComparison]::Ordinal)
            if ($marker -lt 0) { continue }
            if ($null -ne $startup) { throw 'Multiple OptiScaler startup records in the selected log snapshot.' }
            $startup = Read-Json $line.Substring($marker + 'R040 HoYoShade startup '.Length)
        }
    } finally { $reader.Dispose() }
    $startup
}

function Match-ConfiguredLog([string]$IniText, [string]$IniSource, $Entry) {
    $settings = @{}
    $section = ''
    foreach ($line in ($IniText -split '\r?\n')) {
        if ($line -match '^\s*\[([^\]]+)\]') { $section = $Matches[1].Trim(); continue }
        if ($section -ne 'Log' -or $line -notmatch '^\s*(LogFileName|SingleFile)\s*=\s*([^;]*)') { continue }
        if ($settings.ContainsKey($Matches[1])) { throw 'Ambiguous settings in the INI [Log] section.' }
        $settings[$Matches[1]] = $Matches[2].Trim().Trim('"')
    }
    $configured = $settings['LogFileName']
    if (!$configured -or $configured -eq 'auto') { $configured = 'OptiScaler.log' }
    if (![IO.Path]::IsPathRooted($configured)) {
        $configured = [IO.Path]::Combine([IO.Path]::GetDirectoryName($IniSource), [IO.Path]::GetFileName($configured))
    }
    $configured = Full-SourcePath ([IO.Path]::ChangeExtension($configured, '.log'))
    if ($configured -ine (Resolve-ManifestSource $Entry.Source)) { throw 'The INI [Log] LogFileName does not match the manifested log source.' }
    if ($settings['SingleFile'] -notin @($null, '', 'auto', 'true', 'false')) { throw 'Unrecognized INI [Log] SingleFile setting.' }
    $sources = [regex]::Matches($manifestText, '(?m)^alias=' + [regex]::Escape($Entry.Name) + ' path=(.+?) lastWriteUtc=([^\r\n]+)\r?$')
    if (!$sources.Count) {
        if ($settings['SingleFile'] -eq 'false') { throw 'Missing final source receipt for the rolling OptiScaler log.' }
        return
    }
    $lastSource = $sources[$sources.Count - 1]
    $actual = Full-SourcePath $lastSource.Groups[1].Value
    $actualTime = Read-Timestamp $lastSource.Groups[2].Value $offsetPattern 'OptiScaler log source'
    if ($actualTime -lt $started -or $actualTime -gt $cutoff) { throw 'The final OptiScaler log source write is outside the session window.' }
    if ($settings['SingleFile'] -eq 'false') {
        $prefix = [IO.Path]::Combine([IO.Path]::GetDirectoryName($configured), [IO.Path]::GetFileNameWithoutExtension($configured))
        if ($actual -notmatch ('^' + [regex]::Escape($prefix) + '_[0-9]+\.log$')) { throw 'Unexpected rolling OptiScaler log source.' }
    } elseif ($actual -ine $configured) { throw 'The recorded OptiScaler snapshot source differs from the configured log.' }
}

$captureFile = Get-File $Capture
$sessionFile = Get-File $Session
if ($captureFile.Name -ine 'capture.json' -or $sessionFile.Name -ine 'session.txt') { throw 'Specify capture.json and one ended session.txt.' }
$bundleName = 'evidence-' + [datetime]::UtcNow.ToString('yyyyMMdd-HHmmss', $culture) + '-' + [guid]::NewGuid().ToString('N')
$staging = Join-Path $captureFile.DirectoryName ('.' + $bundleName + '.pending')
$destination = Join-Path $captureFile.DirectoryName $bundleName
$written = [Collections.Generic.List[string]]::new()
$artifacts = [Collections.Generic.List[object]]::new()
$utcPattern = '^\d{4}-\d\d-\d\dT\d\d:\d\d:\d\d(?:\.\d{1,7})?Z$'
$offsetPattern = '^\d{4}-\d\d-\d\d[ T]\d\d:\d\d:\d\d(?:\.\d{1,7})?(?:Z|[+-]\d\d:\d\d)$'
$null = [IO.Directory]::CreateDirectory($staging)

try {
    $artifacts.Add((Save-Artifact $captureFile 'capture-receipt.json' 1MB))
    $receipt = Read-Json ([IO.File]::ReadAllText((Join-Path $staging 'capture-receipt.json')))
    $targetPid = 0
    $creation = [long]0
    if (($receipt['Version'] -isnot [int] -and $receipt['Version'] -isnot [long]) -or $receipt['Version'] -ne 1 -or
        $receipt['Status'] -isnot [string] -or $receipt['Status'] -cne 'TRACE_SAVED' -or
        $receipt['TraceFile'] -isnot [string] -or $receipt['TraceFile'] -cne 'gpu.etl' -or
        $receipt['TraceSha256'] -isnot [string] -or $receipt['TraceSha256'] -notmatch '^[A-Fa-f0-9]{64}$' -or
        ($receipt['Pid'] -isnot [int] -and $receipt['Pid'] -isnot [long]) -or ![int]::TryParse($receipt['Pid'], [ref]$targetPid) -or $targetPid -lt 1 -or
        $receipt['ProcessStartFileTimeUtc'] -isnot [string] -or $receipt['ProcessStartFileTimeUtc'] -notmatch '^[1-9][0-9]{0,18}$' -or
        ![long]::TryParse($receipt['ProcessStartFileTimeUtc'], [ref]$creation) -or
        $receipt['LoadedDllSha256Verified'] -isnot [bool] -or $receipt['LoadedDllSha256Verified']) {
        throw 'Invalid saved ZZZ trace receipt; expected a PID, exact creation FILETIME and ETL hash, not a loaded DLL hash.'
    }
    $recordedDiskHash = $receipt['DiskDllSha256']
    if ($null -ne $recordedDiskHash -and ($recordedDiskHash -isnot [string] -or $recordedDiskHash -notmatch '^[A-Fa-f0-9]{64}$' -or
        $receipt['DiskDllPath'] -isnot [string] -or ![IO.Path]::IsPathFullyQualified($receipt['DiskDllPath']))) { throw 'Invalid on-disk DLL observation.' }
    $processStart = [datetimeoffset][datetime]::FromFileTimeUtc($creation)
    $traceStart = Read-Timestamp $receipt['TraceStartUtc'] $utcPattern 'trace start'
    $traceEnd = Read-Timestamp $receipt['TraceEndUtc'] $utcPattern 'trace end'
    if ($traceStart -lt $processStart -or $traceEnd -le $traceStart) { throw 'The trace window starts before the target process or has no duration.' }

    $artifacts.Add((Save-Artifact $sessionFile 'session.txt' 1MB))
    $manifestText = [IO.File]::ReadAllText((Join-Path $staging 'session.txt'))
    $pidRows = [regex]::Matches($manifestText, '(?m)^pid=([^\r\n]+)')
    $startRows = [regex]::Matches($manifestText, '(?m)^t0=([^\r\n]+)')
    if ($manifestText -cnotmatch '\AHSH-SESSION 2\r?\n' -or $pidRows.Count -ne 1 -or $startRows.Count -ne 1 -or
        $pidRows[0].Groups[1].Value -notmatch '^(\d+) exe=ZenlessZoneZero(?:\.exe)? game=nap_cn(?:\s|$)' -or [int]$Matches[1] -ne $targetPid) {
        throw 'The launcher session is not a unique matching ZZZ PID.'
    }
    $started = Read-Timestamp $startRows[0].Groups[1].Value $offsetPattern 'session start'
    if (($started - $processStart).Duration().TotalSeconds -gt 1) { throw 'The launcher start does not match the trace creation FILETIME.' }
    $snapshots = [regex]::Matches($manifestText, '(?m)^s ([^\r\n]+)')
    $exitPattern = '^\d+ \+(\d+(?:\.\d+)?) 收尾：(?:游戏进程退出|定时快照发现进程已退出|轻量后台检测到游戏退出)(?:（退出码 -?\d+）)?$'
    if (!$snapshots.Count -or $snapshots[$snapshots.Count - 1].Groups[1].Value -notmatch $exitPattern) {
        throw 'The launcher did not record a terminal game exit snapshot. Do not use a live or manually exported session.'
    }
    $exitElapsed = [double]::Parse($Matches[1], $culture)
    $ended = $started.AddSeconds($exitElapsed)
    $cutoff = $ended.AddMilliseconds(100)
    if ($exitElapsed -le 0 -or ($cutoff - $started).TotalHours -gt 6 -or $traceEnd -le $started -or $traceStart -ge $ended) {
        throw 'The closed launcher session and trace do not have a valid overlapping window.'
    }

    $names = [Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
    $entries = @(foreach ($row in [regex]::Matches($manifestText, '(?im)^([LC]) \d+ (opti-[^\r\n]+?-OptiScaler\.log|cfg-[^\r\n]+?-OptiScaler\.ini) ([^\r\n]+)')) {
        $kind = $row.Groups[1].Value
        $name = $row.Groups[2].Value
        if ($name.IndexOfAny([IO.Path]::GetInvalidFileNameChars()) -ge 0 -or !$names.Add($name) -or
            ($kind -eq 'L' -and $name -notlike 'opti-*') -or ($kind -eq 'C' -and $name -notlike 'cfg-*')) { throw 'Invalid or duplicate named HSH snapshot.' }
        [pscustomobject]@{ Kind = $kind; Name = $name; Source = $row.Groups[3].Value }
    })
    $logs = @($entries | Where-Object { $_.Kind -eq 'L' -and [IO.File]::Exists((Join-Path $sessionFile.DirectoryName $_.Name)) })
    if ($OptiLogName) { $logs = @($logs | Where-Object Name -EQ $OptiLogName) }
    else {
        $configuredLogs = @($logs | Where-Object Name -Like 'opti-configured-*')
        if ($configuredLogs.Count) { $logs = $configuredLogs }
    }
    if ($logs.Count -ne 1) { throw 'Expected one manifested OptiScaler log snapshot; use -OptiLogName with its exact alias if ambiguous.' }
    $logEntry = $logs[0]
    $artifacts.Add((Save-Artifact (Get-File (Join-Path $sessionFile.DirectoryName $logEntry.Name)) $logEntry.Name 128MB))
    $logPath = Join-Path $staging $logEntry.Name
    $startup = Read-OptiStartup $logPath
    if ($null -eq $startup -or $startup['pid'] -ne $targetPid -or
        $startup['processStartFileTime'] -isnot [string] -or $startup['processStartFileTime'] -cne $receipt['ProcessStartFileTimeUtc'] -or
        $startup['loaded'] -isnot [bool] -or !$startup['loaded']) {
        throw 'The OptiScaler startup snapshot must establish the same PID and exact creation FILETIME with a loaded INI.'
    }
    $iniSource = Full-SourcePath $startup['iniPath']
    $matchingConfigs = @($entries | Where-Object { $_.Kind -eq 'C' -and (Resolve-ManifestSource $_.Source) -ieq $iniSource })
    if ($matchingConfigs.Count -ne 1) { throw 'Expected one manifested INI source matching the runtime-reported INI path.' }
    $iniName = $matchingConfigs[0].Name
    $artifacts.Add((Save-Artifact (Get-File (Join-Path $sessionFile.DirectoryName $iniName)) $iniName 2MB))
    $iniPath = Join-Path $staging $iniName
    Match-ConfiguredLog ([IO.File]::ReadAllText($iniPath)) $iniSource $logEntry

    if (!$UnityDirectory) {
        $profilePath = [Environment]::GetFolderPath([Environment+SpecialFolder]::UserProfile)
        $UnityDirectory = Join-Path $profilePath 'AppData/LocalLow/miHoYo/绝区零'
    }
    $unityRoot = Get-Item -LiteralPath $UnityDirectory
    if ($unityRoot -isnot [IO.DirectoryInfo]) { throw 'UnityDirectory must be the Unity log directory.' }
    $unitySnapshots = @(foreach ($name in @('Player.log', 'Player-prev.log')) {
        $source = Join-Path $unityRoot.FullName $name
        if (![IO.File]::Exists($source)) { continue }
        $artifacts.Add((Save-Artifact (Get-File $source) $name 32MB))
        Join-Path $staging $name
    })
    if (!$unitySnapshots.Count) { throw 'No Unity Player.log or Player-prev.log in the specified directory.' }

    $analysisOptions = @{
        ExpectedPid = $targetPid; Session = (Join-Path $staging 'session.txt'); OptiLog = $logPath; Config = $iniPath
        UnityLog = $unitySnapshots; UntilUtc = (Utc-Text $cutoff)
    }
    if ($recordedDiskHash) { $analysisOptions.RecordedDiskSha256 = $recordedDiskHash }
    if ($EventXml) {
        $index = 0
        $analysisOptions.EventXml = @(foreach ($path in $EventXml) {
            $name = 'event-{0:D2}.xml' -f (++$index)
            $artifacts.Add((Save-Artifact (Get-File $path) $name 2MB))
            Join-Path $staging $name
        })
    }
    $analysisJson = & (Join-Path $PSScriptRoot 'Get-F6ZzzHangEvidence.ps1') @analysisOptions
    $analysis = Read-Json $analysisJson
    if (!$analysis.Opti.StartFileTimeVerified -or !$analysis.Opti.LoadedIniPathMatches -or $analysis.Opti.ConfiguredLogPathMatches -eq $false) {
        throw 'The analyzer could not bind startup identity and INI path inside the closed session window.'
    }

    $etl = Get-File (Join-Path $captureFile.DirectoryName 'gpu.etl')
    $traceStream = [IO.File]::Open($etl.FullName, 'Open', 'Read', 'Read')
    try {
        $traceSize = $traceStream.Length
        if (!$traceSize -or (Get-Sha256 $traceStream) -ine $receipt.TraceSha256) { throw 'The ETL does not match the saved capture SHA256.' }
    } finally { $traceStream.Dispose() }

    $overlapStart = if ($started -gt $traceStart) { $started } else { $traceStart }
    $overlapEnd = if ($ended -lt $traceEnd) { $ended } else { $traceEnd }
    Write-JsonFile 'hang-evidence.json' $analysisJson
    $bundle = [ordered]@{
        Version = 1; Status = 'EVIDENCE_SAVED'; BundleDirectory = $destination
        Pid = $targetPid; ProcessStartFileTimeUtc = $receipt.ProcessStartFileTimeUtc; ProcessStartUtc = Utc-Text $processStart
        SessionStartUtc = Utc-Text $started; SessionExitSnapshotUtcApprox = Utc-Text $ended; AnalysisUntilUtc = Utc-Text $cutoff
        Trace = [ordered]@{ File = '../gpu.etl'; Bytes = $traceSize; Sha256 = $receipt.TraceSha256; StartUtc = Utc-Text $traceStart; EndUtc = Utc-Text $traceEnd
            OverlapStartUtc = Utc-Text $overlapStart; OverlapEndUtc = Utc-Text $overlapEnd }
        OptiLog = $logEntry.Name; Config = $iniName; LoadedCommit = $analysis.Opti.Commit
        DiskDllPath = $receipt['DiskDllPath']; DiskDllSha256 = $recordedDiskHash; LoadedDllSha256Verified = $false
        UnityBinding = $analysis.Unity.Binding
        GraphicsStack = if ($analysis.Unity.Binding -eq 'UniqueEmbeddedStartupUtcNearSessionStart') { 'UnityDirect3D12' } else { 'UNKNOWN' }
        HangEvidence = 'hang-evidence.json'; SessionClassification = $analysis.Classification
        TraceReproduction = 'UNKNOWN'; FaultingQueueOrList = 'UNKNOWN'; PrivateSdkFence = 'UNKNOWN'; FixVerified = $false
        Artifacts = @($artifacts.ToArray())
        Limits = @('ETL bytes were verified, not decoded. The launcher logs are analyzed over the closed session, not attributed to the trace overlap.',
            'The Unity anchor and saved last-write time bound the same run; crash lines have no exact UTC. Find the matching device/context and progress or TDR in the ETL before attributing stalls.',
            'Disk DLL SHA256 and the launcher INI snapshot do not verify runtime-loaded bytes. Queue/list and private SDK fence identity require independent evidence.',
            'A trace or session without an observed hang is not evidence of a fix.')
    }
    $bundleJson = $bundle | ConvertTo-Json -Depth 8
    Write-JsonFile 'bundle.json' $bundleJson
    [IO.Directory]::Move($staging, $destination)
    $bundleJson
} finally {
    if ([IO.Directory]::Exists($staging)) {
        foreach ($path in $written) { [IO.File]::Delete($path) }
        [IO.Directory]::Delete($staging)
    }
}
