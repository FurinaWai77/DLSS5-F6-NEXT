"""Generate chronological forward t6 flow using one WARP host and cold adjacent pairs."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import time

from replay_nr_present_turn import ROOT, digest, save


SOURCE = ROOT / 'OptiScaler'
HOST = SOURCE / 'runtime/tests/NrPresentTurnWarp.cpp'
HEADER = Path('native/F5LowShaderBytecode.h')
FLOW = tuple(f'motion/{name}' for name in ('OpticalFlow_Dx12.cpp', 'OpticalFlow_Dx12.h', 'OpticalFlow_Smooth_Dxil.h',
                                          'SceneCut_Dx12.cpp', 'SceneCut_Dx12.h'))
AUXILIARY = tuple(f'motion/{name}' for name in ('TrustMask_Dx12.cpp', 'TrustMask_Dx12.h', 'DepthShaderCapabilities.h',
                                               'TrustMaskSceneValidity_Hlsl.h'))
WIDTH, HEIGHT, FRAMES = 640, 360, 90


def archived_inputs(baseline, archived_header):
    manifest = json.loads((baseline / 'manifest.json').read_text(encoding='utf-8'))
    original = baseline / 'stage-original.rgba16f'
    backward = baseline / 'guide-flow-half.rgba16f'
    shader = Path(manifest['shader'])
    for artifact, expected in ((original, manifest['inputs'][original.name]),
                               (backward, manifest['guide_sha256'][backward.name]),
                               (shader, manifest['shader_sha256'])):
        if digest(artifact) != expected:
            raise ValueError(f'archive identity changed: {artifact}')
    if manifest['guide_mode'] != 'production-dump' or manifest['frames'] != FRAMES or manifest['size'] != [WIDTH, HEIGHT]:
        raise ValueError('expected the 640x360, 90-frame production-dump manifest')
    producer_hashes = {}
    for name in FLOW:
        path = SOURCE / name
        actual = digest(path)
        if actual != manifest['source_hashes'][str(path)]:
            raise ValueError(f'production flow identity changed: {path}')
        producer_hashes[name] = actual
    native_bytes = (archived_header or SOURCE / HEADER).read_bytes()
    native_expected = manifest['source_hashes'][str(SOURCE / HEADER)]
    if not archived_header and hashlib.sha256(native_bytes).hexdigest() != native_expected:
        native_bytes = subprocess.check_output(['git', 'show', f'HEAD:OptiScaler/{HEADER.as_posix()}'], cwd=ROOT, timeout=15)
    native_hash = hashlib.sha256(native_bytes).hexdigest()
    if native_hash != native_expected:
        raise ValueError('archived native bytecode missing; pass the exact baseline header with --archived-header')
    producer_hashes[HEADER.as_posix()] = native_hash
    return original, backward, shader, native_bytes, producer_hashes


def preflight():
    probe = ('Get-CimInstance Win32_OperatingSystem | ForEach-Object {[long]$_.FreePhysicalMemory*1024}; '
             'Get-CimInstance Win32_Processor | Select-Object -First 1 -ExpandProperty LoadPercentage; '
             '@(Get-Process NrPresentTurnWarp,NrPresentReverseWarp -ErrorAction SilentlyContinue).Count')
    memory, cpu_load, other_hosts = map(int, subprocess.check_output(['pwsh', '-NoProfile', '-Command', probe], timeout=15).splitlines())
    return memory, cpu_load, other_hosts


def compose_host(width=WIDTH, height=HEIGHT, frames=FRAMES):
    host_text = HOST.read_text(encoding='utf-8')
    if 'Fixture(const std::vector<uint8_t>& dxil, bool ideal, bool runtimeWarmup)' not in host_text:
        raise ValueError('unrecognized production replay host interface')
    dimensions = 'constexpr UINT Width = 640, Height = 360, Pixels = Width * Height, Frames = 90;'
    if host_text.count(dimensions) != 1:
        raise ValueError('unrecognized production replay host dimensions')
    host_text = host_text.replace(dimensions, f'constexpr UINT Width = {width}, Height = {height}, Pixels = Width * Height, Frames = {frames};')
    method, entry = Path(__file__).with_name('NrPresentReverseWarp.inl').read_text(encoding='utf-8').split('\n@@MAIN@@\n')
    host_entry = host_text.index('int wmain(')
    host_frame = host_text.index('    FrameReceipt Frame(')
    return host_text[:host_frame] + method + '\n' + host_text[host_frame:host_entry] + entry


def run(args):
    baseline = args.baseline.resolve()
    original, backward, shader, native, producer_hashes = archived_inputs(baseline, args.archived_header)
    width, height = args.width, args.height
    frames = args.frames if args.frames is not None else (48 if args.raw else FRAMES)
    if not (2 <= frames <= 1024 and 16 <= width <= 4096 and 16 <= height <= 4096 and width % 2 == height % 2 == 0):
        raise ValueError('need exact 2x pitch (even dimensions 16..4096) and 2..1024 frames')
    raw_bytes = width * height * frames * 8
    if args.raw and not args.compile_only:
        original = args.raw.resolve(strict=True)
        if original.stat().st_size != raw_bytes:
            raise ValueError(f'{original} must contain exactly {raw_bytes} bytes of packed little-endian RGBA16F')
        if digest(original) != args.expect_raw_sha256.lower():
            raise ValueError(f'raw input identity changed: {original}')
    raw_sha = None if args.compile_only else digest(original)
    if args.check_inputs:
        print(json.dumps(dict(raw=str(original), backward=str(backward), shader=str(shader), producer_hashes=producer_hashes), indent=2))
        return
    output = args.output.resolve()
    output.mkdir(parents=True)
    isolated = output / 'isolated'
    for name in FLOW + AUXILIARY:
        target = isolated / name
        target.parent.mkdir(exist_ok=True, parents=True)
        shutil.copyfile(SOURCE / name, target)
    (isolated / HEADER).parent.mkdir()
    (isolated / HEADER).write_bytes(native)
    if any(digest(isolated / name) != expected for name, expected in producer_hashes.items()):
        raise ValueError('flow sources changed during preflight')
    source = output / 'reverse.cpp'
    source.write_text(compose_host(width, height, frames), encoding='utf-8')
    modules = ' '.join(f'"{isolated / name}"' for name in (*FLOW, *AUXILIARY) if name.endswith('.cpp'))
    command = (f'call "{args.devcmd.resolve()}" -no_logo -arch=x64 -host_arch=x64 >nul && '
               f'cl /nologo /std:c++20 /EHsc /O2 /utf-8 /DNOMINMAX /I"{isolated}" /I"{SOURCE}" '
               f'/Fe:NrPresentReverseWarp.exe "{source}" {modules} d3d12.lib dxgi.lib')
    with (output / 'compile.log').open('xb') as log:
        subprocess.run('cmd.exe /d /s /c "' + command + '"', cwd=output, stdout=log, stderr=subprocess.STDOUT,
                       timeout=120, check=True)
    executable = output / 'NrPresentReverseWarp.exe'
    if args.compile_only:
        print(json.dumps(dict(executable=str(executable), executable_sha256=digest(executable), size=[width, height],
                              frames=frames, producer_hashes=producer_hashes), indent=2))
        return
    raw_link = output / original.name
    os.link(original, raw_link)
    memory, cpu_load, other_hosts = preflight()
    disk = shutil.disk_usage(output).free
    flow_bytes = raw_bytes // 4
    mask_bytes = flow_bytes // 8
    if memory < 2.5 * 1024**3 or disk <= max(1024**3, 2 * flow_bytes + mask_bytes) or cpu_load >= 85 or other_hosts:
        raise ValueError(f'resource preflight failed: memory={memory} disk={disk} cpu={cpu_load} other_hosts={other_hosts}')
    guide = output / 'forward-half-chronological.rgba16f'
    backward_guide = output / 'guide-flow-half.rgba16f'
    distrust = output / 'guide-distrust.r8'
    receipt = dict(original=str(original), original_sha256=raw_sha, reference_backward_half=str(backward),
                   reference_backward_half_sha256=digest(backward), producer_hashes=producer_hashes, host_sha256=digest(executable),
                   host_source_sha256=digest(source), mode101_unused_bootstrap_sha256=digest(shader),
                   order='Reset, seed j+1, Match j for each pair; no j+2 or future state',
                   placement=f'forward frame j contains displacement j -> j+1, in picture pixels; frame {frames-1} unavailable',
                   guide_format='R16G16B16A16_FLOAT little endian', frames=frames, size=[width, height],
                   half_size=[width // 2, height // 2], raw_format='RGBA16F little endian, packed', encoding=args.encoding,
                   available_physical_bytes=memory, free_output_bytes=disk, cpu_load_pct=cpu_load)
    save(output / 'receipt.json', receipt)
    started = time.perf_counter()
    command = [executable, shader, raw_link, guide]
    if args.raw:
        command.extend((backward_guide, distrust, args.encoding))
    with (output / 'warp.log').open('xb') as log:
        subprocess.run(command, cwd=output, stdout=log, stderr=subprocess.STDOUT,
                       timeout=240, check=True)
    expected = [f'source={frame} destination={frame + 1} valid={int(frame < frames - 1)} cold_pair={int(frame < frames - 1)}'
                for frame in reversed(range(frames))]
    if args.raw:
        expected = [f'backward_source={frame} valid={int(frame != 0)}' for frame in range(frames)] + expected
    if guide.stat().st_size != flow_bytes or (output / 'warp.log').read_text().splitlines()[1:-1] != expected:
        raise ValueError('reverse readback is truncated or has unexpected frame alignment')
    if digest(original) != raw_sha:
        raise ValueError('raw input changed during replay')
    outputs = {guide.name: dict(sha256=digest(guide), bytes=flow_bytes, invalid_frame=frames-1)}
    if args.raw:
        for path, size in ((backward_guide, flow_bytes), (distrust, mask_bytes)):
            if path.stat().st_size != size:
                raise ValueError(f'truncated chronological production output: {path}')
            outputs[path.name] = dict(sha256=digest(path), bytes=size, initial_frame='unavailable')
        receipt.update(backward_half=str(backward_guide), backward_half_sha256=outputs[backward_guide.name]['sha256'],
                       distrust_sha256=outputs[distrust.name]['sha256'])
    else:
        receipt.update(backward_half=str(backward), backward_half_sha256=digest(backward))
    receipt.update(sha256=outputs[guide.name]['sha256'], output_bytes=flow_bytes,
                   warp_wall_s=time.perf_counter() - started, outputs=outputs)
    save(output / 'receipt.json', receipt)
    print(json.dumps(receipt, indent=2))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--baseline', required=True, type=Path, help='immutable production-dump archive')
    parser.add_argument('--output', type=Path, help='new output directory on the same volume')
    parser.add_argument('--raw', type=Path, help='packed RGBA16F input, chronological order; enables both directions and distrust')
    parser.add_argument('--expect-raw-sha256', help='required identity for a custom raw replay')
    parser.add_argument('--frames', type=int, help='custom input frame count; defaults to 48 when using --raw')
    parser.add_argument('--width', type=int, default=WIDTH)
    parser.add_argument('--height', type=int, default=HEIGHT)
    parser.add_argument('--encoding', choices=('srgb', 'scrgb', 'pq'), default='srgb')
    parser.add_argument('--compile-only', action='store_true', help='prepare host without opening new raw or starting WARP')
    parser.add_argument('--archived-header', type=Path, help='exact baseline F5LowShaderBytecode.h, if absent in checkout and HEAD')
    parser.add_argument('--devcmd', type=Path, default=Path('D:/VS2022BuildTools/Common7/Tools/VsDevCmd.bat'))
    parser.add_argument('--check-inputs', action='store_true', help='validate all input hashes without compiling or running WARP')
    args = parser.parse_args()
    if not args.output and not args.check_inputs:
        parser.error('--output is required unless --check-inputs is used')
    if args.raw and not args.compile_only and (not args.expect_raw_sha256 or len(args.expect_raw_sha256) != 64):
        parser.error('--raw needs --expect-raw-sha256')
    if not (args.raw or args.compile_only) and (args.frames, args.width, args.height, args.encoding) != (None, WIDTH, HEIGHT, 'srgb'):
        parser.error('custom frame count, dimensions and encoding need --raw or --compile-only')
    try:
        run(args)
    except (OSError, ValueError, KeyError, subprocess.SubprocessError) as error:
        parser.exit(1, f'{parser.prog}: {error}\n')


if __name__ == '__main__':
    main()
