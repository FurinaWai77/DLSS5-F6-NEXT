"""Run the pinned B0 DXIL scene shaders on D3D12 WARP only."""

import argparse
import csv
import hashlib
import json
import os
from pathlib import Path
import runpy
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
IMPORTER = ROOT / 'OptiScaler/shaders/dlssnr/precompile/import_genshin_b0_scene.py'
SHADERS = {
    'dlssnr_reconstruction': '0e2afe2bc109ebec0bf4e6125dc6dd9de4dfbd00a79387b3637f5d50ccf7ecbe',
    'dlssnr_scene_history': 'c4c92e928a6b4829f585a41b5e8c26c2ec4b12b5e42f613b28c9c3e940531e9e',
    'dlssnr_scene_history_in_place': '0c3919024fdd083d551ed938502e5acb90b15b17b1765d1f26cdfef2d94f00b5',
}
COMPACT_RETARGET = 'textureMix * correction.y * clamp(correction.z - pixelEdit, -0.35, 0.35)'
VISIBILITY_VETO = 'if (visibility != 0u)'
COMPACT_WEIGHT = 'const float weight = factors.x * factors.y;'


def digest(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def pin_capture(capture, out):
    from check_nr_present_turn import FIXTURE

    stages = {**FIXTURE, 'stage-context.csv': '88eab4fa5f1b15be3df5b8dd8e38fe19c7ee371036c781da58fa8672ca9da8d0'}
    for name, expected in stages.items():
        source = capture / name
        if digest(source) != expected:
            raise ValueError(f'unexpected archived input: {source}')
        os.link(source, out / name)
    with (out / 'stage-context.csv').open(newline='') as stream:
        context = list(csv.DictReader(stream))
    with (out / 'stage-frames.csv').open() as stream:
        frames = list(csv.reader(stream))
    fixed = {'model_calls': '1', 'model_completed': '1', 'model_planned': '1', 'reused': '0', 'reset': '0',
             'scene_domain': '1', 'reconstruction': '1', 'original_is_game_colour': '0', 'history_recorded': '1',
             'input_encoding': '0'}
    if len(context) != len(frames) or len(frames) != 90:
        raise ValueError('expected 90 paired frames')
    for index, (frame, stage) in enumerate(zip(frames, context)):
        if frame != [stage['frame'], stage['ordinal'], stage['recording']] or int(stage['frame']) != index or any(
                stage[key] != value for key, value in fixed.items()):
            raise ValueError(f'wrong source stage or colour contract at frame {index}')


def substitute_once(source, original, replacement):
    if source.count(original) != 1:
        raise ValueError(f'expected one archived shader expression: {original}')
    return source.replace(original, replacement)


def score(args, case):
    with (case / 'gate.json').open('w') as log:
        gate = subprocess.run([sys.executable, Path(__file__).with_name('check_nr_present_turn.py'),
                               args.scene, args.labels, case], stdout=log, timeout=180)
    if gate.returncode not in (0, 1) or (case / 'gate.json').stat().st_size == 0:
        gate.check_returncode()
    report = json.loads((case / 'gate.json').read_text())
    if report['offline_pixel_gate'] != (gate.returncode == 0):
        raise ValueError('scorer exit code disagrees with its report')
    return dict(gate_exit_code=gate.returncode, checks=report['checks'])


def replay(command, case):
    picture = case / 'grass-output.rgba16f'
    with (case / 'grass-warp.log').open('w') as log:
        subprocess.run([*command, case, picture], stdout=log, stderr=subprocess.STDOUT, check=True, timeout=300)
    os.link(picture, case / 'stage-final.rgba16f')
    return digest(picture)


def audit_stages(args, out, command, baseline):
    frozen = args.audit_frozen_scene.resolve()
    source = frozen.read_text(encoding='utf-8-sig')

    def compile_scene(shader, bytecode):
        subprocess.run([args.dxc, '-T', 'cs_6_0', '-E', 'CSMain', '-O3', '-Qstrip_debug', '-Qstrip_reflect',
                        '-I', frozen.parent, shader, '-Fo', bytecode], check=True, timeout=30)
        return digest(bytecode)

    rebuilt = compile_scene(frozen, out / 'rebuilt-archived.cso')
    if rebuilt != SHADERS['dlssnr_scene_history']:
        raise ValueError(f'frozen source does not match archived scene bytecode: {rebuilt}')

    base_only = substitute_once(source, COMPACT_RETARGET, '0.0')
    nearest_base = substitute_once(base_only, COMPACT_WEIGHT,
                                   'const float weight = all(offset == int2(phase >= 0.5)) ? 1.0 : 0.0;')
    variants = {
        'compact-base-only': base_only,
        'compact-nearest-base': nearest_base,
        'visibility-veto-off-diagnostic': substitute_once(source, VISIBILITY_VETO, 'if (key.w < 0.0)'),
        'base-only-veto-off-diagnostic': substitute_once(base_only, VISIBILITY_VETO, 'if (key.w < 0.0)'),
    }
    inputs = ('grass-input.bin', 'stage-original.rgba16f', 'stage-fresh.rgba16f', 'stage-frames.csv')
    cases = {}
    for name, shader in {'fresh-no-reconstruction': None, **variants}.items():
        case = out / name
        case.mkdir()
        for name_in in inputs:
            os.link(out / name_in, case / name_in)
        if shader is None:
            picture = case / 'grass-output.rgba16f'
            os.link(case / 'stage-fresh.rgba16f', picture)
            os.link(picture, case / 'stage-final.rgba16f')
            cases[name] = {'picture_sha256': digest(picture)}
        else:
            variant_source = case / 'probe.hlsl'
            variant_source.write_text(shader, encoding='utf-8')
            bytecode = case / 'probe.cso'
            shader_hash = compile_scene(variant_source, bytecode)
            cases[name] = {'shader_sha256': shader_hash,
                           'picture_sha256': replay([*command[:2], bytecode, command[3]], case)}
        cases[name].update(score(args, case))
    report = {'archived_scene_sha256': rebuilt, 'archived_reconstruction_sha256': SHADERS['dlssnr_reconstruction'],
              'frozen_source_sha256': digest(frozen), 'archived_score': baseline, 'probe_scores': cases}
    (out / 'stage-audit.json').write_text(json.dumps(report, indent=2) + '\n', encoding='utf-8')


def run():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    parser.add_argument('--devcmd', default='D:/VS2022BuildTools/Common7/Tools/VsDevCmd.bat')
    parser.add_argument('--audit-frozen-scene', type=Path, help='score test-only interventions on archived B0 scene source')
    parser.add_argument('--dxc', type=Path, help='absolute path to dxc.exe for --audit-frozen-scene; defaults to F6_DXC_HOME or the Lib toolchain')
    for name in ('capture', 'scene', 'labels'):
        parser.add_argument(f'--{name}', type=Path)
    args = parser.parse_args()
    paths = (args.capture, args.scene, args.labels)
    if any(paths) and not all(paths):
        parser.error('--capture, --scene and --labels must be supplied together')
    if args.audit_frozen_scene and not args.capture:
        parser.error('--audit-frozen-scene requires paired capture, scene and labels')
    if args.audit_frozen_scene:
        resolve_dxc = runpy.run_path(str(ROOT / 'tools/shaders/dxc_toolchain.py'))['resolve_dxc']
        args.dxc = resolve_dxc(args.dxc)
    out = args.output.resolve()
    out.mkdir(parents=True, exist_ok=False)
    minimum_free_mib = 900 if args.audit_frozen_scene else 500 if args.capture else 50
    if shutil.disk_usage(out).free < minimum_free_mib * 1024**2:
        raise ValueError('insufficient free space for WARP replay')
    if args.capture:
        pin_capture(args.capture.resolve(), out)
    blobs = []
    importer = runpy.run_path(str(IMPORTER))
    source_header = importer['HEADER'].read_text(encoding='utf-8')
    for name, expected in SHADERS.items():
        payload = importer['payload'](source_header, 'b0_' + name, expected)
        blob = out / f'{name}.cso'
        blob.write_bytes(payload)
        blobs.append(blob)
    source = ROOT / 'OptiScaler/runtime/tests/NrB0SourceWarp.cpp'
    compiler = (f'call "{args.devcmd}" -no_logo -arch=x64 -host_arch=x64 >nul && '
                f'cl /nologo /std:c++20 /EHsc /O2 /utf-8 /I"{ROOT / "OptiScaler"}" '
                f'/I"{ROOT / "external/nvngx_dlss_sdk"}" /Fe:fixture.exe "{source}" d3d12.lib dxgi.lib')
    environment = {**os.environ, 'TEMP': str(out), 'TMP': str(out)}
    with (out / 'compile.log').open('w') as log:
        subprocess.run('cmd.exe /d /s /c "' + compiler + '"', cwd=out, env=environment,
                       stdout=log, stderr=subprocess.STDOUT, check=True, timeout=90)
    command = [out / 'fixture.exe', *blobs]
    with (out / 'warp.log').open('w') as log:
        subprocess.run(command, stdout=log, stderr=subprocess.STDOUT, check=True, timeout=180)
    if args.capture:
        baseline = {'picture_sha256': replay(command, out), **score(args, out)}
        if args.audit_frozen_scene:
            audit_stages(args, out, command, baseline)
        print(json.dumps(baseline, indent=2))
        return baseline['gate_exit_code']
    print(f'WARP controls passed; see {out / "warp.log"}')
    return 0


if __name__ == '__main__':
    try:
        raise SystemExit(run())
    except Exception as error:
        print(f'WARP replay execution error: {error}', file=sys.stderr)
        raise SystemExit(3) from error
