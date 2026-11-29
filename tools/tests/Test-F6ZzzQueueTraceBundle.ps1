#requires -Version 7.0
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$subject = Join-Path $PSScriptRoot '../runtime/Complete-F6ZzzQueueTrace.ps1'
$build = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../../build'))
$fixture = Join-Path $build ('zzz-queue-fixture-' + [guid]::NewGuid().ToString('N'))
$captureDir = Join-Path $fixture 'capture'
$sessionDir = Join-Path $fixture 'session'
$unityDir = Join-Path $fixture 'unity'
foreach ($directory in @($captureDir, $sessionDir, $unityDir)) { $null = [IO.Directory]::CreateDirectory($directory) }
$capture = Join-Path $captureDir 'capture.json'
$etl = Join-Path $captureDir 'gpu.etl'
$session = Join-Path $sessionDir 'session.txt'
$logName = 'opti-configured-Example Build-OptiScaler.log'
$configName = 'cfg-Example Build-OptiScaler.ini'
$opti = Join-Path $sessionDir $logName
$ini = Join-Path $sessionDir $configName
$player = Join-Path $unityDir 'Player.log'
$previous = Join-Path $unityDir 'Player-prev.log'
$checks = 0

function Check($Condition, [string]$Label) {
    if (!$Condition) { throw $Label }
    ++$script:checks
}

function Save-Receipt($Receipt) {
    $Receipt | ConvertTo-Json | Set-Content -LiteralPath $capture -Encoding utf8
}

function Invoke-Finalizer($OtherOptions = @{}) {
    & $subject -Capture $capture -Session $session -UnityDirectory $unityDir @OtherOptions | ConvertFrom-Json -AsHashtable
}

function Check-Refusal([string]$ErrorPattern) {
    $problem = ''
    try { $null = Invoke-Finalizer } catch { $problem = $_.Exception.Message }
    Check ($problem -match $ErrorPattern) "Expected refusal '$ErrorPattern'; got '$problem'."
}

function Remove-FlatFixture([string]$Directory) {
    foreach ($file in [IO.Directory]::EnumerateFiles($Directory)) { [IO.File]::Delete($file) }
    [IO.Directory]::Delete($Directory)
}

