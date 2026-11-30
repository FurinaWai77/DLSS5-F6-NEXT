param([string]$OutputDirectory = 'build/mi-grant-transitions', [string]$DevCmd = 'D:/VS2022BuildTools/Common7/Tools/VsDevCmd.bat')
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path "$PSScriptRoot/../..").Path
$output = [IO.Directory]::CreateDirectory([IO.Path]::GetFullPath($OutputDirectory, $root)).FullName
function Read-Span($RelativePath, $Start, $End) {
    $text = [IO.File]::ReadAllText((Join-Path $root $RelativePath))
    $first = $text.IndexOf($Start, [StringComparison]::Ordinal)
    if ($first -lt 0) { throw "Missing start: $Start" }
    $last = $text.IndexOf($End, $first + $Start.Length, [StringComparison]::Ordinal)
    if ($last -lt 0) { throw "Missing end: $End" }
    $text.Substring($first, $last - $first)
}
$mesh = Read-Span 'OptiScaler/mods/gimi/GimiRuntime.cpp' 'static void ApplyMesh(' 'void InputFrame('
$grant = Read-Span 'OptiScaler/mods/gimi/GimiRuntime.cpp' 'static void ApplyTextures(' 'bool SelectPresentSource('
$texture = Read-Span 'OptiScaler/mods/textures/MiTextureStream.cpp' 'void Configure(Selection selection)' 'Statistics ReadStatistics()'
$zzz = Read-Span 'OptiScaler/mods/zzmi/ZzmiDx12.cpp' 'bool NeedsPresent() noexcept' 'bool RequestCapture('
$runner = [IO.File]::ReadAllText("$root/OptiScaler/mods/tests/GrantTransitions.cpp.in")
$runner = $runner.Replace('@MESH@', $mesh).Replace('@GRANT@', $grant).Replace('@TEXTURE@', $texture).Replace('@ZZZ@', $zzz)
$source = "$output/grant_transitions.cpp"
$exe = "$output/grant_transitions.exe"
[IO.File]::WriteAllText($source, $runner)
$command = 'call "{0}" -no_logo -arch=x64 -host_arch=x64 && cl /nologo /std:c++20 /EHsc /W4 /WX /Z7 /I"{4}/OptiScaler" /Fo:"{1}/grant_transitions.obj" /Fe:"{2}" "{3}"' -f $DevCmd,$output,$exe,$source,$root
cmd.exe /d /s /c $command *> "$output/grant-transitions-compile.log"
if ($LASTEXITCODE) { Get-Content "$output/grant-transitions-compile.log"; throw 'Transition fixture compilation failed' }
& $exe
if ($LASTEXITCODE) { throw "Transition fixture failed: $LASTEXITCODE" }
