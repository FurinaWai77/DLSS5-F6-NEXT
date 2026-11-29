#requires -Version 7.0
[CmdletBinding()]
param([string]$OutputDirectory = 'build/dx12-preview-textures',
      [string]$DevCmd = 'D:/VS2022BuildTools/Common7/Tools/VsDevCmd.bat')
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$output = [IO.Directory]::CreateDirectory([IO.Path]::GetFullPath($OutputDirectory, $root)).FullName
$imgui = Join-Path $root 'OptiScaler/include/imgui'
$sources = @("$root/OptiScaler/menu/tests/Dx12PreviewTextureTests.cpp")
$sources += @('imgui.cpp','imgui_draw.cpp','imgui_widgets.cpp','imgui_tables.cpp','imgui_impl_dx12.cpp','misc/freetype/imgui_freetype.cpp') | ForEach-Object { Join-Path $imgui $_ }
$exe = Join-Path $output 'Dx12PreviewTextureTests.exe'
$command = 'call "{0}" -no_logo -arch=x64 -host_arch=x64 && cl /nologo /std:c++20 /EHsc /utf-8 /DNOMINMAX /DIMGUI_DISABLE_WIN32_FUNCTIONS /DIMGUI_DISABLE_DEFAULT_SHELL_FUNCTIONS /I"{1}" /I"{2}/OptiScaler/include" /I"{2}/external/freetype" /Fo:"{3}/" /Fe:"{4}" {5} /link d3d12.lib dxgi.lib d3dcompiler.lib "{2}/external/freetype/freetype.lib"' -f $DevCmd,$imgui,$root,$output,$exe,(($sources | ForEach-Object { '"{0}"' -f $_ }) -join ' ')
& cmd.exe /d /s /c $command *> (Join-Path $output 'compile.log')
if ($LASTEXITCODE) { throw "Build failed; see $output/compile.log" }
Push-Location -LiteralPath $output
try {
    & $exe
    if ($LASTEXITCODE) { throw 'DX12 WARP preview regression failed' }
} finally { Pop-Location }
