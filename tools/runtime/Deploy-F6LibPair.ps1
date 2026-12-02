#requires -Version 7.4
<#
.SYNOPSIS
Deploys one reviewed OptiScaler.dll/F6Mod.asi pair to an existing F6 runtime slot.
.DESCRIPTION
Supply both candidate SHA256 hashes, the exact old DLL SHA256, the common exact old SHA256
of all four ASIs, and the ASI entry point required by the candidate host. The candidates
must already exist inside the f6-rewrite project lib. The caller must establish that they are from the
same build; an export check cannot verify the host/ASI build fingerprint or runtime load.
Run with games/launcher closed and no concurrent installer. This script does not inspect
processes, create pending binaries, change configuration, or create runtime slots.
If busy, keep the candidates in Lib and retry the same command after releasing the files.
In-place updates cannot be atomic across power loss or a killed deployer. A transaction.json
without a final receipt requires checking every listed hash before restarting the launcher.
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$DllCandidate,
    [Parameter(Mandatory)][string]$AsiCandidate,
    [Parameter(Mandatory)][ValidatePattern('\A[0-9a-fA-F]{64}\z')][string]$DllSha256,
    [Parameter(Mandatory)][ValidatePattern('\A[0-9a-fA-F]{64}\z')][string]$AsiSha256,
    [Parameter(Mandatory)][ValidatePattern('\A[0-9a-fA-F]{64}\z')][string]$ExpectedOldDllSha256,
    [Parameter(Mandatory)][ValidatePattern('\A[0-9a-fA-F]{64}\z')][string]$ExpectedOldAsiSha256,
    [Parameter(Mandatory)][ValidatePattern('\AF6ModGetApiV[1-9][0-9]*\z')][string]$ExpectedAsiExport,
    [string]$InstallationRoot = 'D:\APPS\test\TEST\HoYoShadeHub_Portable_1.4.5.0_x64_Full',
    [ValidateSet('local/F6-ASI','F6/v5.3')][string]$BuildId = 'local/F6-ASI'
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

function Assert-PairPath([string]$Path, [bool]$Directory = $false) {
    for ($current = $Path; $current; $current = [IO.Path]::GetDirectoryName($current)) {
        $attributes = [IO.File]::GetAttributes($current)
        if ($attributes -band [IO.FileAttributes]::ReparsePoint) { throw "Reparse point not allowed: $current" }
        $wantDirectory = $current -ne $Path -or $Directory
        if ([bool]($attributes -band [IO.FileAttributes]::Directory) -ne $wantDirectory) {
            throw "Unexpected file type: $current"
        }
    }
}

