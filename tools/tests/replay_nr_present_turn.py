"""Run and score mode 101 on the pinned Genshin-style archive, using D3D12 WARP only."""

import argparse
import csv
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

from check_nr_present_turn import FIXTURE


ROOT = Path(__file__).resolve().parents[2]
TEST = ROOT / 'OptiScaler/runtime/tests/NrPresentTurnWarp.cpp'
BUILD = ROOT / 'build/nr-present-turn-warp'
MOTION = ('OpticalFlow_Dx12.cpp', 'SceneCut_Dx12.cpp', 'TrustMask_Dx12.cpp')
SCORER = Path(__file__).with_name('check_nr_present_turn.py')
FRAME_BYTES = 640 * 360 * 8
FRAMES = 90
STAGE_BYTES = FRAME_BYTES * FRAMES


def digest(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def save(path, data):
    path.write_text(json.dumps(data, allow_nan=False, indent=2) + '\n', encoding='utf-8')


def verify_runtime_warmup(trace, final, fresh):
    with trace.open(newline='', encoding='utf-8') as stream:
        rows = list(csv.DictReader(stream))
    if len(rows) != FRAMES:
        raise RuntimeError('runtime warm-up receipt must cover every pinned frame')
    for frame, row in enumerate(rows):
        has_guides = '1' if frame >= 1 else '0'
        previous = str(frame - 1) if frame >= 2 else ''
        if (row['frame'], row['production_guides_ready'], row['mode101_recorded'], row['history_frame']) != (
                str(frame), has_guides, has_guides, previous):
            raise RuntimeError(f'unexpected warm-up history at frame {frame}')
    prefix = []
    with final.open('rb') as actual, fresh.open('rb') as baseline:
        for frame, phase in enumerate(('flow-warmup', 'mode101-seed', 'mode101-reproject')):
            pixels = actual.read(FRAME_BYTES)
            matches_fresh = pixels == baseline.read(FRAME_BYTES)
            if (rows[frame]['output_equals_fresh'] != str(int(matches_fresh)) or
                    (frame < 2 and not matches_fresh)):
                raise RuntimeError(f'warm-up frame {frame} did not preserve fresh output')
            prefix.append(dict(frame=frame, phase=phase, history_frame=frame - 1 if frame >= 2 else None,
                               output_equals_fresh=matches_fresh, output_sha256=hashlib.sha256(pixels).hexdigest()))
    return dict(trace=trace.name, trace_sha256=digest(trace), first_frames=prefix)


def build(directory, source, devcmd):
    executable = directory / 'NrPresentTurnWarp.exe'
    modules = ' '.join(f'"{source / "motion" / module}"' for module in MOTION)
    command = (f'call "{devcmd}" -no_logo -arch=x64 -host_arch=x64 >nul && '
               f'cl /nologo /std:c++20 /EHsc /O2 /utf-8 /DNOMINMAX /I"{source}" '
               f'/Fe:NrPresentTurnWarp.exe "{TEST}" {modules} d3d12.lib dxgi.lib')
    with (directory / 'compile.log').open('wb') as log:
        subprocess.run('cmd.exe /d /s /c "' + command + '"', cwd=directory, stdout=log, stderr=subprocess.STDOUT,
                       check=True, timeout=120)
    return executable


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('capture', 'scene', 'labelled', 'shader'):
        parser.add_argument(f'--{name}', required=True, type=Path)
    parser.add_argument('--expect-shader-sha256', required=True)
    scoring_mode = parser.add_mutually_exclusive_group()
    scoring_mode.add_argument('--grass-light-baseline', type=Path, metavar='CASE',
                              help='use the historical relative grass patch gate')
    scoring_mode.add_argument('--present-bucket-baseline', type=Path, metavar='CASE',
                              help='use the present bucket gate with fixed turn, stop, Look and actor contour limits')
    parser.add_argument('--source', type=Path, default=ROOT / 'OptiScaler', help='OptiScaler source tree (may be frozen)')
    parser.add_argument('--devcmd', type=Path, default=Path('D:/VS2022BuildTools/Common7/Tools/VsDevCmd.bat'))
    parser.add_argument('--mode', choices=('production', 'production-dump', 'ideal'), default='production')
    parser.add_argument('--history-start', choices=('fixed', 'runtime-warmup'), default='fixed',
                        help='runtime-warmup is a separate production-guide diagnostic; fixed remains the gate baseline')
    args = parser.parse_args()
    ideal = args.mode == 'ideal'
    runtime_warmup = args.history_start == 'runtime-warmup'
    if ideal and runtime_warmup:
        parser.error('runtime-warmup requires production guides; the ideal control uses fixed history start')

    capture, scene, labelled, shader, source = (getattr(args, name).resolve()
                                                for name in ('capture', 'scene', 'labelled', 'shader', 'source'))
    expected = args.expect_shader_sha256.lower()
    if digest(shader) != expected:
        parser.error('mode 101 shader SHA256 mismatch')
    inputs = {path: digest(capture / path) for path in FIXTURE}
    if inputs != FIXTURE or digest(scene / 'grass-input.bin') != FIXTURE['grass-input.bin']:
        parser.error('pinned capture or scene hash mismatch')

    BUILD.mkdir(parents=True, exist_ok=True)
    prefix = args.mode + ('-runtime-warmup' if runtime_warmup else '')
    directory = Path(tempfile.mkdtemp(prefix=prefix + '-', dir=BUILD))
    print(f'Replay artifacts: {directory}', flush=True)
    for path in FIXTURE:
        os.link(capture / path, directory / path)
    scoring_scene = directory / 'scene'
    scoring_scene.mkdir()
    os.link(scene / 'scene.json', scoring_scene / 'scene.json')
    os.link(directory / 'grass-input.bin', scoring_scene / 'grass-input.bin')

    smooth = source / 'motion/OpticalFlow_Smooth_Dxil.h'
    sources = [source / 'motion' / module for module in MOTION]
    sources += [path.with_suffix('.h') for path in sources]
    sources += [source / path for path in ('native/F5LowShaderBytecode.h', 'motion/DepthShaderCapabilities.h',
                                           'shaders/dlssnr/DlssNr_DetailReuseConstants.h',
                                           'shaders/dlssnr/DlssNr_ZzzFinishedResidual.h')]
    sources.append(smooth)
    source_hashes = {str(path): digest(path) for path in [*sources, TEST, Path(__file__).resolve()]}
    scoring_inputs = [scene / 'scene.json', labelled / 'grass-input.bin', labelled / 'surface-ids.u32',
                      SCORER, SCORER.with_name('measure_nr_turn.py')]
    baseline = args.grass_light_baseline or args.present_bucket_baseline
    if baseline:
        scoring_inputs.extend(SCORER.with_name(name) for name in ('nr_grass_light.py', 'nr_actor_contour.py'))
    scoring_hashes = {str(path): digest(path) for path in scoring_inputs}
    smooth_blob = bytes(int(value, 16) for value in re.findall(r'0x([a-fA-F0-9]{2})', smooth.read_text(encoding='utf-8')))
    manifest = dict(source_tree=str(source), source_hashes=source_hashes,
                    shader=str(shader), shader_sha256=expected, smooth_sha256=hashlib.sha256(smooth_blob).hexdigest(),
                    capture=str(capture), inputs=inputs, scoring_hashes=scoring_hashes, frames=FRAMES, size=[640, 360],
                    stage='original RGBA16F (SDR)',
                    guide_mode=args.mode, ideal_motion_loaded_by_runner=ideal,
                    history_start=args.history_start,
                    history_start_semantics=('first frame only warms optical flow; seed on second, reproject from third'
                                             if runtime_warmup else 'seed on first frame, reproject from second'),
                    guide_semantics=('ideal full motion + approximated half-flow support' if ideal else
                                     'production motion + production half-flow support + production distrust'),
                    producer=None if ideal else 'OpticalFlowDx12::InitForFinishedPicture + TrustMaskDx12::Dispatch/BuildGuides',
                    half_flow=dict(srv='t6', format='R16G16B16A16_FLOAT', size=[320, 180], xy_units='full-size pixels',
                                   source=('2x2 XY mean at the half-grid center, then quantized to FP16; '
                                           'models a locally affine single surface, not multi-surface boundaries'
                                           if ideal else 'same OpticalFlowDx12::Flow() resource supplied to TrustMaskDx12'),
                                   first_frame='history disabled'),
                    depth=None, guide_full_per_flow=2, reconstruction=dict(fps=30, strength=.85, spatial=.45,
                                                                            response=.75, history_ms=100, clip_gamma=.12))
    if runtime_warmup:
        shader_header = (source / 'native/F5LowShaderBytecode.h').read_text(encoding='utf-8')
        match_array = re.search(r'OpticalFlow_Match\[\]\s*=\s*\{([^}]+)\}', shader_header)
        if not match_array:
            raise RuntimeError('embedded optical-flow Match bytecode missing')
        match_blob = bytes(int(value, 16) for value in re.findall(r'0x([a-fA-F0-9]{2})', match_array[1]))
        manifest['match_sha256'] = hashlib.sha256(match_blob).hexdigest()
    save(directory / 'manifest.json', manifest)
    executable = build(directory, source, args.devcmd.resolve())
    manifest['executable_sha256'] = digest(executable)
    command = [executable, shader, capture, directory, args.mode]
    if runtime_warmup:
        command.append(args.history_start)
    with (directory / 'warp.log').open('wb') as log:
        run = subprocess.run(command, cwd=directory, stdout=log, stderr=subprocess.STDOUT, timeout=300)
    manifest['warp_exit_code'] = run.returncode
    save(directory / 'manifest.json', manifest)
    run.check_returncode()
    if digest(shader) != expected or any(digest(Path(path)) != value for path, value in source_hashes.items()):
        raise RuntimeError('shader or compiled source changed during replay')

    final = directory / 'stage-final.rgba16f'
    if final.stat().st_size != STAGE_BYTES:
        raise RuntimeError('truncated 90-frame replay')
    if runtime_warmup:
        manifest['runtime_warmup'] = verify_runtime_warmup(directory / 'history-start.csv', final,
                                                           directory / 'stage-fresh.rgba16f')
    os.link(final, directory / 'grass-output.rgba16f')
    manifest['output_sha256'] = digest(final)
    if args.mode in ('production-dump', 'ideal'):
        guide_bytes = {'guide-motion.rgba16f': STAGE_BYTES, 'guide-flow-half.rgba16f': STAGE_BYTES // 4,
                       'guide-distrust.r8': STAGE_BYTES // 32}
        if any((directory / path).stat().st_size != length for path, length in guide_bytes.items()):
            raise RuntimeError('truncated guide dump')
        manifest['guide_sha256'] = {path: digest(directory / path) for path in guide_bytes}
    scoring_command = [sys.executable, SCORER, scoring_scene, labelled, directory]
    if baseline:
        name = 'present_bucket_baseline' if args.present_bucket_baseline else 'grass_light_baseline'
        manifest[name] = str(baseline.resolve())
        scoring_command.extend(['--' + name.replace('_', '-'), manifest[name]])
    with (directory / 'gate.json').open('wb') as log:
        score = subprocess.run(scoring_command, stdout=log, timeout=300)
    if any(digest(Path(path)) != value for path, value in scoring_hashes.items()):
        raise RuntimeError('scoring files changed during replay')
    manifest['gate_exit_code'] = score.returncode
    save(directory / 'manifest.json', manifest)
    print((directory / 'gate.json').read_text(encoding='utf-8'), end='')
    return score.returncode


if __name__ == '__main__':
    raise SystemExit(main())
