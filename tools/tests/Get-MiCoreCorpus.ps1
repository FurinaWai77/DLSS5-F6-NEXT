#requires -Version 7.0
[CmdletBinding()]
param(
    [string]$ConfigRoot,
    [switch]$PublicPackages,
    [switch]$BuildProbeOnly,
    [string]$OutputRoot,
    [string]$DevCmd = 'D:/VS2022BuildTools/Common7/Tools/VsDevCmd.bat',
    [string]$Python = 'D:/APPS/conda/python.exe'
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$output = if ($OutputRoot) { [IO.Path]::GetFullPath($OutputRoot) } else { Join-Path $root 'build/mi-core-corpus' }
$null = [IO.Directory]::CreateDirectory($output)
$publicSources = @()
if ($PublicPackages -and $BuildProbeOnly) { throw 'Select PublicPackages or BuildProbeOnly, not both.' }
if ($PublicPackages) {
    if ($ConfigRoot) { throw 'Use PublicPackages or an existing ConfigRoot, not both.' }
    $config = Join-Path $output 'inputs'
    $packages = @(
        @{ Game = 'YS'; Core = 'GIMI'; Repository = 'SilentNightSound/GIMI-Package'; Tag = 'v8.9.4'; Commit = '5c5328968d189726660337d1a00cbef895bd8120'; Asset = 'GIMI-PACKAGE-v8.9.4.zip'; Sha256 = 'E78089067E4852EE672F0062E41A1C1D0351ECC421C1FC7CDB90832B0F3F6DA8' },
        @{ Game = 'SR'; Core = 'SRMI'; Repository = 'SpectrumQT/SRMI-Package'; Tag = 'v2.4.3'; Commit = '5ed58b01dec8332db785f0654bbab03f96f5c8df'; Asset = 'SRMI-TEST-PACKAGE-v2.4.3.zip'; Sha256 = '71A22E633A88C6B8BB2A154D91E2B91E18D8E8124575FE84E34D816F285F3A3E' },
        @{ Game = 'ZZZ'; Core = 'ZZMI'; Repository = 'leotorrez/ZZMI-Package'; Tag = 'v1.5.2'; Commit = '0f761241b20279849267eb179c7c2a05cff521c4'; Asset = 'ZZMI-PACKAGE-v1.5.2.zip'; Sha256 = 'DCE62CEE6FB83EDA25C29AC5E0DBD37055EFEAE0C6E5D90FA0133A4B52A57EDC' }
    )
    foreach ($package in $packages) {
        $url = 'https://github.com/{0}/releases/download/{1}/{2}' -f $package.Repository,$package.Tag,$package.Asset
        $archivePath = Join-Path $output $package.Asset
        if (!(Test-Path -LiteralPath $archivePath) -or (Get-FileHash -LiteralPath $archivePath -Algorithm SHA256).Hash -ne $package.Sha256) {
            & $Python -c 'import pathlib,sys,urllib.request; request=urllib.request.Request(sys.argv[1],headers={"User-Agent":"F6-MI-Corpus/1.0"}); response=urllib.request.urlopen(request,timeout=30); pathlib.Path(sys.argv[2]).write_bytes(response.read()); response.close()' $url $archivePath
            if ($LASTEXITCODE -ne 0) { throw "Cannot download pinned public package: $($package.Asset)" }
        }
        if ((Get-FileHash -LiteralPath $archivePath -Algorithm SHA256).Hash -ne $package.Sha256) {
            throw "Pinned public package checksum mismatch: $($package.Asset)"
        }
        $inventory = @()
        $archive = [IO.Compression.ZipFile]::OpenRead($archivePath)
        try {
            $prefix = "Core/$($package.Core)/"
            foreach ($entry in $archive.Entries) {
                if (!$entry.Name) { continue }
                $relative = if ($entry.FullName -eq 'd3dx.ini') { 'd3dx.ini' }
                    elseif ($entry.FullName.StartsWith($prefix, [StringComparison]::Ordinal)) {
                        $package.Core + '/' + $entry.FullName.Substring($prefix.Length)
                    } else { continue }
                $destination = Join-Path (Join-Path $config $package.Game) $relative
                $null = [IO.Directory]::CreateDirectory((Split-Path $destination -Parent))
                $inputStream = $entry.Open()
                try {
                    $outputStream = [IO.File]::Create($destination)
                    try { $inputStream.CopyTo($outputStream) } finally { $outputStream.Dispose() }
                } finally { $inputStream.Dispose() }
                $inventory += [pscustomobject]@{ ArchivePath = $entry.FullName; Relative = $relative;
                    Bytes = $entry.Length; Sha256 = (Get-FileHash -LiteralPath $destination -Algorithm SHA256).Hash }
            }
        } finally { $archive.Dispose() }
        $publicSources += [pscustomobject]@{ Game = $package.Game; Repository = $package.Repository;
            Tag = $package.Tag; Commit = $package.Commit; Url = $url; Archive = $archivePath;
            Sha256 = $package.Sha256; Files = $inventory }
    }
} elseif (!$BuildProbeOnly) {
    if (!$ConfigRoot) { throw 'Provide ConfigRoot or select PublicPackages.' }
    $config = (Get-Item -LiteralPath $ConfigRoot).FullName
}
$executable = Join-Path $output 'MiCoreCorpus.exe'
$sources = @('OptiScaler/mods/gimi/tests/core_corpus.cpp', 'OptiScaler/mods/gimi/GimiConfig.cpp',
    'OptiScaler/mods/gimi/GimiHostConfig.cpp', 'OptiScaler/mods/gimi/GimiPlan.cpp')
$quotedSources = ($sources | ForEach-Object { '"' + (Join-Path $root $_) + '"' }) -join ' '
$command = 'call "{0}" -no_logo -arch=x64 -host_arch=x64 && cl /nologo /utf-8 /std:c++20 /EHsc /W4 /WX /Od /D_SILENCE_CXX20_U8PATH_DEPRECATION_WARNING /I"{1}/OptiScaler" /I"{1}/external" /Fe:"{2}" /Fo:"{3}/" {4}' -f $DevCmd,$root,$executable,$output,$quotedSources
& cmd.exe /d /s /c $command *> (Join-Path $output 'compile.log')
if ($LASTEXITCODE -ne 0) { throw "Core corpus tool compilation failed; see $output/compile.log" }
if ($BuildProbeOnly) { Write-Output $executable; return }
$games = @(
    @{ Game = 'YS'; Core = 'GIMI'; ExpectedFiles = 21 },
    @{ Game = 'SR'; Core = 'SRMI'; ExpectedFiles = 4 },
    @{ Game = 'ZZZ'; Core = 'ZZMI'; ExpectedFiles = 16 }
)
$results = @()
foreach ($game in $games) {
    $gameRoot = Join-Path $config $game.Game
    $coreRoot = Join-Path $gameRoot $game.Core
    $mainSource = [IO.File]::ReadAllText((Join-Path $coreRoot 'main.ini'))
    $version = [regex]::Match($mainSource, '(?m)^global\s+\$version\s*=\s*([0-9]+(?:\.[0-9]+)*)\s*\r?$')
    if (!$version.Success) { throw "Missing Core version declaration for $($game.Game)" }
    $requestFile = Join-Path $output ($game.Game + '-request.json')
    @{ root = $coreRoot; namespaceRoot = $gameRoot } | ConvertTo-Json | Set-Content -LiteralPath $requestFile -Encoding utf8NoBOM
    $reportFile = Join-Path $output ($game.Game + '-corpus.json')
    & $executable $requestFile > $reportFile
    if ($LASTEXITCODE -ne 0) { throw "Core load failed for $($game.Game); see $reportFile" }
    $report = Get-Content -LiteralPath $reportFile -Raw | ConvertFrom-Json
    if ($report.files.Count -ne $game.ExpectedFiles) { throw "Core closure changed for $($game.Game): $($report.files.Count) files" }
    $files = foreach ($file in $report.files) {
        $item = Get-Item -LiteralPath $file.path
        [pscustomobject]@{ Path = $item.FullName; Relative = $file.relative; Namespace = $file.namespace;
            PackageRoot = $file.packageRoot; Bytes = $item.Length; Sha256 = (Get-FileHash -LiteralPath $item.FullName -Algorithm SHA256).Hash }
    }
    $hostIni = Join-Path $gameRoot 'd3dx.ini'
    $results += [pscustomobject]@{ Game = $game.Game; ReportedCoreVersion = $version.Groups[1].Value; CoreRoot = $coreRoot;
        HostIni = $hostIni; HostSha256 = (Get-FileHash -LiteralPath $hostIni -Algorithm SHA256).Hash;
        HostImported = $false; Executed = $false; Sections = $report.sections; Compiled = $report.compiled;
        CompileDiagnostics = $report.compileDiagnostics; Files = @($files) }
    Write-Output "$($game.Game): $($files.Count) Core INIs loaded; compiled=$($report.compiled); no Core commands executed"
}
$sourceHashes = $sources | ForEach-Object { [pscustomobject]@{ Path = $_; Sha256 = (Get-FileHash -LiteralPath (Join-Path $root $_) -Algorithm SHA256).Hash } }
[pscustomobject]@{ Schema = 1; TimestampUtc = [DateTime]::UtcNow.ToString('O');
    XxmiReference = '065dc746c21c71ef48bbc93cb6b90b3dcdf766e6';
    LocalDataSnapshot = !$PublicPackages; PublicReleaseIdentityVerified = [bool]$PublicPackages;
    PublicSources = $publicSources;
    ToolSha256 = (Get-FileHash -LiteralPath $executable -Algorithm SHA256).Hash;
    Sources = @($sourceHashes); Games = $results } | ConvertTo-Json -Depth 12 |
    Set-Content -LiteralPath (Join-Path $output 'corpus-manifest.json') -Encoding utf8NoBOM
Write-Output "Manifest: $output/corpus-manifest.json"
