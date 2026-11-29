"""Verify or replace only the SM5 optical-flow Match payload in the native shader table."""

import argparse
import hashlib
from pathlib import Path
import re
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[2]
MOTION = ROOT / 'OptiScaler/motion'
TABLE = ROOT / 'OptiScaler/native/F5LowShaderBytecode.h'


def literals(name):
    return re.findall(r'R"HLSL\((.*?)\)HLSL"', (MOTION / name).read_text(encoding='utf-8'), re.S)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--fxc', type=Path, default=ROOT / 'OptiScaler/shaders/shader_tools/fxc.exe')
    parser.add_argument('--write', action='store_true', help='replace the embedded payload (default: check only)')
    args = parser.parse_args()
    head, *body = literals('OpticalFlow_Hlsl.h')
    luma, = literals('Luma_Hlsl.h')
    with tempfile.TemporaryDirectory() as temporary:
        source = Path(temporary) / 'flow.hlsl'
        shader = source.with_suffix('.cso')
        source.write_text(head + luma + ''.join(body), encoding='utf-8', newline='\n')
        subprocess.run([args.fxc.resolve(), '/nologo', '/T', 'cs_5_0', '/E', 'Match', '/O3', '/Fo', shader, source],
                       check=True, timeout=30)
        compiled = shader.read_bytes()
    table = TABLE.read_bytes()
    block, = re.finditer(rb'inline constexpr unsigned char OpticalFlow_Match\[\] = \{(\r?\n)([^}]+)\};', table)
    original = bytes(int(value, 16) for value in re.findall(rb'0x([\da-fA-F]{2})', block[2]))
    print(f'Match: {len(compiled)} bytes, SHA256 {hashlib.sha256(compiled).hexdigest()}')
    if compiled == original:
        return 0
    if not args.write:
        parser.exit(1, 'Embedded Match differs from the current HLSL.\n')
    rows = ['    ' + ', '.join(f'0x{value:02x}' for value in compiled[start:start+20]) + ','
            for start in range(0, len(compiled), 20)]
    TABLE.write_bytes(table[:block.start(2)] + block[1].join(row.encode('ascii') for row in rows) + block[1] +
                      table[block.end(2):])
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
