# SPDX-License-Identifier: GPL-3.0-or-later
# Produce a separate OptiScaler.ini for the F6 internal HDR10 trial.
# Never edit the source or a launcher profile.
[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][string]$InputIni,
    # preserve = keep the existing [DLSSG] request; 2/4 = set 1/3 generated frames.
    [ValidateSet('preserve','2','4')][string]$Multiplier = 'preserve',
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
    # Keep the original F6 frame-generation chain. dlssg_for_sm86 keeps
    # DLSSG as the host output and runs its own XeSS-FG model; do not force
    # OptiScaler's XeFG route (it is slower and SDK-limited to 2x here).
    FrameGen = [ordered]@{ Enabled='true'; External='false'; FGInput='Upscaler'; FGOutput='DLSSG' }
    # F6 HDR requires NR off. NR HDR remains available from the NR page and
    # automatically disables this HDR path.
    DlssNr = [ordered]@{ Enabled='false'; ColourEncoding='auto' }
    InitFlags = [ordered]@{ HDR='auto' }
    HDR = [ordered]@{ ForceHDR='false'; SkipColorSpace='false' }
}
if ($Multiplier -ne 'preserve') {
    $settings['DLSSG'] = [ordered]@{ InterpolationCount=([int]$Multiplier - 1).ToString() }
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
Write-Output "F6 HDR DLSSG profile generated (NR off, original frame-generation chain kept). Enable NR in game to switch to NR HDR. Generated $target"
