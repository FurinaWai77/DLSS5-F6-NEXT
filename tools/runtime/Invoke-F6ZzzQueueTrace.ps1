#requires -Version 7.2
[CmdletBinding()]
param(
    [switch]$PreflightOnly,
    [ValidateRange(1, 2147483647)][int]$ExpectedPid,
    [string]$DiskDllPath,
    [ValidateRange(30, 60)][int]$Seconds = 60
)

function Invoke-TraceCommand([string]$Name, [string[]]$Arguments, [string]$Scratch) {
    $info = [Diagnostics.ProcessStartInfo]::new([IO.Path]::Combine([Environment]::SystemDirectory, $Name))
    $info.UseShellExecute = $false
    $info.CreateNoWindow = $true
    $info.RedirectStandardError = $true
    $info.RedirectStandardOutput = $true
    foreach ($argument in $Arguments) { $info.ArgumentList.Add($argument) }
    if ($Scratch) {
        $info.Environment['TEMP'] = $Scratch
        $info.Environment['TMP'] = $Scratch
    }
    $process = [Diagnostics.Process]::Start($info)
    try {
        $stdout = $process.StandardOutput.ReadToEndAsync()
        $stderr = $process.StandardError.ReadToEndAsync()
        $limitMs = switch ($Arguments[0]) { '-stop' { 300000 }; '-start' { 20000 }; '-cancel' { 20000 }; default { 8000 } }
        if (-not $process.WaitForExit($limitMs)) {
            if (-not $process.HasExited) { $process.Kill() }
            throw "$Name $($Arguments[0]) timed out. Its exit status is unconfirmed."
        }
        $text = $stdout.GetAwaiter().GetResult() + "`n" + $stderr.GetAwaiter().GetResult()
        if ($process.ExitCode -ne 0) { throw "$Name $($Arguments[0]) failed ($($process.ExitCode)): $text" }
        return $text
    } finally { $process.Dispose() }
}

function Test-TraceProfiles([string]$Details) {
    $stackSection = [regex]::Match($Details, '(?m)^System Stacks\s*\r?\n((?:[ \t]+[^\r\n]+\r?\n?)+)').Groups[1].Value
    return $Details -match '(?im)^Profile\s*:[^\r\n]*\bCPU\.Verbose\.Memory\b' -and
        $Details -match '(?im)^Profile\s*:[^\r\n]*\bGPU\.Light\.Memory\b' -and
        $Details -match '(?im)^\s*Microsoft-Windows-DxgKrnl:' -and
        $stackSection -match '(?im)^\s*CSwitch\s*$' -and $stackSection -match '(?im)^\s*ReadyThread\s*$'
}

function Assert-TraceIdle {
    $status = Invoke-TraceCommand wpr.exe @('-status')
    $collectors = Invoke-TraceCommand logman.exe @('query', '-ets')
    if ($status.TrimEnd() -notmatch '(?m)^WPR is not recording\.?\s*\z' -or
        $collectors -notmatch '(?m)^\s*-{8,}\s*$' -or $collectors -match '(?im)^\s*WPR_initiated_') {
        throw 'WPR is busy or its idle state cannot be verified. No recording will be started.'
    }
}

function Get-TraceProcessStart([int]$TargetPid) {
    $target = Get-Process -Id $TargetPid -ErrorAction Stop
    try {
        if ($target.ProcessName -ne 'ZenlessZoneZero' -or $target.HasExited) { throw 'PID is not a running ZenlessZoneZero process.' }
        return [string]$target.StartTime.ToUniversalTime().ToFileTimeUtc()
    } finally { $target.Dispose() }
}

function Wait-TraceInterval([double]$Duration) {
    $timer = [Diagnostics.Stopwatch]::StartNew()
    $interactive = -not [Console]::IsInputRedirected
    while ($timer.Elapsed.TotalSeconds -lt $Duration) {
        if ($interactive) {
            try {
                if ([Console]::KeyAvailable -and [Console]::ReadKey($true).Key -eq [ConsoleKey]::Enter) { return }
            } catch [InvalidOperationException] { $interactive = $false }
        }
        Start-Sleep -Milliseconds 200
    }
}

