#requires -Version 7.0
[CmdletBinding()]
param(
    [string]$OutputRoot,
    [string]$ApmiAttachShader,
    [string]$ApmiSkinShaders,
    [string]$DevCmd = 'D:/VS2022BuildTools/Common7/Tools/VsDevCmd.bat',
    [string]$ApmiSceneSkinShaders,
    [string]$ApmiBodyMeshes
)
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
$PSNativeCommandUseErrorActionPreference=$false
$shaderPath = $null
$skinPath = $null
$sceneSkinPath = $null
$bodyMeshPath = $null
$skinInputs = @()
if ($ApmiSkinShaders) {
    $skinPath = (Get-Item -LiteralPath $ApmiSkinShaders).FullName
    if (!$ApmiAttachShader) { $ApmiAttachShader = Join-Path $skinPath 'Attach.hlsl' }
    $skinInputs = @(foreach ($name in 'Attach.hlsl','SkinMorph.hlsl','SkinMorph_12.hlsl') {
        [pscustomobject]@{Name=$name;SHA256=(Get-FileHash -LiteralPath (Join-Path $skinPath $name)).Hash}
    })
}
if ($ApmiSceneSkinShaders) {
    if (!$skinPath) { throw 'Scene2 Skin fixtures also require -ApmiSkinShaders for the original Attach shader' }
    $skinInputs += [pscustomobject]@{Name='AttachRigid.hlsl';SHA256=(Get-FileHash -LiteralPath (Join-Path $skinPath 'AttachRigid.hlsl')).Hash}
    $sceneSkinPath = (Get-Item -LiteralPath $ApmiSceneSkinShaders).FullName
    $skinInputs += @(foreach ($name in 'Skin.hlsl','Skin_12.hlsl') {
        [pscustomobject]@{Name=$name;SHA256=(Get-FileHash -LiteralPath (Join-Path $sceneSkinPath $name)).Hash}
    })
}
if ($ApmiAttachShader) {
    $shaderPath = (Get-Item -LiteralPath $ApmiAttachShader).FullName
    $hash = (Get-FileHash -LiteralPath $shaderPath -Algorithm SHA256).Hash
    if ($hash -ne '2FB53677D54911D3E49F4444AF7C04C54834BB171922731E15D54C87815066E8') { throw 'Not the verified APMI attachment fixture shader' }
}
if ($ApmiBodyMeshes) {
    if (!$skinPath) { throw 'Body morph fixtures require -ApmiSkinShaders' }
    $bodyMeshPath = (Get-Item -LiteralPath $ApmiBodyMeshes).FullName
    $skinInputs += @(foreach ($name in '9c811314_0_10638_SourceId.buf','9c811314_0_10638_Captured.buf','9c811314_0_10638_Index.buf') {
        [pscustomobject]@{Name=$name;SHA256=(Get-FileHash -LiteralPath (Join-Path $bodyMeshPath $name)).Hash}
    })
}
$root=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$output=if($OutputRoot){[IO.Path]::GetFullPath($OutputRoot)}else{Join-Path $root 'build/mi-parameter-tests'}
$null=[IO.Directory]::CreateDirectory($output)
$exe=Join-Path $output 'MiParameters.exe'
$sourceNames=@('tests/parameter_pages.cpp','GimiConfig.cpp','GimiHostConfig.cpp','GimiPlan.cpp','GimiBufferCompute.cpp',
    'GimiCommands.cpp','GimiResources.cpp','GimiFormats.cpp','GimiIdentity.cpp','GimiDds.cpp','GimiDebugOverlay.cpp')
