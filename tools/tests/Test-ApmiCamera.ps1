#requires -Version 7.0
[CmdletBinding()]
param([Parameter(Mandatory)][string]$OriginalIni)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path "$PSScriptRoot/../..").Path
$original = (Get-Item -LiteralPath $OriginalIni).FullName
$mi = "$root/OptiScaler/mods/gimi"
$out = [IO.Directory]::CreateDirectory("$root/build/apmi-camera-test").FullName
$pcre = "$mi/third_party/pcre2"
$project = [xml](Get-Content -LiteralPath "$root/OptiScaler/OptiScaler.vcxproj" -Raw)
$cSources = @($project.Project.ItemGroup.ClCompile.Include | Where-Object { $_ -like '*third_party\pcre2\src\*.c' } | ForEach-Object { '"{0}/OptiScaler/{1}"' -f $root,$_ })
if (!$cSources) { throw 'No project PCRE2 sources found' }
$cpp = @('tests/apmi/camera_gpu.cpp','GimiConfig.cpp','GimiHostConfig.cpp','GimiPlan.cpp','GimiDrawCache.cpp','GimiFormats.cpp','GimiIdentity.cpp','GimiShaderSource.cpp','GimiShaderTools.cpp','GimiDxbcBridge.cpp','GimiDx11Executor.cpp','GimiCommands.cpp','GimiResources.cpp','GimiDds.cpp','GimiBufferCompute.cpp','GimiDebugOverlay.cpp') | ForEach-Object { '"{0}/{1}"' -f $mi,$_ }
$dev = 'D:/VS2022BuildTools/Common7/Tools/VsDevCmd.bat'
$commands = @('call "{0}" -no_logo -arch=x64 -host_arch=x64' -f $dev) + @(
    ('cl /nologo /c /O2 /w /MP /DPCRE2_STATIC=1 /DPCRE2_CODE_UNIT_WIDTH=8 /DHAVE_CONFIG_H /I"{0}/include" /I"{0}/src" {1}' -f $pcre,($cSources -join ' ')),
    ('cl /nologo /c /EHsc /O2 /w /MP /std:c++14 /DMIGOTO_DX=11 "{0}/third_party/dxbc/Assembler.cpp" "{0}/third_party/dxbc/SignatureParser.cpp"' -f $mi),
    ('cl /nologo /c /EHsc /O2 /W3 /MP8 /std:c++20 /utf-8 /DMIGOTO_DX=11 /DNOMINMAX /D_SILENCE_CXX20_U8PATH_DEPRECATION_WARNING /I"{0}/OptiScaler" /I"{0}/OptiScaler/include" /I"{0}/external/nvngx_dlss_sdk" /I"{0}/external/unordered_dense/include" /I"{0}/external/spdlog/include" {1}' -f $root,($cpp -join ' ')),
    ('link /nologo /out:camera_gpu.exe {0} d3d11.lib dxgi.lib dxguid.lib d3dcompiler.lib user32.lib' -f ((@($cSources + $cpp | ForEach-Object { [IO.Path]::GetFileNameWithoutExtension($_.Trim('"')) + '.obj' }) + 'Assembler.obj','SignatureParser.obj') -join ' ')))
Push-Location -LiteralPath $out
try {
    & cmd.exe /d /s /c ($commands -join ' && ') *> compile.log
    if ($LASTEXITCODE) { throw "Camera probe compilation failed: $out/compile.log" }
    foreach ($driver in 'warp','hardware') {
        & .\camera_gpu.exe $original $driver 2>&1 | Tee-Object -FilePath "$driver.txt"
        if ($LASTEXITCODE) { throw "Camera probe failed on $driver" }
    }
} finally { Pop-Location }
