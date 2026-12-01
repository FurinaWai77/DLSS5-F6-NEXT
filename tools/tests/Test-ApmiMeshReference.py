"""Build the pinned upstream WARP runner and check every output word of MeshSkinner."""

import hashlib
import json
from pathlib import Path
import runpy
import struct
import subprocess
from tempfile import TemporaryDirectory


ROOT = Path(__file__).resolve().parents[2]
RUNNER_SHA = 'bcbe0508c7b59a9f7488b1cbe401564ccafcb4fcc8fad6e812cc74dcc1d972bd'
SHADER_SHA = '58a51098d21018e9f0c0fe6dedfa41ac7d8ba642711ad4925149817ec4f79f7a'


def inputs(count):
    rest, blend, expected = bytearray(), bytearray(), bytearray()
    bones = [(1, 2, 3, 5), (3, 4, 1, 7)]
    matrices = b''.join(struct.pack('<16f', scale_x, 0, 0, 0, 0, scale_y, 0, 0, 0, 0, scale_z, 0,
                                    translate, 2, 4, 1) for scale_x, scale_y, scale_z, translate in bones)
    for index in range(count):
        vertex = [index + 1, 2, 3, 4, 5, -6, 7, -8, 9, (-1) ** index]
        weights, indices = [0.25, 0.75, 0, 0], [0, 1, 99, 99]
        if index % 3 == 1:
            indices[1] = 100
        elif index % 3 == 2:
            weights = [0, 0, 0, 0]
        rest.extend(struct.pack('<10f', *vertex))
        blend.extend(struct.pack('<4f4I', *weights, *indices))
        out = [0.] * 9 + [vertex[9]]
        for weight, bone in zip(weights, indices):
            if weight and bone < len(bones):
                scales = bones[bone][:3]
                translation = [bones[bone][3], 2, 4]
                for channel in range(9):
                    value = vertex[channel] * scales[channel % 3]
                    out[channel] += weight * (value + (translation[channel] if channel < 3 else 0))
        expected.extend(struct.pack('<10f', *out))
    return rest, blend, matrices, expected


def main():
    source = runpy.run_path(str(ROOT / 'tools/runtime/New-F6OverlayMiCore.py'))
    build = ROOT / 'build/apmi-mesh-reference'
    build.mkdir(parents=True, exist_ok=True)
    commit = source['APMI_COMMIT']
    base = f"https://raw.githubusercontent.com/{source['APMI_REPOSITORY']}/{commit}/"
    for path, digest in [('tests/skin_gpu.cpp', RUNNER_SHA), ('Core/APMI/Shaders/MeshSkinner.hlsl', SHADER_SHA)]:
        (build / Path(path).name).write_bytes(source['download'](base + path, digest))
    command = (r'call D:\VS2022BuildTools\VC\Auxiliary\Build\vcvars64.bat >nul && '
               r'cl /nologo /std:c++17 /EHsc /W4 /WX /O2 /MT /utf-8 skin_gpu.cpp /Fe:skin_gpu.exe /link d3d11.lib d3dcompiler.lib')
    subprocess.run(['cmd.exe', '/d', '/c', command], cwd=build, check=True, timeout=90)
    cases = []
    with TemporaryDirectory(prefix='F6-apmi-reference-') as scratch:
        work = Path(scratch)
        for count in (1, 64, 65):
            rest, blend, matrices, expected = inputs(count)
            for name, data in [('rest', rest), ('blend', blend), ('bones', matrices)]:
                (work / name).write_bytes(data)
            output = work / f'posed-{count}'
            subprocess.run([build / 'skin_gpu.exe', build / 'MeshSkinner.hlsl', 'rest', 'blend', 'bones', output],
                           cwd=work, check=True, timeout=30)
            actual = output.read_bytes()
            if len(actual) != len(expected):
                raise ValueError(f'{count} vertices: GPU returned {len(actual)} bytes; expected {len(expected)}')
            for channel, (observed, reference) in enumerate(zip(struct.iter_unpack('<f', actual), struct.iter_unpack('<f', expected))):
                if observed != reference:
                    raise ValueError(f'Vertex {channel // 10}, channel {channel % 10}: {observed} != {reference}')
            cases.append({'vertices': count, 'floatComparisons': 10 * count, 'outputSha256': hashlib.sha256(actual).hexdigest()})
    print('PASS upstream APMI MeshSkinner on WARP:', sum(case['floatComparisons'] for case in cases), 'float comparisons')
    (build / 'result.json').write_text(json.dumps(dict(commit=commit, runnerSha256=RUNNER_SHA, shaderSha256=SHADER_SHA,
        driver='WARP', f6Runtime=False, xxmiRuntime=False, cases=cases), indent=2) + '\n', encoding='utf-8')


if __name__ == '__main__':
    main()
