#requires -Version 7.4
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$project = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$scriptFile = Join-Path $project 'tools/runtime/Deploy-F6LibPair.ps1'
$tokens = $null
$errors = $null
$ast = [Management.Automation.Language.Parser]::ParseFile($scriptFile, [ref]$tokens, [ref]$errors)
if ($errors.Count) { throw ($errors -join "`n") }
foreach ($definition in $ast.EndBlock.Statements.Where({ $_ -is [Management.Automation.Language.FunctionDefinitionAst] })) {
    . ([scriptblock]::Create($definition.Extent.Text))
}

$checks = 0
function Assert-Case([bool]$Condition, [string]$Message) {
    $script:checks++
    if (!$Condition) { throw $Message }
}

$systemBytes = [IO.File]::ReadAllBytes((Join-Path $env:SystemRoot 'System32/kernel32.dll'))
Assert-Case ('GetProcAddress' -cin @(Get-PairExports $systemBytes)) 'PE parser did not find the expected system export.'
$systemBytes = $null

$fakeInstallation = Join-Path $project 'build/not-an-installation'
$fakeDll = Join-Path $fakeInstallation 'OptiScaler/local/F6-ASI/OptiScaler.dll'
$fakeLinks = @($fakeDll) + @('nap_cn','hk4e_cn','hkrpg_bilibili' | ForEach-Object {
    Join-Path $fakeInstallation "cache/games/$_/OptiRuntime/784CEF0274B47D8E/OptiScaler.dll"
})
Assert-Case ((@(Get-PairDllPaths $fakeInstallation $fakeDll $fakeLinks) -join ';') -eq ($fakeLinks -join ';')) 'Cache whitelist rejected sanctioned links.'
$fourGameLinks = $fakeLinks + @(Join-Path $fakeInstallation 'cache/games/custom_6bb2fb6c098e/OptiRuntime/784CEF0274B47D8E/OptiScaler.dll')
Assert-Case ((@(Get-PairDllPaths $fakeInstallation $fakeDll $fourGameLinks) -join ';') -eq ($fourGameLinks -join ';')) 'Cache whitelist rejected sanctioned 4-game links.'
$invalidLinks = $fakeLinks.Clone()
$invalidLinks[2] = $invalidLinks[2].Replace('hk4e_cn', 'unauthorized_cn')
$rejected = $false
try { $null = Get-PairDllPaths $fakeInstallation $fakeDll $invalidLinks } catch { $rejected = $true }
Assert-Case $rejected 'Cache whitelist accepted an unexpected link.'
$rejectedExtra = $false
$invalidFiveLinks = $fakeLinks + @(Join-Path $fakeInstallation 'cache/games/unauthorized_cn/OptiRuntime/784CEF0274B47D8E/OptiScaler.dll')
try { $null = Get-PairDllPaths $fakeInstallation $fakeDll $invalidFiveLinks } catch { $rejectedExtra = $true }
Assert-Case $rejectedExtra 'Cache whitelist accepted an unexpected 5th link.'

$realWrite = ${function:Write-PairBytes}
$failPath = $null
function Get-PairExports([byte[]]$Bytes) { if ($Bytes[0] -eq 42) { 'F6ModGetApiV6' } }
function Write-PairBytes([IO.FileStream]$Stream, [byte[]]$Bytes, [string]$Hash) {
    if ($Stream.Name -eq $failPath -and $Bytes[0] -eq 42) {
        $Stream.Position = 0
        $Stream.WriteByte(42)
        throw 'Injected failure after changing the third ASI.'
    }
    & $realWrite $Stream $Bytes $Hash
}

$root = [IO.Directory]::CreateTempSubdirectory('f6-lib-pair-test-').FullName
Assert-PairPath $root $true