function Get-PairLinks([string]$Path) {
    $PSNativeCommandUseErrorActionPreference = $false
    $lines = @(& (Join-Path $env:SystemRoot 'System32/fsutil.exe') hardlink list $Path 2>&1)
    if ($LASTEXITCODE -ne 0 -or !$lines.Count) { throw "Cannot enumerate hard links for ${Path}: $($lines -join '; ')" }
    $drive = [IO.Path]::GetPathRoot($Path)
    foreach ($link in $lines) {
        if ($link -isnot [string] -or $link -notmatch '\A\\[^\\]') { throw "Unrecognized hard-link output for ${Path}: $link" }
        [IO.Path]::GetFullPath((Join-Path $drive $link.TrimStart('\')))
    }
}

function New-PairEntry([string]$Role, [string[]]$Paths, [System.Collections.IDictionary]$Candidate, [string]$ExpectedOld) {
    @{
        Stream = $null; Original = $null; Attempted = $false; Candidate = $Candidate
        Record = [ordered]@{
            Role = $Role; Path = $Paths[0]; Paths = $Paths; Candidate = $Candidate.Path
            ExpectedOldSha256 = $ExpectedOld.ToUpperInvariant(); ObservedOldSha256 = $null
            CandidateSha256 = $Candidate.Sha256; FinalSha256 = $null; RollbackError = $null
        }
    }
}

function Get-PairDllPaths([string]$Installation, [string]$Dll, [string[]]$Links) {
    if ($links.Count -notin 4,5 -or $dll -notin $links) { throw 'Expected the F6 DLL and its three or four sanctioned cache links.' }
    $cachePaths = @{}
    $runtimeIds = @()
    $prefix = [regex]::Escape((Join-Path $Installation 'cache\games'))
    foreach ($link in $links) {
        if ($link -eq $dll) { continue }
        if ($link -notmatch "\A$prefix\\(nap_cn|hk4e_cn|hkrpg_bilibili|custom_6bb2fb6c098e)\\OptiRuntime\\([0-9a-fA-F]{16})\\OptiScaler\.dll\z") {
            throw "DLL hard link is outside the sanctioned F6 cache paths: $link"
        }
        $game = $Matches[1]
        $runtimeIds += $Matches[2]
        if ($cachePaths.ContainsKey($game)) { throw "Multiple DLL cache links for $game" }
        $cachePaths[$game] = $link
    }
    foreach ($required in @('nap_cn', 'hk4e_cn', 'hkrpg_bilibili')) {
        if (!$cachePaths.ContainsKey($required)) { throw "Missing required cache link for $required" }
    }
    if (@($runtimeIds | Sort-Object -Unique).Count -ne 1) { throw 'DLL cache links do not share one runtime slot ID.' }
    @($dll) + @('nap_cn', 'hk4e_cn', 'hkrpg_bilibili', 'custom_6bb2fb6c098e' | Where-Object { $cachePaths.ContainsKey($_) } | ForEach-Object { $cachePaths[$_] })
}

function Get-PairAsiEntries([string[]]$Paths, [System.Collections.IDictionary]$Candidate, [string]$OldAsi) {
    $seen = @{}
    foreach ($path in $Paths) {
        if ($seen.ContainsKey($path)) { continue }
        Assert-PairPath $path
        $links = @(Get-PairLinks $path)
        if ($path -notin $links) { throw "Missing ASI owner: $path" }
        foreach ($link in $links) {
            if ($link -notin $Paths -or $seen.ContainsKey($link)) { throw "Unexpected ASI hard link: $link" }
            $seen[$link] = $true
        }
        New-PairEntry 'F6Mod' (@($path) + @($links | Where-Object { $_ -ne $path })) $Candidate $OldAsi
    }
}

function Get-PairPlan([string]$Installation, [string]$Slot, [hashtable]$Candidates, [string]$OldDll, [string]$OldAsi) {
    $dll = [IO.Path]::GetFullPath("OptiScaler/$Slot/OptiScaler.dll", $Installation)
    Assert-PairPath $dll
    $dllPaths = @(Get-PairDllPaths $Installation $dll @(Get-PairLinks $dll))
    New-PairEntry 'OptiScaler' $dllPaths $Candidates.Dll $OldDll
    $asiPaths = @($dllPaths | ForEach-Object { Join-Path ([IO.Path]::GetDirectoryName($_)) 'F6Mod.asi' })
    Get-PairAsiEntries $asiPaths $Candidates.Asi $OldAsi
}

function Assert-PairTopology([object[]]$Entries) {
    foreach ($entry in $Entries) {
        $record = $entry.Record
        foreach ($path in $record.Paths) { Assert-PairPath $path }
        $actual = @(Get-PairLinks $record.Path)
        if ($actual.Count -ne $record.Paths.Count -or @($actual | Where-Object { $_ -notin $record.Paths }).Count) {
            throw "Unexpected hard-link topology: $($record.Path) ($($actual -join '; '))"
        }
        foreach ($path in $record.Paths) {
            $pending = "$path.next"
            try { $null = [IO.File]::GetAttributes($pending) }
            catch [IO.FileNotFoundException] { continue }
            throw "Existing sidecar blocks paired deployment; reconcile it manually without applying it on its own: $pending"
        }
    }
}

function Read-PairBytes([IO.FileStream]$Stream) {
    if ($Stream.Length -lt 1 -or $Stream.Length -gt 128MB) { throw "Unsupported file size: $($Stream.Name)" }
    $bytes = [byte[]]::new([int]$Stream.Length)
    $Stream.Position = 0
    $Stream.ReadExactly($bytes)
    return ,$bytes
}

function Get-PairByteHash([byte[]]$Bytes) {
    [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($Bytes))
}

function Get-PairStreamHash([IO.FileStream]$Stream) {
    $Stream.Position = 0
    [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($Stream))
}

function Write-PairBytes([IO.FileStream]$Stream, [byte[]]$Bytes, [string]$Hash) {
    $Stream.Position = 0
    $Stream.Write($Bytes, 0, $Bytes.Length)
    $Stream.SetLength($Bytes.Length)
    $Stream.Flush($true)
    if ((Get-PairStreamHash $Stream) -cne $Hash) { throw "SHA256 readback failed: $($Stream.Name)" }
}

function Get-PairExports([byte[]]$Bytes) {
    $memory = [IO.MemoryStream]::new($Bytes, $false)
    try {
        $reader = [Reflection.PortableExecutable.PEReader]::new($memory, [Reflection.PortableExecutable.PEStreamOptions]::LeaveOpen)
        try {
            $header = $reader.PEHeaders
            if (!$header.PEHeader -or $header.CoffHeader.Machine -ne 'Amd64' -or
                $header.PEHeader.Magic -ne 'PE32Plus' -or !$header.IsDll) { throw 'Expected an x64 PE DLL.' }
            $directory = $header.PEHeader.ExportTableDirectory
            if (!$directory.RelativeVirtualAddress -and !$directory.Size) { return }
            if ($directory.Size -lt 40) { throw 'Malformed PE export directory.' }
            $table = [byte[]]$reader.GetSectionData($directory.RelativeVirtualAddress).GetContent(0, 40)
            $count = [BitConverter]::ToInt32($table, 24)
            if ($count -lt 0 -or $count -gt 16384) { throw 'Unsupported PE export name count.' }
            if (!$count) { return }
            $namesRva = [BitConverter]::ToInt32($table, 32)
            $names = [byte[]]$reader.GetSectionData($namesRva).GetContent(0, $count * 4)
            for ($index = 0; $index -lt $count; $index++) {
                $nameRva = [BitConverter]::ToInt32($names, $index * 4)
                $nameBlock = $reader.GetSectionData($nameRva)
                $raw = [byte[]]$nameBlock.GetContent(0, [Math]::Min(512, $nameBlock.Length))
                $end = [Array]::IndexOf($raw, [byte]0)
                if ($end -lt 1) { throw 'Malformed PE export name.' }
                [Text.Encoding]::ASCII.GetString($raw, 0, $end)
            }
        } finally { $reader.Dispose() }
    } finally { $memory.Dispose() }
}

function Write-PairReceipt([System.Collections.IDictionary]$Receipt, [string]$Path) {
    $temp = "$Path.tmp"
    $bytes = [Text.Encoding]::UTF8.GetBytes(($Receipt | ConvertTo-Json -Depth 8))
    $stream = [IO.File]::Open($temp, 'CreateNew', 'Write', 'None')
    try {
        try { $stream.Write($bytes, 0, $bytes.Length); $stream.Flush($true) }
        finally { $stream.Dispose() }
        [IO.File]::Move($temp, $Path)
    } finally { [IO.File]::Delete($temp) }
}

function Invoke-PairTransaction([System.Collections.IDictionary]$Receipt, [hashtable]$Candidates, [scriptblock]$ResolveEntries) {
    $entries = @()
    $openingTarget = $null
    try {
        $entries = @(& $ResolveEntries)
        $Receipt.Files = @($entries | ForEach-Object { $_.Record })
        $candidateIndex = 0
        foreach ($candidate in @($Candidates.Dll, $Candidates.Asi)) {
            $candidateRecord = $Receipt.Candidates[$candidateIndex++]
            Assert-PairPath $candidate.Path
            $candidate.Stream = [IO.File]::Open($candidate.Path, 'Open', 'Read', 'Read')
            $candidate.Bytes = Read-PairBytes $candidate.Stream
            $candidateRecord.ObservedSha256 = Get-PairByteHash $candidate.Bytes
            if ($candidateRecord.ObservedSha256 -cne $candidate.Sha256) { throw "Candidate SHA256 mismatch: $($candidate.Path)" }
            $candidateRecord.Exports = @(Get-PairExports $candidate.Bytes)
        }
        if ($Candidates.Dll.Sha256 -ceq $Candidates.Asi.Sha256) { throw 'The DLL and ASI candidates cannot be the same binary.' }
        if ($Receipt.ExpectedAsiExport -cnotin $Receipt.Candidates[1].Exports) {
            throw "ASI is missing the exact export $($Receipt.ExpectedAsiExport)."
        }
        Assert-PairTopology $entries
        foreach ($entry in $entries) {
            $openingTarget = $entry.Record.Path
            $entry.Stream = [IO.File]::Open($openingTarget, 'Open', 'ReadWrite', 'None')
            $openingTarget = $null
        }
        Assert-PairTopology $entries
        foreach ($entry in $entries) {
            $entry.Original = Read-PairBytes $entry.Stream
            $entry.Record.ObservedOldSha256 = Get-PairByteHash $entry.Original
            $entry.Record.FinalSha256 = $entry.Record.ObservedOldSha256
        }
        foreach ($entry in $entries) {
            if ($entry.Record.ObservedOldSha256 -cne $entry.Record.ExpectedOldSha256) {
                throw "Old SHA256 mismatch: $($entry.Record.Path)"
            }
        }
        $changed = @($entries | Where-Object { $_.Record.ObservedOldSha256 -cne $_.Candidate.Sha256 })
        if ($changed.Count) {
            $Receipt.Status = 'WRITING_PAIR'
            Write-PairReceipt $Receipt $Receipt.TransactionPath
            foreach ($entry in $changed) {
                $entry.Attempted = $true
                $entry.Record.FinalSha256 = $null
                Write-PairBytes $entry.Stream $entry.Candidate.Bytes $entry.Candidate.Sha256
            }
            Assert-PairTopology $entries
        }
        foreach ($entry in $entries) {
            $entry.Record.FinalSha256 = Get-PairStreamHash $entry.Stream
            if ($entry.Record.FinalSha256 -cne $entry.Candidate.Sha256) { throw "Final SHA256 mismatch: $($entry.Record.Path)" }
        }
        $Receipt.Status = if ($changed.Count) { 'DEPLOYED_PAIR_IN_PLACE' } else { 'PAIR_ALREADY_MATCHES' }
        $Receipt.InstalledChanged = [bool]$changed.Count
        $Receipt.FinishedUtc = [DateTime]::UtcNow.ToString('O')
        Write-PairReceipt $Receipt $Receipt.ReceiptPath
    } catch {
        $Receipt.Error = $_.Exception.Message
        $cause = $_.Exception.GetBaseException()
        $nativeError = $cause.HResult -band 0xffff
        $attempted = @($entries | Where-Object Attempted)
        if ($openingTarget -and $cause -is [IO.IOException] -and $nativeError -in 32,33,1224) {
            $Receipt.Status = 'DEFERRED_PAIR_IN_USE'
            $Receipt.BlockedPath = $openingTarget
            $Receipt.NativeError = $nativeError
        } elseif (!$attempted.Count) {
            $Receipt.Status = 'REJECTED_PAIR_UNCHANGED'
        } else {
            $Receipt.Status = 'FAILED_PAIR_ROLLED_BACK'
            $Receipt.InstalledChanged = $false
            [Array]::Reverse($attempted)
            foreach ($entry in $attempted) {
                $entry.Record.FinalSha256 = $null
                try { Write-PairBytes $entry.Stream $entry.Original $entry.Record.ObservedOldSha256 }
                catch { $entry.Record.RollbackError = $_.Exception.Message }
                try { $entry.Record.FinalSha256 = Get-PairStreamHash $entry.Stream }
                catch { $entry.Record.RollbackError = $_.Exception.Message }
                if ($entry.Record.RollbackError -or $entry.Record.FinalSha256 -cne $entry.Record.ObservedOldSha256) {
                    $Receipt.Status = 'FAILED_PAIR_ROLLBACK_INCOMPLETE'
                    $Receipt.InstalledChanged = $null
                }
            }
        }
        $Receipt.FinishedUtc = [DateTime]::UtcNow.ToString('O')
        try { Write-PairReceipt $Receipt $Receipt.ReceiptPath }
        catch { throw "Pair result $($Receipt.Status) could not be recorded at $($Receipt.ReceiptPath): $($_.Exception.Message). Transaction record (if started): $($Receipt.TransactionPath). Original error: $($Receipt.Error)" }
    } finally {
        foreach ($entry in $entries) {
            if ($entry.Stream) { $entry.Stream.Dispose() }
            $entry.Original = $null
        }
        foreach ($candidate in @($Candidates.Dll, $Candidates.Asi)) {
            if ($candidate.Stream) { $candidate.Stream.Dispose() }
            $candidate.Bytes = $null
        }
    }
}

if (!$IsWindows) { throw 'The F6-ASI pair deployment requires Windows.' }
if (![IO.Path]::IsPathFullyQualified($InstallationRoot)) { throw 'InstallationRoot must be absolute.' }
if ($BuildId -ne 'local/F6-ASI' -and !$PSBoundParameters.ContainsKey('InstallationRoot')) {
    throw 'Specify InstallationRoot for a non-default build slot.'
}
$installation = [IO.Path]::TrimEndingDirectorySeparator([IO.Path]::GetFullPath($InstallationRoot))
Assert-PairPath $installation $true
$lib = 'D:\CODE\DLSS5_NEXT-workers\f6-rewrite\lib'
Assert-PairPath $lib $true
$candidates = @{
    Dll = @{ Path = $DllCandidate; Sha256 = $DllSha256.ToUpperInvariant(); Stream = $null; Bytes = $null }
    Asi = @{ Path = $AsiCandidate; Sha256 = $AsiSha256.ToUpperInvariant(); Stream = $null; Bytes = $null }
}
$libPrefix = $lib + '\'
foreach ($kind in @('Dll', 'Asi')) {
    $candidate = $candidates[$kind]
    $candidate.Path = [IO.Path]::GetFullPath($candidate.Path, $libPrefix)
    $drive = [IO.Path]::GetPathRoot($candidate.Path)
    if (!$candidate.Path.StartsWith($libPrefix, [StringComparison]::OrdinalIgnoreCase) -or
        $candidate.Path.Substring($drive.Length).Contains(':') -or [IO.Path]::GetExtension($candidate.Path) -ne ".$kind") {
        throw "The $kind candidate must be a .$kind file inside $lib."
    }
    if (@($candidate.Path.Substring($libPrefix.Length).Split('\') | Where-Object { $_ -match '[ .]\z' }).Count) {
        throw "Ambiguous candidate path: $($candidate.Path)"
    }
}
$project = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
Assert-PairPath $project $true
$build = Join-Path $project 'build'
$null = [IO.Directory]::CreateDirectory($build)
Assert-PairPath $build $true
$run = Join-Path $build ('f6-lib-pair-' + [DateTime]::UtcNow.ToString('yyyyMMddTHHmmssfffZ') + '-' + [guid]::NewGuid().ToString('N'))
$null = [IO.Directory]::CreateDirectory($run)
$receipt = [ordered]@{
    SchemaVersion = 1; BuildId = $BuildId; InstallationRoot = $installation
    StartedUtc = [DateTime]::UtcNow.ToString('O'); FinishedUtc = $null; Status = $null
    ExpectedAsiExport = $ExpectedAsiExport; Error = $null; BlockedPath = $null; NativeError = $null
    InstalledChanged = $false; ProfilesChanged = $false; GameLoadedVerified = $false; Files = @()
    Candidates = @(
        [ordered]@{ Role = 'OptiScaler'; Path = $candidates.Dll.Path; Sha256 = $candidates.Dll.Sha256; ObservedSha256 = $null; Exports = @() },
        [ordered]@{ Role = 'F6Mod'; Path = $candidates.Asi.Path; Sha256 = $candidates.Asi.Sha256; ObservedSha256 = $null; Exports = @() }
    )
    ReceiptPath = Join-Path $run 'deployment-receipt.json'; TransactionPath = Join-Path $run 'transaction.json'
    Recovery = 'On DEFERRED_PAIR_IN_USE, leave both candidates in Lib and rerun unchanged when all targets are idle. Never apply one file alone. On missing final receipt or incomplete rollback, keep the launcher closed and reconcile all listed hashes as one pair.'
}
Invoke-PairTransaction $receipt $candidates { Get-PairPlan $installation $BuildId $candidates $ExpectedOldDllSha256 $ExpectedOldAsiSha256 }
$receipt | ConvertTo-Json -Depth 8
if ($receipt.Status -notin 'DEPLOYED_PAIR_IN_PLACE','PAIR_ALREADY_MATCHES') {
    throw "$($receipt.Status): $($receipt.Error) Receipt: $($receipt.ReceiptPath)"
}
