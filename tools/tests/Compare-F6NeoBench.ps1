#requires -Version 7.0
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string[]]$Receipt,
    [Parameter(Mandatory)][string]$OutputFile,
    [ValidateRange(0,100)][double]$TolerancePercent = 0
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
if ($Receipt.Count -lt 4 -or $Receipt.Count % 4) { throw 'Supply complete chronological ABBA or BAAB blocks.' }
$arms = @{ external = @{}; hosted = @{} }
$runs = @()
$seen = @{}
$identity = $null
$externalHash = $null
foreach ($path in $Receipt) {
    $file = Get-Item -LiteralPath $path
    if ($seen.ContainsKey($file.FullName)) { throw "Duplicate receipt: $path" }
    $seen[$file.FullName] = $true
    $row = Get-Content -Raw -LiteralPath $file.FullName | ConvertFrom-Json
    if (!$row.Pass -or !$row.NeoCpuBench -or $row.Case -ne 'before-sr-neo-unknown' -or
        !$row.AuthoredSelectionPreserved -or $row.AcceptedBench.Count -ne 32) { throw "Invalid benchmark receipt: $path" }
    $binaryRoot = Join-Path $file.DirectoryName 'inputs'
    $f6 = (Get-FileHash -LiteralPath (Join-Path $binaryRoot 'OptiScaler.dll')).Hash
    $dlss = (Get-FileHash -LiteralPath (Join-Path $binaryRoot 'nvngx_dlss.dll')).Hash
    if ($f6 -ne $row.ArtifactSHA256 -or $dlss -ne $row.RuntimeSHA256) { throw "Fixture hash mismatch: $path" }
    $keys = @($f6, $dlss, (Get-FileHash -LiteralPath (Join-Path $binaryRoot 'ReShade64.dll')).Hash)
    foreach ($manifest in 'host-source.json','neo-source.json') {
        $keys += (Get-FileHash -LiteralPath (Join-Path $file.DirectoryName $manifest)).Hash
    }
    if ($identity -and ($keys -join ':') -ne ($identity -join ':')) { throw "Unmatched inputs: $path" }
    $identity = $keys
    $arm = if ($row.HostedNeo) { 'hosted' } else { 'external' }
    if ($arm -eq 'external') {
        $hash = (Get-FileHash -LiteralPath (Join-Path $binaryRoot 'Dx11FsrBridge.dll')).Hash
        if ($hash -ne $row.NeoSHA256 -or ($externalHash -and $externalHash -ne $hash)) { throw "Unmatched external control: $path" }
        $externalHash = $hash
    }
    $values = @{ CpuUs=@(); Dx11QueueUs=@(); DrawNs=@(); DrawIndexedNs=@() }
    foreach ($sample in $row.AcceptedBench) {
        if ($sample.Round -ne ($values.CpuUs.Count+1)) { throw "Missing accepted frame: $path" }
        $values.CpuUs += $sample.CpuUs
        $values.Dx11QueueUs += $sample.Dx11QueueUs
    }
    foreach ($line in $row.Evidence) {
        if ($line -match '^neo bench: method=(Draw|DrawIndexed) round=(\d+) iterations=50000 ns_per_call=([\d.]+)$') {
            $metric = $Matches[1] + 'Ns'
            if ([int]$Matches[2] -ne ($values[$metric].Count+1)) { throw "Missing draw batch: $path" }
            $values[$metric] += [double]$Matches[3]
        }
    }
    if ($values.DrawNs.Count -ne 15 -or $values.DrawIndexedNs.Count -ne 15) { throw "Incomplete draw batches: $path" }
    foreach ($metric in $values.Keys) { $arms[$arm][$metric] = @($arms[$arm][$metric] | Where-Object { $null -ne $_ }) + $values[$metric] }
    $runs += [ordered]@{ Arm=$arm; PID=$row.PID; Receipt=$file.FullName; ReceiptSHA256=(Get-FileHash -LiteralPath $file.FullName).Hash }
}
for ($index=0; $index -lt $runs.Count; $index+=4) {
    $order = $runs[$index..($index+3)].Arm -join ','
    if ($order -notin 'external,hosted,hosted,external','hosted,external,external,hosted') { throw "Unbalanced benchmark block: $order" }
}
function Get-Quantiles([double[]]$Values) {
    [array]::Sort($Values)
    if ($Values[0] -le 0 -or ![double]::IsFinite($Values[-1])) { throw 'Invalid timing samples' }
    $count = $Values.Count
    @{ Median=($Values[($count/2)-1]+$Values[$count/2])/2; P95=$Values[[math]::Ceiling($count*.95)-1] }
}
$metrics = foreach ($metric in 'DrawNs','DrawIndexedNs','CpuUs','Dx11QueueUs') {
    $external = Get-Quantiles $arms.external[$metric]
    $hosted = Get-Quantiles $arms.hosted[$metric]
    foreach ($quantile in 'Median','P95') {
        $delta = 100*($hosted[$quantile]/$external[$quantile]-1)
        [pscustomobject]@{ Metric=$metric; Statistic=$quantile; SamplesPerArm=$arms.hosted[$metric].Count; External=$external[$quantile]; Hosted=$hosted[$quantile]; DeltaPercent=$delta; WithinTolerance=($delta -le $TolerancePercent) }
    }
}
$pass = @($metrics | Where-Object { !$_.WithinTolerance }).Count -eq 0
$report = [ordered]@{ WithinSampleGate=$pass; TolerancePercent=$TolerancePercent; GameTested=$false; ArtifactSHA256=$identity[0]; RuntimeSHA256=$identity[1]; CoreSHA256=$identity[2]; HostManifestSHA256=$identity[3]; NeoManifestSHA256=$identity[4]; ExternalSHA256=$externalHash; Runs=$runs; Metrics=$metrics }
$report | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath $OutputFile -Encoding utf8
$metrics | Format-Table -AutoSize
if (!$pass) { exit 1 }