function Invoke-Fixture([string]$Name, [string]$Export = 'F6ModGetApiV6') {
    $receipt = [ordered]@{
        ExpectedAsiExport = $Export; InstalledChanged = $false
        Candidates = @($candidates.Dll, $candidates.Asi | ForEach-Object {
            [ordered]@{ Path = $_.Path; Sha256 = $_.Sha256; ObservedSha256 = $null; Exports = @() }
        })
        TransactionPath = Join-Path $root "$Name.transaction.json"; ReceiptPath = Join-Path $root "$Name.receipt.json"
    }
    Invoke-PairTransaction $receipt $candidates {
        New-PairEntry OptiScaler $dllPaths $candidates.Dll $oldDllHash
        Get-PairAsiEntries $asiPaths $candidates.Asi $oldAsiHash
    }
    Get-Content -LiteralPath $receipt.ReceiptPath -Raw | ConvertFrom-Json
}

function Assert-Installed([string]$DllHash, [string]$AsiHash) {
    foreach ($path in $dllPaths) { Assert-Case ((Get-FileHash -LiteralPath $path).Hash -eq $DllHash) "Wrong DLL bytes: $path" }
    foreach ($path in $asiPaths) { Assert-Case ((Get-FileHash -LiteralPath $path).Hash -eq $AsiHash) "Wrong ASI bytes: $path" }
}

