#requires -Version 7.0
param([Parameter(Mandatory)][string]$Pair, [Parameter(Mandatory)][string]$DlssRuntime,
      [Parameter(Mandatory)][string]$OutputDirectory, [switch]$Packed,
      [switch]$IndirectAction, [switch]$ExpectSlot59Blocked, [string]$CorePath)
$ErrorActionPreference='Stop'
if ($ExpectSlot59Blocked -and !$IndirectAction) { throw '-ExpectSlot59Blocked requires -IndirectAction' }
if (!$CorePath) { $CorePath=Join-Path $Pair 'ReShade64.dll' }
$root=(Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '../../../..')).Path
$dir=[IO.Directory]::CreateDirectory([IO.Path]::GetFullPath($OutputDirectory)).FullName
if ($IndirectAction -and ((Test-Path -LiteralPath (Join-Path $dir 'OptiScaler.log')) -or
                         (Test-Path -LiteralPath (Join-Path $dir 'result.json')))) {
    throw 'Use a fresh OutputDirectory for each indirect run so receipts cannot come from an earlier run'
}
$null=[IO.Directory]::CreateDirectory((Join-Path $dir 'HoYoShade'))
$null=[IO.Directory]::CreateDirectory((Join-Path $dir 'shaders'))
$localAppData=[IO.Directory]::CreateDirectory((Join-Path $dir 'local-appdata')).FullName
Copy-Item -LiteralPath (Join-Path $Pair 'OptiScaler.dll') -Destination $dir -Force
Copy-Item -LiteralPath $CorePath -Destination (Join-Path $dir 'HoYoShade/ReShade64.dll') -Force
Copy-Item -LiteralPath $DlssRuntime -Destination (Join-Path $dir 'nvngx_dlss.dll') -Force
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'ExternalColorDepth.fx') -Destination (Join-Path $dir 'shaders') -Force
@"
[Upscalers]
Dx12Upscaler=dlss
[FrameGen]
Enabled=false
[DlssNr]
Enabled=false
[HoYoShade]
Enabled=true
Stage=1
[CAS]
Enabled=false
[OutputScaling]
Enabled=false
[Plugins]
Path=$dir/plugins
LoadAsiPlugins=false
[Libraries]
OptiDllPath=$dir
NvngxDlssPath=$dir
[Hotfix]
SkipFirstFrames=0
[Log]
LogToFile=true
LogToConsole=false
LogLevel=1
LogAsync=false
LogFileName=$dir/OptiScaler.log
"@ | Set-Content -LiteralPath (Join-Path $dir 'OptiScaler.ini') -Encoding utf8NoBOM
@"
[GENERAL]
PresetPath=$dir/probe.ini
EffectSearchPaths=$dir/shaders
PreprocessorDefinitions=RESHADE_DEPTH_INPUT_IS_REVERSED=0,RESHADE_DEPTH_INPUT_IS_UPSIDE_DOWN=0
[OVERLAY]
TutorialProgress=4
"@ | Set-Content -LiteralPath (Join-Path $dir 'ReShade.ini') -Encoding utf8NoBOM
'Techniques=ExternalColorDepth@ExternalColorDepth.fx' | Set-Content -LiteralPath (Join-Path $dir 'probe.ini') -Encoding utf8NoBOM
$cmd='call "D:/VS2022BuildTools/Common7/Tools/VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64 && cl /nologo /std:c++20 /EHsc /O2 /DNOMINMAX /I"{0}/external/nvngx_dlss_sdk" "{1}/ExternalNgxHost.cpp" /Fe:ZenlessZoneZero.exe /link d3d12.lib d3dcompiler.lib dxgi.lib' -f $root,$PSScriptRoot
Push-Location $dir
try {
    & cmd.exe /d /s /c $cmd *> compile.log
    if($LASTEXITCODE) { Get-Content compile.log -Tail 10; throw 'Host compilation failed' }
    $start=[Diagnostics.ProcessStartInfo]::new((Join-Path $dir 'ZenlessZoneZero.exe'))
    $start.WorkingDirectory=$dir; $start.UseShellExecute=$false; $start.CreateNoWindow=$true
    if ($Packed) { $start.ArgumentList.Add('packed') }
    if ($IndirectAction) { $start.ArgumentList.Add('indirect-action') }
    if ($ExpectSlot59Blocked) { $start.ArgumentList.Add('expect-slot59-blocked') }
    $start.RedirectStandardOutput=$start.RedirectStandardError=$true
    $start.Environment['F6_BEFORE_SR_CONFIG']=Join-Path $dir 'ReShade.ini'
    $start.Environment['LOCALAPPDATA']=$localAppData
    $p=[Diagnostics.Process]::Start($start)
    try {
        $stdout=$p.StandardOutput.ReadToEndAsync(); $stderr=$p.StandardError.ReadToEndAsync()
        if(!$p.WaitForExit(90000)){ $p.Kill(); $p.WaitForExit(); throw 'Dedicated fixture timed out' }
        $text=$stdout.GetAwaiter().GetResult()+$stderr.GetAwaiter().GetResult(); $text | Set-Content result.log; $text
        $oracle=if($ExpectSlot59Blocked){'four unfiltered indirect frames'}elseif($IndirectAction){'four successive filtered frames after action-only ExecuteIndirect'}else{'four successive filtered frames'}
        if($p.ExitCode -ne 0 -or !$text.Contains($oracle)) { throw "Hardware fixture failed with $($p.ExitCode)" }
        $receipt=if($ExpectSlot59Blocked){'external BeforeSR status=external-list-bindings-not-restorable .*blocking_binding_slot=59\b'}elseif($IndirectAction){'external BeforeSR ExecuteIndirect signature=action-only\b'}else{''}
        if($IndirectAction -and (!$text.Contains('READY four direct filtered frames') -or
            !(Select-String -LiteralPath 'OptiScaler.log' -SimpleMatch -Quiet -Pattern 'external BeforeSR recorded count='))) {
            throw 'Indirect fixture did not prove direct BeforeSR writeback first'
        }
        if($receipt -and !(Select-String -LiteralPath 'OptiScaler.log' -Quiet -Pattern $receipt)) {
            throw "Missing BeforeSR receipt: $receipt"
        }
        [ordered]@{
            f6Sha256=(Get-FileHash -LiteralPath 'OptiScaler.dll').Hash
            coreSha256=(Get-FileHash -LiteralPath 'HoYoShade/ReShade64.dll').Hash
            dlssSha256=(Get-FileHash -LiteralPath 'nvngx_dlss.dll').Hash
            oracle=$oracle; receipt=$receipt; packed=[bool]$Packed
        } | ConvertTo-Json | Set-Content -LiteralPath 'result.json' -Encoding utf8NoBOM
    } finally { $p.Dispose() }
} finally { Pop-Location }
