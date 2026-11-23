#requires -Version 7.0
<#
Install only the NVFP4 model assets from the pinned upstream standard release.
DestinationDirectory is the OptiScaler/nvfp4 folder beside the consuming DLL.
No DLL, launcher setting, profile or NVIDIA runtime is installed.
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$DestinationDirectory,
    [string]$Archive
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$expected = '0E95E7FCD278E1FD97460D3C1C12DE6F2F85CB83CDF94D1DD4C6F8EDDE7CAFA5'
if (!$Archive) {
    $cache = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../../build/reference/wils-v0.9.0'))
    $null = [IO.Directory]::CreateDirectory($cache)
    $Archive = Join-Path $cache 'OptiScaler-NR-v0.9.0.zip'
    if (!(Test-Path -LiteralPath $Archive)) {
        Invoke-WebRequest -Uri 'https://github.com/wilsjo2/OptiScaler-DLSSNR-PreSR-Multipass/releases/download/v0.9.0/OptiScaler-NR-v0.9.0.zip' -OutFile $Archive
    }
}
$Archive = (Get-Item -LiteralPath $Archive).FullName
if ((Get-FileHash -LiteralPath $Archive -Algorithm SHA256).Hash -ne $expected) {
    throw 'NVFP4 release archive SHA256 does not match the pinned v0.9.0 release.'
}
$targetRoot = [IO.Path]::GetFullPath($DestinationDirectory)
$targetPrefix = $targetRoot.TrimEnd([IO.Path]::DirectorySeparatorChar) + [IO.Path]::DirectorySeparatorChar
$prefix = 'OptiScaler/nvfp4/'
$zip = [IO.Compression.ZipFile]::OpenRead($Archive)
$files = 0
$bytes = 0L
try {
    foreach ($entry in $zip.Entries) {
        $entryPath = $entry.FullName.Replace('\', '/')
        if (!$entryPath.StartsWith($prefix, [StringComparison]::Ordinal) -or !$entry.Name) {continue}
        $relative = $entryPath.Substring($prefix.Length)
        $target = [IO.Path]::GetFullPath((Join-Path $targetRoot $relative))
        if (!$target.StartsWith($targetPrefix, [StringComparison]::OrdinalIgnoreCase)) {throw 'Invalid model asset path.'}
        $null = [IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($target))
        [IO.Compression.ZipFileExtensions]::ExtractToFile($entry, $target, $true)
        ++$files
        $bytes += $entry.Length
    }
} finally {$zip.Dispose()}
if ($files -ne 92 -or $bytes -ne 306593493) {throw "Incomplete NVFP4 payload: $files files, $bytes bytes"}
[pscustomobject]@{Release='v0.9.0';Source='4016cd4b08903cd4d658840620ba52c1580a98ec';ArchiveSHA256=$expected;Destination=$targetRoot;Files=$files;Bytes=$bytes} | ConvertTo-Json
