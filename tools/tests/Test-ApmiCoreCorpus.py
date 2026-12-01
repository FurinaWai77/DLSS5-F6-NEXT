"""Check the pinned APMI host with the native MI compiler, without installing anything."""

import argparse
import hashlib
import json
from pathlib import Path
import runpy
import subprocess
from tempfile import TemporaryDirectory


ROOT = Path(__file__).resolve().parents[2]
OVERLAY = ROOT / 'tools/runtime/New-F6OverlayMiCore.py'


def run_cases(probe, output, mods, selections):
    source, payload = runpy.run_path(str(OVERLAY))['read_upstream_core']('APMI')
    inputs = {name: hashlib.sha256(data).hexdigest() for name, data in payload.items()}
    core_inis = {name for name in inputs if name.startswith('Core/APMI/') and name.endswith('.ini')}
    if len(inputs) != 21 or len(core_inis) != 7:
        raise ValueError('The pinned APMI Core inventory has changed')
    report = {'source': source, 'payloadSha256': inputs, 'cases': [], 'executed': False}
    with TemporaryDirectory(prefix='F6-apmi-corpus-') as temporary:
        workspace = Path(temporary)
        host = workspace / 'APMI'
        for name, data in payload.items():
            path = host / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(data)
        control = workspace / 'Mods' / 'control' / 'empty.ini'
        control.parent.mkdir(parents=True)
        control.write_bytes(b'; Empty explicit selection for the Core-only import.\n')
        cases = [('core', control.parents[1], [control])]
        cases.extend((f'single-{index}', mods, [selected]) for index, selected in enumerate(selections, 1))
        if len(selections) > 1:
            cases.append(('combined', mods, selections))
        for label, scan_root, packages in cases:
            request = {'hostRoot': str(host / 'd3dx.ini'), 'modsRoot': str(scan_root), 'bundledHost': True,
                       'graphicsApi': 'dx11', 'package': True, 'packages': list(map(str, packages))}
            (workspace / 'request.json').write_text(json.dumps(request), encoding='utf-8')
            process = subprocess.run([probe, 'request.json'], cwd=workspace, capture_output=True, timeout=90)
            if process.returncode not in (0, 1, 3):
                raise RuntimeError(f'Corpus probe failed: {process.returncode} {process.stderr!r}')
            result = json.loads(process.stdout)
            loaded_paths = {Path(item['path']) for item in result['files']}
            complete = all(host / name in loaded_paths for name in core_inis | {'d3dx.ini'})
            valid = result['hostImported'] and complete and all(any(
                path == package or path.is_relative_to(package) for path in loaded_paths) for package in packages)
            for item in result['files']:
                path = Path(item['path'])
                item['sha256'] = hashlib.sha256(path.read_bytes()).hexdigest()
                for field in ('path', 'packageRoot'):
                    value = Path(item[field])
                    if value.is_relative_to(workspace):
                        item[field] = value.relative_to(workspace).as_posix()
            for kind in ('diagnostics', 'compileDiagnostics'):
                for item in result.get(kind, []):
                    path = Path(item['file'])
                    if path.is_relative_to(workspace):
                        item['file'] = path.relative_to(workspace).as_posix()
            report['cases'].append(dict(name=label, selected=request['packages'] if label != 'core' else [],
                                        closureVerified=valid, **result))
            diagnostics = result.get('compileDiagnostics') or result['diagnostics']
            detail = '' if not diagnostics else f"; {diagnostics[0]['file']}:{diagnostics[0]['line']}: {diagnostics[0]['message']}"
            print(f"{label}: files={len(loaded_paths)} closure={valid} compiled={result['compiled']}{detail}")
    output.write_text(json.dumps(report, indent=2, ensure_ascii=False) + '\n', encoding='utf-8')
    return all(case['closureVerified'] and case['compiled'] for case in report['cases'])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--probe', type=Path, required=True, help='Built by Get-MiCoreCorpus.ps1 -BuildProbeOnly')
    parser.add_argument('--output', type=Path, required=True, help='JSON report; parent directory must exist')
    parser.add_argument('--mods-root', type=Path)
    parser.add_argument('--package', action='append', type=Path, default=[], help='Explicit unmodified package; repeat for a combined case')
    args = parser.parse_args()
    if bool(args.mods_root) != bool(args.package):
        parser.error('--mods-root and --package must be supplied together')
    passed = run_cases(args.probe.resolve(strict=True), args.output, args.mods_root and args.mods_root.absolute(),
                       [path.absolute() for path in args.package])
    return 0 if passed else 1


if __name__ == '__main__':
    raise SystemExit(main())
