#requires -Version 7.0
param([Parameter(Mandatory)][string]$Repository, [Parameter(Mandatory)][string]$BuildDirectory)
$ErrorActionPreference = 'Stop'
$pin = 'ee3590a8b3b4f85b794f7d80c9e423090ba34340'
$patch = Join-Path $PSScriptRoot '../OptiScaler/integration/neo/frontend.patch' -Resolve
$tag = (Get-FileHash -LiteralPath $patch).Hash.Substring(0,16)
$stage = Join-Path $BuildDirectory "neo-$($pin.Substring(0,12))-$tag"
$marker = Join-Path $stage 'ready'
if (Test-Path -LiteralPath $marker) { return $stage }
$Repository = (Resolve-Path -LiteralPath $Repository).Path
$null = [IO.Directory]::CreateDirectory($stage)
$zip = Join-Path $stage 'source.zip'
& git -C $Repository archive --format=zip "--output=$zip" $pin Dx11FsrBridge
if ($LASTEXITCODE) { throw "Neo source revision $pin is required" }
[IO.Compression.ZipFile]::ExtractToDirectory($zip, $stage, $true)
$gitDir = (& git -C $Repository rev-parse --absolute-git-dir)
Push-Location -LiteralPath $stage
try {
    & git "--git-dir=$gitDir" "--work-tree=$stage" apply --unidiff-zero --whitespace=nowarn $patch
    if ($LASTEXITCODE) { throw 'Hosted Neo source patch failed' }
} finally { Pop-Location }
$sdk = (Get-ItemProperty 'HKLM:\SOFTWARE\Microsoft\Windows Kits\Installed Roots').KitsRoot10
$fxc = Get-ChildItem -Path "$sdk/bin/*/x64/fxc.exe" | Sort-Object { [version]$_.Directory.Parent.Name } -Descending | Select-Object -First 1
if (!$fxc) { throw 'Windows SDK fxc.exe not found' }
& $fxc.FullName /nologo /O3 /WX /Ges /T cs_5_0 /E main /Vn k_neo_before_sr_ao /Fh "$stage/BeforeSrAoBytecode.h" "$stage/Dx11FsrBridge/ngx/BeforeSrAo.hlsl" | Out-Host
if ($LASTEXITCODE) { throw 'BeforeSR shader compile failed' }
[IO.File]::WriteAllText($marker, $pin)
return $stage
