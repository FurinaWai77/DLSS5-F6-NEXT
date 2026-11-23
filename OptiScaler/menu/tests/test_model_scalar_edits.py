"""Compile the real multi-frame ImGui numeric/commit path without OS input."""
from pathlib import Path
import subprocess

root = Path(__file__).resolve().parents[3]
out = root / 'build/model-scalar-edits'
out.mkdir(parents=True, exist_ok=True)
source = (root/'OptiScaler/dlssnr/DlssNr_Menu.cpp').read_text(encoding='utf-8-sig')
start = source.index('static MenuEdits::PendingFloats pendingSliderEdits;')
end = source.index('// Only a deliberate selection writes config.',start)
(out/'ModelScalarEditsProduction.inl').write_text(source[start:end],encoding='utf-8')
imgui = root/'OptiScaler/include/imgui'
sources = [root/'OptiScaler/menu/tests/ModelScalarEditsTests.cpp']
sources += [imgui/name for name in ('imgui.cpp','imgui_draw.cpp','imgui_widgets.cpp','imgui_tables.cpp','misc/freetype/imgui_freetype.cpp')]
includes = [root/'OptiScaler',root/'OptiScaler/include',root/'external/simpleini',root/'external/freetype',imgui,out]
command = 'cl /nologo /utf-8 /std:c++20 /EHsc /W4 /Od /MT /DIMGUI_DISABLE_WIN32_FUNCTIONS /DIMGUI_DISABLE_DEFAULT_SHELL_FUNCTIONS '
command += ' '.join('/I"'+str(p)+'"' for p in includes)+' '
command += ' '.join('"'+str(p)+'"' for p in sources)+' '
command += '"'+str(root/'external/freetype/freetype.lib')+'" /Fe:"'+str(out/'ModelScalarEditsTests.exe')+'"'
batch = out/'compile.cmd'
batch.write_text('@echo off\ncall "D:/VS2022BuildTools/Common7/Tools/VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64\nif errorlevel 1 exit /b %errorlevel%\n'+command+'\nexit /b %errorlevel%\n',encoding='utf-8',newline='\r\n')
with (out/'compile.log').open('w',encoding='utf-8') as log:
    result = subprocess.run(['cmd.exe','/d','/c',str(batch)],cwd=out,stdout=log,stderr=subprocess.STDOUT)
if result.returncode:
    print((out/'compile.log').read_text(encoding='utf-8',errors='replace'))
    raise SystemExit(result.returncode)
subprocess.run([str(out/'ModelScalarEditsTests.exe')],cwd=out,check=True,timeout=30)
