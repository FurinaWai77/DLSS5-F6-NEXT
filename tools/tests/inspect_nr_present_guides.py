"""Compare archived production NR guides against the pinned turn's offline surface labels.

This is a read-only diagnostic, not a quality gate. Ideal motion, surface labels and
depth only define and score populations after replay. None is passed to the producer
or shader. The decoded flow .z estimates local texture structure, not correspondence.
"""

import argparse
import hashlib
import json
from pathlib import Path

import numpy as np

from check_nr_present_turn import FIXTURE


APPEARANCE_LIMIT = .065
POPULATIONS = {'far_same_leaf': 369108, 'actor_to_grass': 49080}


def digest(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def frames(path, dtype, shape):
    expected = int(np.prod(shape)) * np.dtype(dtype).itemsize
    if path.stat().st_size != expected:
        raise ValueError(f'incomplete replay data: {path}')
    return np.memmap(path, dtype, 'r', shape=shape)


def ordinal_auc(positive, negative):
    if not positive.size or not negative.size:
        return None
    ordered = np.sort(negative)
    smaller = np.searchsorted(ordered, positive, side='left')
    no_larger = np.searchsorted(ordered, positive, side='right')
    return float((smaller + no_larger).mean() / (2 * ordered.size))


def describe_structure(samples):
    values = np.concatenate(samples)
    if not values.size:
        return values, None
    return values, np.quantile(values, [.1, .5, .9]).tolist()


def inspect(scene, labelled, case):
    source = scene / 'grass-input.bin'
    raw_path = case / 'stage-original.rgba16f'
    label_path = labelled / 'surface-ids.u32'
    guide_path = case / 'guide-motion.rgba16f'
    half_flow_path = case / 'guide-flow-half.rgba16f'
    mask_path = case / 'guide-distrust.r8'
    identity = {path.name: digest(path) for path in (source, raw_path, label_path, guide_path, half_flow_path, mask_path)}
    for path in (source, raw_path):
        if identity[path.name] != FIXTURE[path.name]:
            raise ValueError(f'{path} does not match the archived fixture')

    spec = json.loads((scene / 'scene.json').read_text())
    height, width, count, lead, turn = (spec[key] for key in ('height', 'width', 'frames', 'lead', 'turn'))
    area = height, width
    half_area = height // 2, width // 2
    layout = np.dtype([('colour', '<f2', (*area, 4)), ('depth', '<f4', area), ('motion', '<f2', (*area, 2))])
    recorded = frames(source, layout, (count,))
    labels = np.memmap(label_path, '<u4', 'r').reshape(-1, *area)
    raw = frames(raw_path, '<f2', (count, *area, 4))
    motion = frames(guide_path, '<f2', (count, *area, 4))
    half_motion = frames(half_flow_path, '<f2', (count, *half_area, 4))
    mask = frames(mask_path, 'u1', (count, *half_area))
    rows, columns = np.indices(area, dtype='i4')
    half_rows, half_columns = (rows + .5) * .5 - .5, (columns + .5) * .5 - .5
    base_rows, base_columns = np.floor(half_rows).astype('i4'), np.floor(half_columns).astype('i4')
    row_fraction, column_fraction = half_rows - base_rows, half_columns - base_columns
    taps = [((base_rows + dy).clip(0, half_area[0] - 1), (base_columns + dx).clip(0, half_area[1] - 1))
            for dy, dx in ((0, 0), (0, 1), (1, 0), (1, 1))]
    weights = [(1 - row_fraction) * (1 - column_fraction), (1 - row_fraction) * column_fraction,
               row_fraction * (1 - column_fraction), row_fraction * column_fraction]

    totals = {name: {'samples': 0, 'surviving_correct_surface': 0, 'surviving_wrong_surface': 0,
                     'surviving_prior_actor': 0} for name in POPULATIONS}
    structure = {name: {'correct': [], 'wrong': []} for name in POPULATIONS}
    for frame in range(lead, lead + turn):
        current, previous = labels[frame - lead + 1], labels[frame - lead]
        ideal = recorded[frame]['motion']
        ideal_columns = np.rint(columns + ideal[..., 0]).astype('i4')
        ideal_rows = np.rint(rows + ideal[..., 1]).astype('i4')
        ideal_inside = (ideal_columns >= 0) & (ideal_columns < width) & (ideal_rows >= 0) & (ideal_rows < height)
        ideal_prior = previous[ideal_rows.clip(0, height - 1), ideal_columns.clip(0, width - 1)]

        vectors = motion[frame][..., :2].astype('f4')
        finite = np.isfinite(vectors).all(axis=2)
        target = np.where(finite[..., None], vectors, 0) + np.stack((columns, rows), axis=2)
        inside = (target[..., 0] >= 0) & (target[..., 0] <= width - 1) & (target[..., 1] >= 0) & (target[..., 1] <= height - 1)
        seen_columns = np.floor(target[..., 0].clip(0, width - 1) + .5).astype('i4')
        seen_rows = np.floor(target[..., 1].clip(0, height - 1) + .5).astype('i4')
        seen_prior = previous[seen_rows, seen_columns]
        appearance = np.abs(raw[frame][..., :3].astype('f4') - raw[frame - 1][seen_rows, seen_columns, :3].astype('f4')).max(axis=2)
        distrust = np.maximum.reduce([mask[frame][tap] for tap in taps])
        survives = finite & inside & (distrust < 255) & (appearance < APPEARANCE_LIMIT)
        estimate = sum(half_motion[frame][..., 2][tap] * weight for tap, weight in zip(taps, weights))
        known_estimate = np.isfinite(estimate)
        grass = ideal_inside & (current >= 10000)
        for name, population in (('far_same_leaf', grass & (recorded[frame]['depth'] <= .0125) & (ideal_prior == current)),
                                 ('actor_to_grass', grass & (ideal_prior == 2))):
            correct = population & survives & (seen_prior == current)
            wrong = population & survives & (seen_prior != current)
            row = totals[name]
            row['samples'] += int(population.sum())
            row['surviving_correct_surface'] += int(correct.sum())
            row['surviving_wrong_surface'] += int(wrong.sum())
            row['surviving_prior_actor'] += int((wrong & (seen_prior == 2)).sum())
            structure[name]['correct'].append(estimate[correct & known_estimate])
            structure[name]['wrong'].append(estimate[wrong & known_estimate])

    for name, row in totals.items():
        if row['samples'] != POPULATIONS[name]:
            raise ValueError(f'unexpected {name} sample population: {row["samples"]}')
        row['wrong_surface_fraction_of_population'] = row['surviving_wrong_surface'] / row['samples']
        good, row['correct_structure_quantiles_10_50_90'] = describe_structure(structure[name]['correct'])
        bad, row['wrong_structure_quantiles_10_50_90'] = describe_structure(structure[name]['wrong'])
        row['structure_correct_vs_wrong_roc_auc'] = ordinal_auc(good, bad)
    return {'oracle_inputs_used_for_scoring_only': True,
            'survival_proxy': 'in bounds, four-tap mask not full distrust, dominant RGB error below 0.065 in pinned SDR replay',
            'sha256': identity, 'turn': totals}


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for argument in ('scene', 'labelled', 'case'):
        parser.add_argument(argument, type=Path)
    args = parser.parse_args()
    print(json.dumps(inspect(args.scene, args.labelled, args.case), indent=2, allow_nan=False))
