#requires -Version 7.0
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Artifact,
    [Parameter(Mandatory)][string]$HoYoShadeRoot,
    [Parameter(Mandatory)][string]$OutputDirectory,
    [string]$CoreArtifact
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$output = [IO.Path]::GetFullPath($OutputDirectory, $root)
if (Test-Path -LiteralPath $output) { throw "Output directory already exists: $output" }
$hoyo = (Resolve-Path -LiteralPath $HoYoShadeRoot).Path
$dll = (Get-Item -LiteralPath $Artifact).FullName
$template = Join-Path $root 'packaging/hoyoshade'

# Admit the audited files only. In particular the machine's shaders, add-ons,
# presets and INI can have different licensing or user-specific paths.
$assets = [ordered]@{
    'ReShade64.dll' = '3C981B4E0F85441AC3A3E91F8FBEC9CC0526DFC6E4F6AA83FFAE121E14BDA8D3','0CEE63F9C9F13F3AC909C5B4903F4DBB4B719A7AB3B4F13B0DEAF83C814B94F7'
    'LICENSE' = '67C68DBEBC660BB4EF66404E2C86172221FBD78C51EF30E33B9D764A3EE93EF8'
    'ReShade_LICENSE' = 'D2BB5EB908E9AA7AC2F7F4CF6441D62E1F6AC1256CF22BB5289516C9F30E5F0A'
    'reshade-shaders/Shaders/ReShade.fxh' = '6DABFBBAF968C3871905D2EA17F96572FF7B1CEC01310B5D0E5252B66B30174F'
    'reshade-shaders/Shaders/SweetFX/CAS.fx' = '91B98E9D3335CB8F21159EF4B55AED43E2B5C56A1FADEDE54D348408E41B357A'
}
$stage = Join-Path $output 'package'
$null = [IO.Directory]::CreateDirectory((Join-Path $stage 'HoYoShade/reshade-shaders/Textures'))
foreach ($entry in $assets.GetEnumerator()) {
    $dest = Join-Path $stage "HoYoShade/$($entry.Key)"
    $null = [IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($dest))
    $source = if ($entry.Key -eq 'ReShade64.dll' -and $CoreArtifact) { $CoreArtifact } else { Join-Path $hoyo $entry.Key }
    Copy-Item -LiteralPath $source -Destination $dest
    if ((Get-FileHash -LiteralPath $dest).Hash -notin @($entry.Value)) { throw "Asset differs from the audited version: $($entry.Key)" }
}
Copy-Item -LiteralPath (Join-Path $template 'ReShade.ini') -Destination (Join-Path $stage 'HoYoShade')
Copy-Item -LiteralPath (Join-Path $template 'Presets') -Recurse -Destination (Join-Path $stage 'HoYoShade')
Copy-Item -LiteralPath (Join-Path $template 'INSTALL.md'), (Join-Path $root 'LICENSE'), (Join-Path $root 'Licenses') -Recurse -Destination $stage
Copy-Item -LiteralPath $dll -Destination (Join-Path $stage 'OptiScaler.dll')
$hash = (Get-FileHash -LiteralPath (Join-Path $stage 'OptiScaler.dll')).Hash
$files = @(Get-ChildItem -LiteralPath $stage -File -Recurse | Sort-Object FullName | ForEach-Object {
    [ordered]@{ Path = [IO.Path]::GetRelativePath($stage, $_.FullName).Replace('\', '/'); SHA256 = (Get-FileHash -LiteralPath $_.FullName).Hash }
})
[ordered]@{ Schema = 1; F6SHA256 = $hash; Files = $files } | ConvertTo-Json -Depth 4 |
    Set-Content -LiteralPath (Join-Path $stage 'filelist.json') -Encoding utf8NoBOM

$zip = Join-Path $output ('F6-HoYoShade-x64-' + $hash.Substring(0, 8) + '.zip')
[IO.Compression.ZipFile]::CreateFromDirectory($stage, $zip, [IO.Compression.CompressionLevel]::Optimal, $false)
$archive = [IO.Compression.ZipFile]::OpenRead($zip)
try {
    foreach ($file in $files) {
        $entry = $archive.GetEntry($file.Path)
        if (!$entry) { throw "Missing archive entry: $($file.Path)" }
        $stream = $entry.Open()
        try { $actual = [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($stream)) }
        finally { $stream.Dispose() }
        if ($actual -ne $file.SHA256) { throw "Archive entry differs: $($file.Path)" }
    }
    if (!$archive.GetEntry('HoYoShade/reshade-shaders/Textures/')) { throw 'Missing texture directory' }
} finally { $archive.Dispose() }
[ordered]@{ Package = $zip; SHA256 = (Get-FileHash -LiteralPath $zip).Hash; F6SHA256 = $hash; Files = $files.Count } |
    ConvertTo-Json | Tee-Object -FilePath (Join-Path $output 'bundle-receipt.json')