function Save-TraceWindow([string]$Directory, [string]$Instance, [int]$Duration, [System.Collections.IDictionary]$Receipt) {
    $scratch = (New-Item -ItemType Directory -Path (Join-Path $Directory 'scratch') -ErrorAction Stop).FullName
    $etl = Join-Path $Directory 'gpu.etl'
    $unconfirmed = $false
    [IO.File]::WriteAllText((Join-Path $Directory 'owner.json'), (@{Instance=$Instance; Pid=$Receipt.Pid; CheckStatus="wpr -status -instancename $Instance"; CancelOnlyIfStillRecording="wpr -cancel -instancename $Instance"} | ConvertTo-Json))
    try {
        Assert-TraceIdle
        if ((Get-TraceProcessStart $Receipt.Pid) -cne $Receipt.ProcessStartFileTimeUtc) { throw 'PID changed during preflight.' }
        Write-Host "Machine-wide WPR capture: $Directory (Enter to save early; automatic stop after $Duration seconds)."
        $timer = [Diagnostics.Stopwatch]::StartNew()
        $unconfirmed = $true
        $null = Invoke-TraceCommand wpr.exe @('-start','GPU.Light','-start','CPU.Verbose','-recordtempto',$scratch,'-instancename',$Instance) $scratch
        $Receipt.TraceStartUtc = [datetime]::UtcNow.ToString('o')
        Wait-TraceInterval ([Math]::Max(0, $Duration - $timer.Elapsed.TotalSeconds))
        $Receipt.TraceEndUtc = [datetime]::UtcNow.ToString('o')
        $null = Invoke-TraceCommand wpr.exe @('-stop',$etl,'-skipPdbGen','-instancename',$Instance) $scratch
        $unconfirmed = $false
        if ((Get-Item -LiteralPath $etl -ErrorAction Stop).Length -le 0) { throw 'WPR stopped without a non-empty ETL.' }
        $Receipt.TraceSha256 = (Get-FileHash -LiteralPath $etl -Algorithm SHA256 -ErrorAction Stop).Hash
        $Receipt.Status = 'TRACE_SAVED'
        [IO.File]::WriteAllText((Join-Path $Directory 'capture.json'), ($Receipt | ConvertTo-Json))
    } finally {
        if ($unconfirmed) {
            try {
                $collectors = Invoke-TraceCommand logman.exe @('query','-ets')
                if ($collectors -notmatch '(?m)^\s*-{8,}\s*$') { throw 'Collector inventory unavailable.' }
                if ($collectors -match ('(?im)^\s*WPR_initiated_' + [regex]::Escape($Instance) + '(?:_|\s)')) {
                    $null = Invoke-TraceCommand wpr.exe @('-cancel','-instancename',$Instance) $scratch
                }
            } catch { Write-Warning "Cleanup unconfirmed: $_ Check only this instance; see $Directory\owner.json." }
        }
    }
}

function Invoke-QueueTrace {
    $ErrorActionPreference = 'Stop'
    $build = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../../build'))
    $system = [IO.DriveInfo]::new([IO.Path]::GetPathRoot([Environment]::SystemDirectory))
    $output = [IO.DriveInfo]::new([IO.Path]::GetPathRoot($build))
    $principal = [Security.Principal.WindowsPrincipal]::new([Security.Principal.WindowsIdentity]::GetCurrent())
    $elevated = $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
    $blocks = [Collections.Generic.List[string]]::new()
    if (-not $elevated) { $blocks.Add('Elevated PowerShell required for capture.') }
    if ($output.AvailableFreeSpace -lt 4GB -or $system.AvailableFreeSpace -lt 1GB) { $blocks.Add('Need at least 4 GiB on the output drive and 1 GiB on the system drive.') }
    try {
        Assert-TraceIdle
        if (-not (Test-TraceProfiles (Invoke-TraceCommand wpr.exe @('-profiledetails','GPU.Light+CPU.Verbose')))) {
            throw 'Expected memory profiles, DxgKrnl and CPU CSwitch/ReadyThread stacks are unavailable.'
        }
    } catch { $blocks.Add($_.Exception.Message) }
    if ($PreflightOnly) {
        return [pscustomobject]@{Mode='READ_ONLY_PREFLIGHT'; HostReady=($blocks.Count -eq 0); Elevated=$elevated; Blockers=$blocks.ToArray(); SystemFreeBytes=$system.AvailableFreeSpace; OutputFreeBytes=$output.AvailableFreeSpace; RecordingStarted=$false}
    }
    if ($blocks.Count) { throw ($blocks -join ' ') }
    if (-not $ExpectedPid -or -not $DiskDllPath -or -not [IO.Path]::IsPathFullyQualified($DiskDllPath) -or [IO.Path]::GetFileName($DiskDllPath) -ne 'OptiScaler.dll') {
        throw 'Supply -ExpectedPid and the absolute on-disk -DiskDllPath ending in OptiScaler.dll.'
    }
    $start = Get-TraceProcessStart $ExpectedPid
    $diskDll = Get-Item -LiteralPath $DiskDllPath
    $instance = 'F6ZZZ_' + [guid]::NewGuid().ToString('N')
    $receipt = [ordered]@{Version=1; Status='NOT_SAVED'; Instance=$instance; Pid=$ExpectedPid; ProcessStartFileTimeUtc=$start; DiskDllPath=$diskDll.FullName; DiskDllSha256=(Get-FileHash -LiteralPath $diskDll.FullName -Algorithm SHA256).Hash; LoadedDllSha256Verified=$false; TraceStartUtc=$null; TraceEndUtc=$null; RequestedSeconds=$Seconds; TraceFile='gpu.etl'; TraceSha256=$null; RetainedCoverageVerified=$false; FaultingQueueOrList=$null}
    if (-not [IO.Directory]::Exists($build)) { throw "Missing build output directory: $build" }
    $directory = (New-Item -ItemType Directory -Path (Join-Path $build "zzz-trace-$ExpectedPid-$instance")).FullName
    Save-TraceWindow $directory $instance $Seconds $receipt
    return (Join-Path $directory 'capture.json')
}

if ($MyInvocation.InvocationName -ne '.') { Invoke-QueueTrace }
