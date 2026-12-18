# SPDX-License-Identifier: GPL-3.0-or-later
# Produce a separate OptiScaler.ini. Never edit the source or a launcher profile.
[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][string]$InputIni,
    [ValidateSet('2','4')][string]$Multiplier = '2',
    [string]$OutputDir = (Join-Path $PSScriptRoot 'profile')
)
$ErrorActionPreference = 'Stop'
$source = (Get-Item -LiteralPath $InputIni).FullName
$encoding = [Text.UTF8Encoding]::new($false,$true)
$original = [IO.File]::ReadAllText($source,$encoding)
$target = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath((Join-Path $OutputDir 'OptiScaler.ini'))
if (Test-Path -LiteralPath $target) { throw "Output already exists. Choose another -OutputDir. $target" }
$settings = [ordered]@{
    Upscalers = [ordered]@{ Dx11Upscaler='dlss_12' }
    FrameGen = [ordered]@{ Enabled='true'; External='false'; FGInput='Upscaler'; FGOutput='XeFG' }
    XeFG = [ordered]@{ InterpolationCount=([int]$Multiplier - 1).ToString(); UIComposition='false' }
    DlssNr = [ordered]@{
        GenshinPresentPipeline='true'; FinishedPicture='false'; RunBeforeSR='false'; DeferredDLSS='false'
        LegacyGenshinScene='false'; NativeMotion='false'; ColourEncoding='auto'
    }
    InitFlags = [ordered]@{ HDR='auto' }
    HDR = [ordered]@{ ForceHDR='false'; SkipColorSpace='false' }
    fakenvapi = [ordered]@{ ForceXeLL='false' }
}
$lines = [Collections.Generic.List[string]]::new()
$section = ''
$seen = @{}
function Complete-HdrSection([string]$Name) {
    if (!$settings.Contains($Name)) { return }
    foreach ($key in $settings[$Name].Keys) {
        if (!$seen.ContainsKey("$Name/$key")) { $lines.Add("$key = $($settings[$Name][$key])") }
    }
}
foreach ($line in ($original -split "\r?\n")) {
    if ($line -match '^\s*\[([^\]]+)\]\s*(?:[;#].*)?$') {
        $next = $Matches[1].Trim()
        Complete-HdrSection $section
        $section = $next
        if ($settings.Contains($section) -and $seen.ContainsKey($section)) { throw "Duplicate section [$section]" }
        $seen[$section] = $true
    } elseif ($settings.Contains($section) -and $line -match '^\s*([^=;#\s]+)\s*=') {
        $key = $Matches[1]
        if ($settings[$section].Contains($key)) {
            if ($seen.ContainsKey("$section/$key")) { throw "Duplicate key [$section] $key" }
            $seen["$section/$key"] = $true
            $lines.Add("$key = $($settings[$section][$key])")
            continue
        }
    }
    $lines.Add($line)
}
if (!$seen.ContainsKey('FrameGen') -or !$seen.ContainsKey('DlssNr')) {
    throw 'Choose an existing F6 OptiScaler.ini with [FrameGen] and [DlssNr].'
}
Complete-HdrSection $section
foreach ($sectionName in $settings.Keys) {
    if (!$seen.ContainsKey($sectionName)) {
        $lines.Add("[$sectionName]")
        Complete-HdrSection $sectionName
    }
}
$null = New-Item -ItemType Directory -Force -Path (Split-Path -Parent $target)
$stream = [IO.File]::Open($target,[IO.FileMode]::CreateNew,[IO.FileAccess]::Write)
try {
    $bytes = $encoding.GetBytes(($lines -join [Environment]::NewLine) + [Environment]::NewLine)
    $stream.Write($bytes,0,$bytes.Length)
} finally {
    $stream.Dispose()
}
Write-Output "XeFG $($Multiplier)x requested. The SDK enforces the hardware limit. Generated $target"
