"""Measure persistent world-space grass patches during fixed-heading translation."""

import argparse
import hashlib
import json
from pathlib import Path

import numpy as np


LUMA = np.array([.2126, .7152, .0722], dtype='f4')


def analyze(scene, reference, cases):
    spec = json.loads((scene / 'scene.json').read_text())
    if spec['path'] != 'forward':
        raise ValueError('this measurement requires the forward route')
    shape = tuple(spec[key] for key in ('frames', 'height', 'width'))
    labels = np.memmap(scene / 'surface-ids.u32', '<u4', 'r', shape=shape)
    roots = np.load(scene / 'blade-roots.npy')
    fixed = (np.abs(roots[:, 0]) < 8) & (roots[:, 1] >= 8) & (roots[:, 1] < 18)
    indices = np.flatnonzero(fixed)
    root_cells = np.floor(roots[indices] / 2).astype(int)
    cells, inverse, counts = np.unique(root_cells, axis=0, return_inverse=True, return_counts=True)
    inverse = inverse.reshape(-1)
    eligible = np.flatnonzero(counts >= 8)
    if not len(eligible):
        raise ValueError('no sufficiently populated persistent patches')
    lookup = np.full(len(roots) + 10000, -1, dtype=np.int32)
    lookup[indices + 10000] = np.arange(len(indices))
    with (scene / 'grass-input.bin').open('rb') as stream:
        source_sha = hashlib.file_digest(stream, 'sha256').hexdigest()
    paths = {f'{case.parent.name}/{case.name}' if case.name in ('before', 'after') else case.name: case
             for case in [reference, *cases]}
    def read(case):
        size = np.prod(shape) * 8
        path = case / 'grass-output.rgba16f'
        if path.stat().st_size != size or not (case / 'grass-input.bin').samefile(scene/'grass-input.bin'):
            raise ValueError(f'incomplete or unrelated output: {case}')
        return np.memmap(path, '<f2', 'r', shape=(*shape, 4))
    outputs = {name: read(case) for name, case in paths.items()}
    traces = {name: [] for name in paths}
    coverages = []
    for frame, surface in enumerate(labels):
        leaf = lookup[surface]
        mask = leaf >= 0
        leaf = leaf[mask]
        patch_indices = inverse[leaf]
        pixel_counts = np.bincount(patch_indices, minlength=len(cells))
        coverages.append(pixel_counts[eligible])
        patch_values = {}
        for name, pixels in outputs.items():
            luminance = pixels[frame, :, :, :3][mask].astype('f4') @ LUMA
            patch_sum = np.bincount(patch_indices, luminance, minlength=len(cells))
            patch_values[name] = (patch_sum[eligible] / np.maximum(pixel_counts[eligible], 1)).tolist()
        for name in paths:
            traces[name].append(patch_values[name])
    traces = {name: np.array(values) for name, values in traces.items()}
    coverages = np.asarray(coverages)
    persistent = np.min(coverages, axis=0) >= 18
    traces = {name: values[:, persistent] for name, values in traces.items()}
    if not np.any(persistent):
        raise ValueError('no world-space patches retain enough pixels in every frame')
    source = traces[next(iter(traces))]
    def excursion(values):
        return np.diff(np.percentile(values, [5, 95], axis=0), axis=0)[0]
    metrics = {}
    for name, values in traces.items():
        edit = values - source
        metrics[name] = {'output_swing': float(np.mean(excursion(values))), 'signed_edit': float(edit.mean()),
                         'edit_swing': float(np.mean(excursion(edit))),
                         'edit_step_rms': float(np.sqrt(np.mean(np.diff(edit, axis=0)**2))),
                         'patch_edit_swing': excursion(edit).tolist(), 'luma_by_frame': values.tolist()}
    repeat_consistency = {}
    for first, second in (('global-pair/before','global-repeat/before'),
                          ('global-pair/after','global-repeat/after')):
        if first in traces and second in traces:
            difference = traces[first] - traces[second]
            repeat_consistency[f'{first} vs {second}'] = {
                'patch_luma_rms': float(np.sqrt(np.mean(difference ** 2))),
                'patch_luma_bias': float(np.mean(difference)),
                'output_swing_delta': float(np.mean(excursion(traces[first]) - excursion(traces[second])))}
    return {'source_sha256': source_sha, 'cells_xz_units': (cells[eligible][persistent]*2).tolist(),
            'min_surface_pixels': 18, 'coverage_per_frame': coverages[:, persistent].tolist(),
            'persistent_blades_per_cell': counts[eligible][persistent].tolist(), 'cases': metrics,
            'repeat_consistency': repeat_consistency}


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('scene', type=Path)
    parser.add_argument('sr_reference', type=Path)
    parser.add_argument('cases', type=Path, nargs='+')
    parser.add_argument('--out', type=Path, required=True)
    args = parser.parse_args()
    report = analyze(args.scene, args.sr_reference, args.cases)
    args.out.write_text(json.dumps(report, indent=2, allow_nan=False) + '\n')
    for name, case in report['cases'].items():
        print(name, {key: round(value, 6) for key, value in case.items() if isinstance(value, float)})