try {
    Set-Content -LiteralPath $etl -Value 'Synthetic trace bytes: no WPR or real Windows events are used.' -Encoding utf8
    $created = ([datetimeoffset]'2026-11-27T23:59:55.250+08:00').ToFileTime() + 1010
    $receipt = @{ Version = 1; Status = 'TRACE_SAVED'; Pid = 42; ProcessStartFileTimeUtc = [string]$created
        TraceStartUtc = '2026-11-27T16:00:00Z'; TraceEndUtc = '2026-11-27T16:01:00Z'; TraceFile = 'gpu.etl'; TraceSha256 = (Get-FileHash -LiteralPath $etl).Hash
        DiskDllPath = 'D:\not-live\OptiScaler.dll'; DiskDllSha256 = ('A' * 64); LoadedDllSha256Verified = $false }
    Save-Receipt $receipt
    $sessionRows = @('HSH-SESSION 2', 't0=2026-11-27 23:59:55.250+08:00', 'pid=42 exe=ZenlessZoneZero.exe game=nap_cn hub=1.4.9',
        '@0=D:\fixture', "L 05 $logName @0\UserActive.log", "C 14 $configName @0\OptiScaler.ini", 's 0 +0.5 捕获开始',
        's 1 +95.0 收尾：轻量后台检测到游戏退出（退出码 -1）', '# AI 摘要')
    Set-Content -LiteralPath $session -Value $sessionRows -Encoding utf8
    $optiRows = @('[23:59:55.341] [W] OptiScaler v0.1.29-final (abcdef1) loaded',
        ('[23:59:55.345678] [I] R040 HoYoShade startup {"pid":42,"processStartFileTime":"' + $created + '","loaded":true,"iniPath":"D:\\fixture\\OptiScaler.ini"}'))
    Set-Content -LiteralPath $opti -Value $optiRows -Encoding utf8
    $configRows = @('[Log]', 'LogFileName = D:\fixture\UserActive.log', 'SingleFile = true', '[FrameGen]', 'Enabled = true')
    Set-Content -LiteralPath $ini -Value $configRows -Encoding utf8
    $unityRows = @('Compressed File Name 2026-11-27T15-59-56.zip', 'Forcing GfxDevice: Direct3D 12')
    Set-Content -LiteralPath $previous -Value ($unityRows + '[GPUCrash] GPU crash confirmed (hang, reason=0x887a0006).') -Encoding utf8
    Set-Content -LiteralPath $player -Value ($unityRows[0].Replace('15-59-56', '16-03-56'), $unityRows[1]) -Encoding utf8
    [IO.File]::SetLastWriteTimeUtc($previous, [datetimeoffset]::Parse('2026-11-27T16:01:13.256Z').UtcDateTime)
    [IO.File]::SetLastWriteTimeUtc($player, [datetimeoffset]::Parse('2026-11-27T16:03:57.157Z').UtcDateTime)

    $bundle = Invoke-Finalizer
    $bundleFile = Join-Path $bundle.BundleDirectory 'bundle.json'
    $analysis = Get-Content -LiteralPath (Join-Path $bundle.BundleDirectory $bundle.HangEvidence) -Raw | ConvertFrom-Json -AsHashtable
    Check ($bundle.Status -eq 'EVIDENCE_SAVED' -and $bundle.Pid -eq 42 -and $bundle.ProcessStartFileTimeUtc -ceq [string]$created -and
        $bundle.OptiLog -eq $logName -and $bundle.Config -eq $configName -and $bundle.LoadedCommit -eq 'abcdef1') 'Use exact PID, FILETIME and manifest-named snapshots across local midnight.'
    Check ($bundle.SessionClassification -eq 'GPU_HUNG' -and $bundle.GraphicsStack -eq 'UnityDirect3D12' -and
        $analysis.Unity.Binding -eq 'UniqueEmbeddedStartupUtcNearSessionStart' -and $analysis.Events.Source -eq 'NotSupplied') 'Bind the rotated DX12 game log and keep analysis offline.'
    Check ($bundle.TraceReproduction -eq 'UNKNOWN' -and $bundle.FaultingQueueOrList -eq 'UNKNOWN' -and
        $bundle.PrivateSdkFence -eq 'UNKNOWN' -and !$bundle.FixVerified -and $null -eq $analysis.Unity.HangConfirmed.ExactUtc) 'A same-run hang does not imply the ETL captured it or identify a queue or fence.'
    Check ($bundle.Trace.Sha256 -eq $receipt.TraceSha256 -and $bundle.DiskDllSha256 -eq $receipt.DiskDllSha256 -and
        !$bundle.LoadedDllSha256Verified -and !$analysis.Opti.LoadedDllSha256Verified) 'Verify the ETL bytes without mistaking an on-disk DLL hash for loaded bytes.'
    foreach ($source in @($capture, $session, $opti, $ini, $player, $previous)) {
        $name = if ($source -eq $capture) { 'capture-receipt.json' } else { [IO.Path]::GetFileName($source) }
        $saved = Join-Path $bundle.BundleDirectory $name
        $artifact = $bundle.Artifacts | Where-Object { $_.Name -eq $name }
        Check ((Get-FileHash -LiteralPath $saved).Hash -eq (Get-FileHash -LiteralPath $source).Hash -and
            $artifact.Sha256 -eq (Get-FileHash -LiteralPath $source).Hash -and [IO.File]::GetLastWriteTimeUtc($saved) -eq [IO.File]::GetLastWriteTimeUtc($source)) "Preserve bytes, manifest SHA256 and original last-write time for $name."
    }

    $firstBundleHash = (Get-FileHash -LiteralPath $bundleFile).Hash
    Set-Content -LiteralPath $previous -Value $unityRows -Encoding utf8
    [IO.File]::SetLastWriteTimeUtc($previous, [datetimeoffset]::Parse('2026-11-27T16:01:13Z').UtcDateTime)
    $second = Invoke-Finalizer
    Check ($second.BundleDirectory -ne $bundle.BundleDirectory -and (Get-FileHash -LiteralPath $bundleFile).Hash -eq $firstBundleHash -and
        $second.SessionClassification -eq 'NO_FAILURE_OBSERVED_IN_INPUTS' -and $second.TraceReproduction -eq 'UNKNOWN' -and !$second.FixVerified) 'Never overwrite a bundle or claim a fix from an uneventful run.'

    Set-Content -LiteralPath $session -Value ($sessionRows -replace '收尾：轻量后台检测到游戏退出（退出码 -1）', '手动快照') -Encoding utf8
    Check-Refusal 'terminal game exit'
    Set-Content -LiteralPath $session -Value ($sessionRows -replace '收尾：轻量后台检测到游戏退出（退出码 -1）', '收尾：释放') -Encoding utf8
    Check-Refusal 'terminal game exit'
    Set-Content -LiteralPath $session -Value $sessionRows -Encoding utf8
    Set-Content -LiteralPath $opti -Value ($optiRows -replace $created, ($created + 1)) -Encoding utf8
    Check-Refusal 'exact creation FILETIME'
    Set-Content -LiteralPath $opti -Value $optiRows -Encoding utf8
    Set-Content -LiteralPath $ini -Value ($configRows -replace 'UserActive\.log', 'Other.log') -Encoding utf8
    Check-Refusal 'LogFileName does not match'
    Set-Content -LiteralPath $ini -Value $configRows -Encoding utf8

    $tampered = $receipt.Clone(); $tampered.TraceStartUtc = '2026-11-27T16:02:00Z'; $tampered.TraceEndUtc = '2026-11-27T16:03:00Z'
    Save-Receipt $tampered
    Check-Refusal 'overlapping window'
    $tampered = $receipt.Clone(); $tampered.TraceSha256 = ('B' * 64)
    Save-Receipt $tampered
    Check-Refusal 'ETL does not match'
    $tampered = $receipt.Clone(); $tampered.ProcessStartFileTimeUtc = $created
    Save-Receipt $tampered
    Check-Refusal 'Invalid saved ZZZ trace receipt'
    Save-Receipt $receipt
    if ($IsWindows) {
        $activeWriter = [IO.File]::Open($player, 'Open', 'Write', 'ReadWrite')
        try { Check-Refusal 'Player\.log' } finally { $activeWriter.Dispose() }
    }
    Check (@(Get-ChildItem -LiteralPath $captureDir -Directory -Force).Count -eq 2) 'Refusals must not publish or leak a partial evidence directory.'

    Set-Content -LiteralPath $ini -Value ($configRows -replace 'SingleFile = true', 'SingleFile = false') -Encoding utf8
    Check-Refusal 'Missing final source receipt'
    $sourceRow = "alias=$logName path=D:\fixture\UserActive_1397182.log lastWriteUtc=2026-11-27T16:01:01.2350000Z"
    Set-Content -LiteralPath $session -Value ($sessionRows + @('# OptiScaler log source', $sourceRow)) -Encoding utf8
    Set-Content -LiteralPath $previous -Value (($unityRows -replace 'Direct3D 12', 'Direct3D 11') + '[GPUCrash] GPU crash confirmed (hang, reason=0x887a0006).') -Encoding utf8
    [IO.File]::SetLastWriteTimeUtc($previous, [datetimeoffset]::Parse('2026-11-27T16:01:13Z').UtcDateTime)
    $rolling = Invoke-Finalizer
    Check ($rolling.Status -eq 'EVIDENCE_SAVED') 'Bind a rolling log to its numeric suffix and the final launcher receipt.'
    Check ($rolling.GraphicsStack -eq 'UNKNOWN' -and $rolling.SessionClassification -ne 'GPU_HUNG') 'Do not assign DX12 or GPU_HUNG from a wrong-renderer candidate.'

    "F6 ZZZ queue trace bundle: $checks checks passed."
} finally {
    foreach ($directory in [IO.Directory]::EnumerateDirectories($captureDir)) { Remove-FlatFixture $directory }
    foreach ($directory in @($captureDir, $sessionDir, $unityDir, $fixture)) { Remove-FlatFixture $directory }
}
