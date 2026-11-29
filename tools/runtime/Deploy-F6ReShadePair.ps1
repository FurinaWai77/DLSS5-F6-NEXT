#requires -Version 7.0
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Manifest,
    [string]$InstallationRoot = 'D:/APPS/test/TEST/HoYoShadeHub_Portable_1.4.5.0_x64_Full'
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$manifestPath = (Get-Item -LiteralPath $Manifest).FullName
$package = Split-Path $manifestPath
$data = Get-Content -LiteralPath $manifestPath -Raw | ConvertFrom-Json
$installation = (Get-Item -LiteralPath $InstallationRoot).FullName
$entries = @(
    @{ Name='OptiScaler.dll'; Relative='OptiScaler/local/F6-ASI/OptiScaler.dll'; Hash=$data.optiScaler; Previous=$data.previousOptiScaler },
    @{ Name='ReShade64.dll'; Relative='HoYoShade/ReShade64.dll'; Hash=$data.reShade; Previous=$data.previousReShade }
)
foreach ($entry in $entries) { $entry.Stream=$null; $entry.Backup=$null; $entry.Changed=$false; $entry.CreatedNext=$false }
function Get-StreamHash([IO.Stream]$Stream) {
    $Stream.Position = 0
    [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($Stream))
}
function Write-Verified([byte[]]$Bytes, [IO.FileStream]$Stream, [string]$Hash) {
    $Stream.Position = 0
    $Stream.Write($Bytes)
    $Stream.SetLength($Bytes.Length)
    $Stream.Flush($true)
    if ((Get-StreamHash $Stream) -ne $Hash) { throw 'Written DLL failed SHA256 readback' }
}
# Hold both existing file objects exclusively through update and readback. A busy
# destination leaves both live files untouched. Rerun the same command to apply both.
$busy = $false
$receipt = [ordered]@{ Status=''; Files=@(); ProfilesChanged=$false }
try {
    foreach ($entry in $entries) {
        $entry.Path = (Get-Item -LiteralPath (Join-Path $installation $entry.Relative)).FullName
        $entry.Bytes = [IO.File]::ReadAllBytes((Join-Path $package $entry.Name))
        if ([Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($entry.Bytes)) -ne $entry.Hash) { throw "Candidate hash differs for $($entry.Name)" }
        try { $entry.Stream = [IO.File]::Open($entry.Path, 'Open', 'ReadWrite', 'None') }
        catch {
            if (($_.Exception.GetBaseException().HResult -band 0xffff) -notin 32,33,1224) { throw }
            $busy = $true
        }
        $entry.Observed = if ($entry.Stream) { Get-StreamHash $entry.Stream } else { (Get-FileHash -LiteralPath $entry.Path).Hash }
        $pending=$entry.Path+'.next'
        if ([IO.File]::Exists($pending) -and (Get-FileHash -LiteralPath $pending).Hash -ne $entry.Hash) { throw "Different pending DLL at $pending" }
        if ($entry.Observed -notin $entry.Hash,$entry.Previous) { throw "Installed $($entry.Name) changed since the candidate was built" }
    }
    if ($busy) {
        foreach ($entry in $entries) {
            $next = $entry.Path + '.next'
            if (![IO.File]::Exists($next)) {
                $temp = $next + '.' + [guid]::NewGuid().ToString('N') + '.tmp'
                try {
                    [IO.File]::WriteAllBytes($temp,$entry.Bytes)
                    if ((Get-FileHash -LiteralPath $temp).Hash -ne $entry.Hash) { throw "Staging failed for $next" }
                    [IO.File]::Move($temp,$next)
                    $entry.CreatedNext=$true
                } finally { if ([IO.File]::Exists($temp)) { [IO.File]::Delete($temp) } }
            }
            $receipt.Files += @{ Path=$next; SHA256=(Get-FileHash -LiteralPath $next).Hash }
        }
        $receipt.Status='STAGED_PAIR_NEXT'
    } else {
        # Resolve rollback material before changing either file. In-place writes keep all hardlinks.
        $backupDir = Join-Path $package ('rollback-' + [guid]::NewGuid().ToString('N'))
        foreach ($entry in $entries) {
            if ($entry.Observed -eq $entry.Hash) { continue }
            $null = [IO.Directory]::CreateDirectory($backupDir)
            $entry.Backup = Join-Path $backupDir $entry.Name
            $entry.Stream.Position=0
            $backup=[IO.File]::Open($entry.Backup,'CreateNew','ReadWrite','None')
            try {
                $entry.Stream.CopyTo($backup); $backup.Flush($true)
                if ((Get-StreamHash $backup) -ne $entry.Observed) { throw "Backup hash mismatch for $($entry.Name)" }
            } finally { $backup.Dispose() }
        }
        foreach ($entry in $entries) {
            if ($entry.Observed -ne $entry.Hash) {
                $entry.Changed=$true
                Write-Verified $entry.Bytes $entry.Stream $entry.Hash
            }
            $receipt.Files += @{ Path=$entry.Path; SHA256=(Get-StreamHash $entry.Stream); Backup=$entry.Backup }
        }
        $receipt.Status='DEPLOYED_PAIR_IN_PLACE'
    }
} catch {
    $failure = $_
    $errors = @()
    foreach ($entry in $entries) {
        try {
            if ($entry.Changed) { Write-Verified ([IO.File]::ReadAllBytes($entry.Backup)) $entry.Stream $entry.Observed }
            if ($entry.CreatedNext) { [IO.File]::Delete($entry.Path + '.next') }
        } catch { $errors += $_.Exception.Message }
    }
    if ($errors) { throw "Deployment failed ($failure). Rollback failed ($errors). Backups in $package" }
    throw $failure
} finally {
    foreach ($entry in $entries) { if ($entry.Stream) { $entry.Stream.Dispose() } }
}
if (!$busy) {
    foreach ($entry in $entries) {
        $next=$entry.Path+'.next'
        if ([IO.File]::Exists($next) -and (Get-FileHash -LiteralPath $next).Hash -eq $entry.Hash) { [IO.File]::Delete($next) }
    }
}
$receipt | ConvertTo-Json -Depth 4 | Tee-Object -FilePath (Join-Path $package 'deployment.json')
