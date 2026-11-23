"""Run NR off/on on identical D3D inputs, without touching an installed runtime."""

import argparse
import configparser
import hashlib
import json
import os
from pathlib import Path
import subprocess


LIBRARIES = ('OptiScaler.dll', 'nvngx_dlss.dll', 'nvngx_dlssnr.dll', 'nvngx.dll_dlssnr.dll')


def sha256(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def replay(case, enabled, runtime, scene, host, spec, reconstruction=None, guard=None, timing_frames=None, stages=False,
           expected_auto_mask=True):
    case.mkdir(parents=True, exist_ok=False)
    config = configparser.ConfigParser(interpolation=None, strict=False)
    config.optionxform = str
    with (runtime / 'OptiScaler.ini').open(encoding='utf-8-sig') as stream:
        config.read_file(stream)
    for key in ('OptiDllPath', 'NvngxDlssPath'):
        config['Libraries'][key] = str(case)
    config['Plugins']['Path'] = str(case / 'plugins')
    config['DlssNr']['Enabled'] = str(enabled).lower()
    if reconstruction is not None:
        config['DlssNr']['Reconstruction'] = str(reconstruction).lower()
        config['DlssNr']['PresentedTemporalDetail'] = 'false'
    if guard is not None:
        config['DlssNr']['ReconstructionBrightnessGuard'] = str(guard)
    with (case / 'OptiScaler.ini').open('x', encoding='utf-8') as stream:
        config.write(stream, space_around_delimiters=False)
    for library in LIBRARIES:
        os.link(runtime / library, case / library)
    os.link(scene / 'grass-input.bin', case / 'grass-input.bin')
    exe = case / 'NrOrbitHost.exe'
    os.link(host, exe)
    width, height, frames = (spec[key] for key in ('width', 'height', 'frames'))
    with (case / 'stdout.log').open('xb') as stdout, (case / 'stderr.log').open('xb') as stderr:
        if stages and timing_frames:
            raise ValueError('stage capture changes measured GPU work')
        timing = ['--timing-frames', str(timing_frames)] if timing_frames else ['--stages'] if stages else []
        result = subprocess.run([exe, str(width), str(height), str(frames), *timing], cwd=case, stdout=stdout,
                                stderr=stderr, creationflags=subprocess.CREATE_NO_WINDOW, timeout=180)
    if result.returncode or f'PASS {timing_frames or frames} source frames {width}x{height}' not in (case / 'stdout.log').read_text():
        raise RuntimeError(f'host failed ({result.returncode}): {case}')
    if (case / 'grass-output.rgba16f').stat().st_size != width * height * (1 if timing_frames else frames) * 8:
        raise RuntimeError(f'incomplete frame readback: {case}')
    log = (case / 'OptiScaler.log').read_text(errors='replace')
    cadence = [line for line in log.splitlines() if 'DLSS-NR cadence recorded' in line]
    if enabled:
        required = ('modelOutcome=success', 'modelFailures=0', f'colourSize={width}x{height}')
        if reconstruction is not False:
            required += ('feedbackActive=true', 'feedbackHistoryUsable=true', 'feedbackFusionRecorded=true')
        else:
            required += ('feedbackRequested=false',)
        if not any(all(token in line for token in required) for line in cadence):
            raise RuntimeError(f'missing NR or history control receipt for source extent: {case}')
        mask_receipt = f'auto_mask_requested={str(expected_auto_mask).lower()}'
        if not any('preset=1 style=0 skin_requested=-1' in line and mask_receipt in line
                   for line in log.splitlines() if 'NR scalar receipt' in line):
            raise RuntimeError(f'missing standard preset A receipt: {case}')
    elif cadence or 'DLSS-NR first model recording' in log:
        raise RuntimeError(f'unexpected NR recording in off run: {case}')
    return {'output_sha256': sha256(case / 'grass-output.rgba16f'), 'cadence_samples': len(cadence)}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    pairing = parser.add_mutually_exclusive_group()
    pairing.add_argument('--reconstruction-pair', action='store_true', help='keep NR on and toggle only reconstruction')
    parser.add_argument('--brightness-guard', type=float, help='set the same brightness guard on both runs')
    parser.add_argument('--timing-frames', type=int, help='repeat the source for GPU timing; keep only the final readback')
    for name in ('runtime', 'scene', 'host', 'out'):
        parser.add_argument('--' + name, required=True, type=Path)
    args = parser.parse_args()
    if args.brightness_guard is not None and not 0 <= args.brightness_guard <= 1:
        parser.error('brightness guard must be in [0, 1]')
    spec = json.loads((args.scene / 'scene.json').read_text())
    report = {name: sha256(args.runtime / name) for name in LIBRARIES}
    report['source_sha256'] = sha256(args.scene / 'grass-input.bin')
    for name, active in [('before', False), ('after', True)]:
        enabled = active or args.reconstruction_pair
        reconstruction = active if args.reconstruction_pair else None
        report[name] = replay(args.out.resolve() / name, enabled, args.runtime.resolve(), args.scene.resolve(),
                              args.host.resolve(), spec, reconstruction, args.brightness_guard, args.timing_frames)
    report['comparison'] = 'reconstruction' if args.reconstruction_pair else 'NR'
    report['brightness_guard'] = args.brightness_guard
    if args.timing_frames is not None:
        report['timing_frames'] = args.timing_frames
    (args.out / 'replay.json').write_text(json.dumps(report, indent=2) + '\n')


if __name__ == '__main__':
    main()