$skinFlags = ''
if ($skinPath) {
    $sourceNames += 'GimiDx11Executor.cpp','GimiDrawCache.cpp'
    $skinFlags = '/DF6_APMI_SKIN_FIXTURE /wd4005 /wd4100 /wd4244 /wd4458 /I"{0}/external/nvngx_dlss_sdk" /I"{0}/external/unordered_dense/include" /I"{0}/external/spdlog/include"' -f $root
}
$sources=$sourceNames | ForEach-Object { '"{0}/OptiScaler/mods/gimi/{1}"' -f $root,$_ }
# C4389 is retained in the existing authenticated overlay source comparator.
$command='call "{0}" -no_logo -arch=x64 -host_arch=x64 && cl /nologo /utf-8 /std:c++20 /EHsc /W4 /WX /wd4389 /O2 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /D_SILENCE_CXX20_U8PATH_DEPRECATION_WARNING /I"{1}/OptiScaler" /I"{1}/OptiScaler/include" /Fe:"{2}" /Fo:"{3}/" {5} {4} /link d3d11.lib dxgi.lib d3dcompiler.lib user32.lib' -f $DevCmd,$root,$exe,$output,($sources -join ' '),$skinFlags
& cmd.exe /d /s /c $command *> (Join-Path $output 'compile.log')
if($LASTEXITCODE -ne 0){Get-Content -LiteralPath (Join-Path $output 'compile.log') -Tail 30;throw 'MI parameter fixture compilation failed'}
$results=@()
$scratch=[IO.Directory]::CreateTempSubdirectory('f6-mi-parameter-')
foreach($driver in @('warp','hardware')){
    $case=Join-Path $output $driver
    $null=[IO.Directory]::CreateDirectory($case)
    $work=[IO.Directory]::CreateDirectory((Join-Path $scratch.FullName $driver)).FullName
    $previousShader = $env:F6_TEST_APMI_ATTACH_HLSL
    $previousSkin = $env:F6_TEST_APMI_SKIN_SHADERS
    $previousSceneSkin = $env:F6_TEST_APMI_SCENE_SKIN_SHADERS
    $previousBodyMeshes = $env:F6_TEST_APMI_BODY_MESHES
    try {
        $env:F6_TEST_APMI_ATTACH_HLSL = $shaderPath
        $env:F6_TEST_APMI_SKIN_SHADERS = $skinPath
        $env:F6_TEST_APMI_SCENE_SKIN_SHADERS = $sceneSkinPath
        $env:F6_TEST_APMI_BODY_MESHES = $bodyMeshPath
        $process=Start-Process -FilePath $exe -ArgumentList @($driver) -WorkingDirectory $work -WindowStyle Hidden -PassThru `
            -RedirectStandardOutput (Join-Path $case 'stdout.log') -RedirectStandardError (Join-Path $case 'stderr.log')
    } finally { $env:F6_TEST_APMI_ATTACH_HLSL = $previousShader; $env:F6_TEST_APMI_SKIN_SHADERS = $previousSkin; $env:F6_TEST_APMI_SCENE_SKIN_SHADERS = $previousSceneSkin; $env:F6_TEST_APMI_BODY_MESHES = $previousBodyMeshes }
    $null=$process.Handle
    $finished=$process.WaitForExit(60000)
    if(!$finished){$process.Kill();$process.WaitForExit()}
    $stdout=[IO.File]::ReadAllText((Join-Path $case 'stdout.log'))
    $passed=$finished -and $process.ExitCode -eq 0 -and $stdout.Contains("PASS MI parameter versions driver=$driver images=4100 batches=65")
    if ($ApmiAttachShader) { $passed = $passed -and $stdout.Contains('PASS APMI installed Attach.hlsl') }
    if ($skinPath) {
        $passed = $passed -and $stdout.Contains('PASS APMI installed Skin kernel blocks=1 vertices=65') -and
            $stdout.Contains('PASS APMI installed Skin kernel blocks=3 vertices=113511')
    }
    if ($sceneSkinPath) {
        $passed = $passed -and $stdout.Contains('PASS APMI installed Scene2 Skin kernel blocks=1 vertices=65') -and
            $stdout.Contains('PASS APMI installed Scene2 Skin kernel blocks=3 vertices=113511') -and
            $stdout.Contains('restored bound zero-stride vb3 and offset')
    }
    if ($bodyMeshPath) { $passed = $passed -and $stdout.Contains('PASS original body morph tables: 113511 vertices, 28 high IDs, short and long live windows, indexed high-ID vertex; GPU-only vb0 filter 12927375 consumed') }
    $results+=[pscustomobject]@{Driver=$driver;Passed=$passed;Pid=$process.Id;ExitCode=$process.ExitCode;TimedOut=!$finished;Output=$stdout.Trim();Directory=$case}
    Write-Output "$driver passed=$passed $($stdout.Trim())"
}
[pscustomobject]@{Utc=[DateTime]::UtcNow.ToString('O');ProductionSource=$root;HostSha256=(Get-FileHash -LiteralPath $exe).Hash;
    ActualDll=$false;RealGame=$false;ApmiSkinInputs=$skinInputs;Cases=$results} | ConvertTo-Json -Depth 6 |
    Set-Content -LiteralPath (Join-Path $output 'results.json') -Encoding utf8NoBOM
if(@($results | Where-Object{!$_.Passed}).Count){throw 'MI parameter GPU fixture failed'}