try {
    $dllPaths = @(0..3 | ForEach-Object { Join-Path $root "host-$_.fixture" })
    $asiPaths = @(0..3 | ForEach-Object { Join-Path $root "asi-$_.fixture" })
    $oldDll = [byte[]](11,12,13)
    $oldAsi = [byte[]](21,22,23,24)
    $oldDllHash = Get-PairByteHash $oldDll
    $oldAsiHash = Get-PairByteHash $oldAsi
    [IO.File]::WriteAllBytes($dllPaths[0], $oldDll)
    foreach ($path in $dllPaths[1..3]) { $null = New-Item -ItemType HardLink -Path $path -Target $dllPaths[0] }
    foreach ($path in $asiPaths) { [IO.File]::WriteAllBytes($path, $oldAsi) }
    $candidates = @{
        Dll = @{ Path = Join-Path $root 'host-candidate.fixture'; Stream = $null; Bytes = $null; Sha256 = '' }
        Asi = @{ Path = Join-Path $root 'asi-candidate.fixture'; Stream = $null; Bytes = $null; Sha256 = '' }
    }
    [IO.File]::WriteAllBytes($candidates.Dll.Path, [byte[]](31,32,33,34,35))
    [IO.File]::WriteAllBytes($candidates.Asi.Path, [byte[]](42,43))
    foreach ($candidate in $candidates.Values) { $candidate.Sha256 = (Get-FileHash -LiteralPath $candidate.Path).Hash }

    $busy = [IO.File]::Open($asiPaths[3], 'Open', 'Read', 'Read')
    try { $result = Invoke-Fixture 'busy' } finally { $busy.Dispose() }
    Assert-Case ($result.Status -eq 'DEFERRED_PAIR_IN_USE' -and $result.BlockedPath -eq $asiPaths[3]) 'Busy cached ASI did not block the transaction.'
    Assert-Case (!(Test-Path (Join-Path $root 'busy.transaction.json'))) 'Transaction began despite a busy ASI.'
    Assert-Installed $oldDllHash $oldAsiHash

    $pending = $dllPaths[2] + '.next'
    [IO.File]::WriteAllText($pending, 'unrelated pending input')
    $result = Invoke-Fixture 'sidecar'
    Assert-Case ($result.Status -eq 'REJECTED_PAIR_UNCHANGED' -and [IO.File]::Exists($pending)) 'Existing cache sidecar was not safely rejected.'
    [IO.File]::Delete($pending)
    $lastAsi = $asiPaths[3]
    [IO.File]::WriteAllBytes($lastAsi, [byte[]](51,52,53))
    $unexpectedHash = (Get-FileHash -LiteralPath $lastAsi).Hash
    $result = Invoke-Fixture 'wrong-old'
    Assert-Case ($result.Status -eq 'REJECTED_PAIR_UNCHANGED' -and $result.Files[4].ObservedOldSha256 -eq $unexpectedHash) 'Mismatched final cache ASI was not rejected.'
    Assert-Case (!(Test-Path (Join-Path $root 'wrong-old.transaction.json'))) 'Transaction began with a stale cache ASI.'
    Assert-Case ((Get-FileHash -LiteralPath $lastAsi).Hash -eq $unexpectedHash) 'Stale cache ASI was changed.'
    [IO.File]::WriteAllBytes($lastAsi, $oldAsi)
    $verifiedAsiHash = $candidates.Asi.Sha256
    $candidates.Asi.Sha256 = '0' * 64
    $result = Invoke-Fixture 'wrong-candidate'
    Assert-Case ($result.Status -eq 'REJECTED_PAIR_UNCHANGED' -and $result.Candidates[1].ObservedSha256 -eq $verifiedAsiHash) 'Wrong candidate SHA was not rejected.'
    $candidates.Asi.Sha256 = $verifiedAsiHash
    $result = Invoke-Fixture 'wrong-export' -Export F6ModGetApiV5
    Assert-Case ($result.Status -eq 'REJECTED_PAIR_UNCHANGED') 'Wrong ASI export was not rejected.'
    Assert-Installed $oldDllHash $oldAsiHash

    $failPath = $asiPaths[2]
    $result = Invoke-Fixture 'partial-write'
    $failPath = $null
    Assert-Case ($result.Status -eq 'FAILED_PAIR_ROLLED_BACK' -and !$result.InstalledChanged) 'Mid-write failure was not rolled back.'
    Assert-Case ([IO.File]::Exists($result.TransactionPath)) 'Pre-write transaction record was not retained.'
    Assert-Installed $oldDllHash $oldAsiHash

    $result = Invoke-Fixture 'deploy'
    Assert-Case ($result.Status -eq 'DEPLOYED_PAIR_IN_PLACE' -and $result.InstalledChanged) 'Pair did not deploy in fixture.'
    Assert-Case ($result.Files.Count -eq 5 -and $result.Files[0].Paths.Count -eq 4) 'Receipt did not list all five file objects and four DLL paths.'
    Assert-Case ($result.Candidates[1].Exports -contains 'F6ModGetApiV6') 'ASI exports missing from receipt.'
    Assert-Case (@(Get-ChildItem -LiteralPath $root -Filter '*.next').Count -eq 0) 'A sidecar was created.'
    Assert-Case (@(Get-ChildItem -LiteralPath $root -Filter '*.fixture').Count -eq 10) 'Unexpected copies were created.'
    Assert-Installed $candidates.Dll.Sha256 $candidates.Asi.Sha256
    [IO.File]::WriteAllBytes($dllPaths[0], $oldDll)
    foreach ($path in $asiPaths) { [IO.File]::WriteAllBytes($path, $oldAsi) }
    [IO.File]::Delete($asiPaths[2])
    $null = New-Item -ItemType HardLink -Path $asiPaths[2] -Target $asiPaths[0]
    $rogue = Join-Path $root 'outside.fixture'
    $null = New-Item -ItemType HardLink -Path $rogue -Target $asiPaths[0]
    $result = Invoke-Fixture 'outside-asi'
    Assert-Case ($result.Status -eq 'REJECTED_PAIR_UNCHANGED') 'ASI outside the whitelist was accepted.'
    Assert-Installed $oldDllHash $oldAsiHash
    [IO.File]::Delete($rogue)
    $result = Invoke-Fixture 'shared-asi'
    Assert-Case ($result.Status -eq 'DEPLOYED_PAIR_IN_PLACE' -and $result.Files.Count -eq 4) 'Shared ASI not updated exactly once.'
    Assert-Case ($result.Files[1].Paths.Count -eq 2 -and $asiPaths[2] -in $result.Files[1].Paths) 'Receipt missing shared ASI alias.'
    Assert-Installed $candidates.Dll.Sha256 $candidates.Asi.Sha256
    "Passed $checks F6 Lib pair deployment checks (isolated fixture only)."
} finally {
    foreach ($file in Get-ChildItem -LiteralPath $root -File) { [IO.File]::Delete($file.FullName) }
    [IO.Directory]::Delete($root)
}
