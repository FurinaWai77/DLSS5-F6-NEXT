"""Verify retained Recording B inputs and rescore the 24-frame A/B offline."""

import argparse
import hashlib
import json
import math
from pathlib import Path
import stat
from unittest.mock import patch

import measure_nr_grass_band as scorer


def require_regular_file(path):
    for part in (*reversed(path.parents), path):
        info = part.lstat()
        if stat.S_ISLNK(info.st_mode) or getattr(info, 'st_file_attributes', 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT:
            raise ValueError(f'Linked path component: {part}')
    if not stat.S_ISREG(info.st_mode):
        raise ValueError(f'Not a regular file: {path}')


def read_json(path):
    require_regular_file(path)
    return json.loads(path.read_bytes())


def verify_file(path, expected):
    require_regular_file(path)
    with path.open('rb') as stream:
        actual = hashlib.file_digest(stream, 'sha256').hexdigest()
    if actual != expected.lower():
        raise ValueError(f'SHA-256 mismatch: {path}')


def rescore(receipt):
    private = receipt.parent
    saved = read_json(receipt)
    retained = set()
    for entry in saved['Saved'] + saved['ExistingLib']:
        path = Path(entry.get('Destination') or entry['Path'])
        verify_file(path, entry['SHA256'])
        retained.add(path)

    lib = Path(saved['ExistingLib'][0]['Path']).parents[1]
    recording = lib / 'Native-Motion-Reduced-Recording-B'
    source = lib / 'Recording-B-24f-Source'
    control = lib / 'Recording-B-24f-FB16-Control'
    candidate = lib / 'Endpoint-Independent-46092-Final'
    capture_receipt = private / 'capture-receipt.json'
    model = read_json(capture_receipt)
    aliases = {
        private / 'grass-input.bin': source / 'grass-input.bin',
        control / 'replay.json': private / 'fb16-control-replay.json',
        candidate / 'replay.json': private / 'endpoint-final-replay.json',
        Path(model['stage_sequence']['path']): private / 'stage-frames.csv',
    }
    for role, name in scorer.COLOURS.items():
        aliases[Path(model['planes'][name]['path'])] = (source if role == 'prelook' else recording) / name

    original_open = Path.open
    original_mapped = scorer.mapped

    def retained_path(path):
        resolved = aliases.get(path, path)
        if resolved not in retained:
            raise ValueError(f'Input not verified by the preservation receipt: {resolved}')
        return resolved

    def redirected_open(path, *args, **kwargs):
        return original_open(retained_path(path), *args, **kwargs)

    def redirected_mapped(path, *args, **kwargs):
        return original_mapped(retained_path(Path(path)), *args, **kwargs)

    with patch.object(Path, 'open', redirected_open), patch.object(scorer, 'mapped', redirected_mapped):
        return scorer.analyze(private, capture_receipt, [('fb16', control), ('final-endpoint', candidate)],
                              [298., 129., 370., 121.])


def compare_scores(actual, baseline, location='$'):
    if isinstance(actual, dict) and isinstance(baseline, dict) and actual.keys() <= baseline.keys():
        for key, value in actual.items():
            yield from compare_scores(value, baseline[key], f'{location}.{key}')
    elif isinstance(actual, (list, tuple)) and isinstance(baseline, list) and len(actual) == len(baseline):
        for index, (value, expected) in enumerate(zip(actual, baseline)):
            yield from compare_scores(value, expected, f'{location}[{index}]')
    elif isinstance(actual, float) and type(baseline) in (int, float):
        if not math.isclose(actual, baseline, rel_tol=1e-9, abs_tol=1e-12):
            raise ValueError(f'Score mismatch at {location}: {actual!r} != {baseline!r}')
        yield abs(actual - baseline)
    elif not isinstance(actual, (dict, list, tuple)) and type(actual) is type(baseline) and actual == baseline:
        yield 0
    else:
        raise ValueError(f'Score mismatch at {location}')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--receipt', type=Path, required=True, help='Private preservation receipt JSON')
    parser.add_argument('--baseline', type=Path, help='Historical score JSON (may include additional replay arms)')
    args = parser.parse_args()
    result = rescore(args.receipt.absolute())
    if args.baseline is not None:
        deltas = list(compare_scores(result, read_json(args.baseline.absolute())))
        result = {'compared_leaves': len(deltas), 'max_abs_delta': max(deltas), 'routes': list(result['routes'])}
    print(json.dumps(result, indent=2, allow_nan=False))


if __name__ == '__main__':
    main()
