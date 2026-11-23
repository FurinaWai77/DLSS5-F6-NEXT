"""Compare the GPU timestamps of reconstructed-scene replays with matching inputs."""

import argparse
import configparser
import json
import math
from pathlib import Path
import re
from statistics import median

from replay_nr_orbit import LIBRARIES, sha256


def recordings(lines, dispatches):
    partitions, histories = {}, {}
    for line in lines:
        if 'F6 NR GPU partition:' in line:
            target = partitions
        elif 'F6 NR GPU scene history:' in line:
            target = histories
        else:
            continue
        fields = dict(re.findall(r'(\w+)=([^\s]+)', line))
        if int(fields['sampleDispatch']) not in dispatches:
            continue
        key = tuple(fields[name] for name in ('sampleDispatch', 'sampleEpoch', 'queue', 'list', 'fenceTarget'))
        if key in target or fields['same_recording'] != 'true':
            raise ValueError(f'duplicate or unverified timestamp: {key}')
        target[key] = fields
    if partitions.keys() != histories.keys() or sorted(int(key[0]) for key in partitions) != sorted(dispatches):
        raise ValueError('missing or unpaired GPU timestamps')
    rows = []
    for key, partition in sorted(partitions.items(), key=lambda entry: int(entry[0][0])):
        scene = histories[key]
        if (not 0 < int(key[-1]) <= int(partition['fenceCompleted']) < 2**64-1 or
                partition['completion'] != 'existing_actual_queue_fence' or partition['disjoint'] != 'true' or
                scene['subset'] != 'resolve' or scene['feedbackMode'] != 'experimental-nr-reconstruction'):
            raise ValueError(f'not a completed reconstruction sample: {key}')
        times = {name: float(partition[name]) for name in ('total_ms', 'model_ms', 'resolve_ms')}
        times['scene_history_ms'] = float(scene['scene_history_ms'])
        if not all(math.isfinite(value) and value >= 0 for value in times.values()) or not (
                times['scene_history_ms'] <= times['resolve_ms'] <= times['total_ms']):
            raise ValueError(f'inconsistent timestamp intervals: {key}')
        rows.append(dict(dispatch=int(key[0]), epoch=int(key[1]), queue=key[2], list=key[3], fence=int(key[4]), **times))
    return rows


def settings(path):
    config = configparser.ConfigParser(interpolation=None, strict=False)
    with path.open(encoding='utf-8-sig') as stream:
        config.read_file(stream)
    for section, option in (('Libraries', 'OptiDllPath'), ('Libraries', 'NvngxDlssPath'), ('Plugins', 'Path')):
        config.remove_option(section, option)
    return {section: dict(config[section]) for section in config.sections()}


def measure(cases, dispatches):
    shared = ('grass-input.bin', 'NrOrbitHost.exe', *LIBRARIES[1:])
    reference = cases[0]
    common = {name: sha256(reference / name) for name in shared}
    config = settings(reference / 'OptiScaler.ini')
    variants = {}
    for case in cases:
        if settings(case / 'OptiScaler.ini') != config or any(not (case / name).samefile(reference / name)
                and sha256(case / name) != common[name] for name in shared):
            raise ValueError(f'replay input, host, model or settings differ: {case}')
        variant = variants.setdefault(sha256(case / LIBRARIES[0]), {'samples': []})
        with (case / 'OptiScaler.log').open(encoding='utf-8', errors='replace') as log:
            variant['samples'].extend(dict(case=case.name, **row) for row in recordings(log, dispatches))
    for variant in variants.values():
        rows = variant['samples']
        variant['summary'] = {}
        for metric in ('scene_history_ms', 'resolve_ms', 'model_ms', 'total_ms'):
            values = [row[metric] for row in rows]
            variant['summary'][metric] = dict(n=len(values), p50=median(values), minimum=min(values), maximum=max(values))
    return dict(shared_sha256=common, variants=variants)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('cases', type=Path, nargs='+')
    parser.add_argument('--dispatch', type=int, nargs='+', default=[64, 128, 192, 256])
    args = parser.parse_args()
    print(json.dumps(measure(args.cases, args.dispatch), indent=2, allow_nan=False))
