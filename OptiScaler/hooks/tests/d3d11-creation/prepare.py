"""Run exact production creation hooks against real Detours and WARP objects.

--baseline also runs the same native/proxy conflict against an older source.
The fixture replaces MI policy, not the hook installation or routing code.
"""
import argparse
import hashlib
import json
import re
import subprocess
from pathlib import Path

root = Path(__file__).resolve().parents[4]
parser = argparse.ArgumentParser()
parser.add_argument('--baseline', type=Path)
parser.add_argument('--output', type=Path, default=root / 'build/d3d11-creation-tests')
args = parser.parse_args()
output = args.output.resolve()
output.mkdir(parents=True, exist_ok=True)


def body(text, signature):
    start = text.index(signature)
    opening = text.index('{', start)
    depth = 0
    for token in re.finditer(r'"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'|//[^\n]*|/\*[\s\S]*?\*/|[{}]', text[opening:]):
        if token.group() == '{':
            depth += 1
        elif token.group() == '}':
            depth -= 1
            if not depth:
                return text[start:opening + token.end()]
    raise RuntimeError(signature)


results = []
for label, source in [('candidate', root / 'OptiScaler/hooks/D3D11_Hooks.cpp')] + (
        [('baseline', args.baseline.resolve())] if args.baseline else []):
    case = output / label
    case.mkdir(exist_ok=True)
    text = source.read_text(encoding='utf-8-sig')
    begin = text.index('using PFN_CreatePixelShader =')
    end = text.index('static ULONG hkD3D11DeviceRelease(', begin)
    (case / 'production.inc').write_text(text[begin:end] + '\n' +
                                      body(text, 'void D3D11Hooks::Unhook()'), encoding='utf-8')
    exe = case / 'fixture.exe'
    batch = case / 'compile.cmd'
    old = '/DLEGACY_CREATION=1' if label == 'baseline' else ''
    batch.write_text(
        '@echo off\ncall "D:/VS2022BuildTools/Common7/Tools/VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64\n'
        'if errorlevel 1 exit /b %errorlevel%\n'
        f'cl /nologo /utf-8 /std:c++20 /EHsc /MD /W4 /WX /Od {old} '
        f'/I"{root}/OptiScaler" /I"{root}/OptiScaler/include" /I"{case}" "{Path(__file__).with_name("fixture.cpp")}" '
        f'/Fo:"{case}/fixture.obj" /Fe:"{exe}" /link /OPT:NOICF '
        f'"{root}/OptiScaler/library/detours/detours.lib" d3d11.lib d3dcompiler.lib\n'
        'exit /b %errorlevel%\n', encoding='utf-8')
    compiled = subprocess.run(['cmd.exe', '/d', '/c', str(batch)], capture_output=True)
    (case / 'compile.log').write_bytes(compiled.stdout + compiled.stderr)
    if compiled.returncode:
        raise RuntimeError(f'Compilation failed: {case / "compile.log"}')
    ran = subprocess.run([str(exe)], capture_output=True, timeout=30)
    (case / 'run.log').write_bytes(ran.stdout + ran.stderr)
    print(label, ran.returncode, ran.stdout.decode(errors='replace').strip())
    results.append(dict(Case=label, Source=str(source), SourceSHA256=hashlib.sha256(source.read_bytes()).hexdigest().upper(),
                        ExitCode=ran.returncode, Passed=ran.returncode == 0,
                        RealDetours=True, RealWarpObjects=True, RealGame=False, MiPolicyStubbed=True))
(output / 'results.json').write_text(json.dumps(results, indent=2), encoding='utf-8')
assert all(r['Passed'] for r in results), results
