"""Measure motion-aligned luminance changes on known surfaces of the dense orbit fixture."""

import argparse
import hashlib
import json
from pathlib import Path

import numpy as np


def measure(scene, pair, repeat, guard_reference=None, reconstruction=False):
    spec = json.loads((scene / 'scene.json').read_text())
    receipt = json.loads((pair / 'replay.json').read_text())
    frames, height, width = (spec[key] for key in ('frames', 'height', 'width'))
    with (scene / 'grass-input.bin').open('rb') as stream:
        if hashlib.file_digest(stream, 'sha256').hexdigest() != receipt['source_sha256']:
            raise ValueError('surface labels do not belong to the replay input')
    shape = (frames, height, width)
    labels = np.memmap(scene / 'surface-ids.u32', '<u4', 'r', shape=shape)
    plane = width * height
    planes = np.dtype([('rgb', '<f2', (height, width, 4)), ('depth', '<f4', (height, width)),
                       ('motion', '<f2', (height, width, 2))])
    inputs = np.memmap(scene / 'grass-input.bin', planes, 'r', shape=(frames,))
    assert planes.itemsize == 16 * plane
    files = ({'off': pair / 'before', 'on': pair / 'after'} if reconstruction else
             {'strict': pair / 'before', 'relaxed': pair / 'after', 'strict_repeat': repeat})
    if reconstruction and repeat is not None:
        files['previous_on'] = repeat
    comparison_names = tuple(files)
    if guard_reference:
        files.update(zip(('full_guard', 'no_reconstruction'), guard_reference, strict=True))
    outputs = {name: np.memmap(folder / 'grass-output.rgba16f', '<f2', 'r', shape=(*shape, 4))
               for name, folder in files.items()}
    rows, columns = np.indices((height, width), dtype=np.int32)
    coeff = np.array([.2126, .7152, .0722], dtype=np.float32)
    previous = {}
    totals = {}
    guard_squares = {name: 0. for name in ('full_guard', 'strict', 'strict_repeat')}
    guard_count = 0
    signed_sums = dict.fromkeys(comparison_names, 0.)
    far_count = 0
    for frame, inputs_now in enumerate(inputs):
        source = inputs_now['rgb'][:, :, :3].astype('f4') @ coeff
        edits = {name: (pixels[frame, :, :, :3].astype('f4') @ coeff) - source for name, pixels in outputs.items()}
        if reconstruction:
            far_grass = (labels[frame] >= 10000) & (inputs_now['depth'] <= .0125)
            far_count += np.count_nonzero(far_grass)
            for name in signed_sums:
                signed_sums[name] += edits[name][far_grass].sum(dtype=np.float64)
        if guard_reference:
            far_grass = (labels[frame] >= 10000) & (inputs_now['depth'] <= .0125)
            guard_count += np.count_nonzero(far_grass)
            reference = edits.pop('no_reconstruction')[far_grass]
            for name in guard_squares:
                guard_squares[name] += np.sum(np.square(edits[name][far_grass] - reference), dtype=np.float64)
            del edits['full_guard']
        if frame:
            old_x = np.rint(columns + inputs_now['motion'][:, :, 0]).astype(np.int32)
            old_y = np.rint(rows + inputs_now['motion'][:, :, 1]).astype(np.int32)
            valid = (old_x >= 0) & (old_x < width) & (old_y >= 0) & (old_y < height)
            old_x = old_x.clip(0, width - 1)
            old_y = old_y.clip(0, height - 1)
            old_id = labels[frame - 1, old_y, old_x]
            surface = labels[frame]
            grass = surface >= 10000
            same_blade = grass & (surface == old_id)
            groups = {'far_same_blade': same_blade & (inputs_now['depth'] <= .0125),
                      'all_same_blade': same_blade, 'actor_to_grass': (old_id == 2) & grass,
                      'grass_to_actor': (old_id >= 10000) & (surface == 2)}
            for group, mask in groups.items():
                indices = np.where(mask & valid)
                accumulator = totals.setdefault(group, {'pixels': 0, **dict.fromkeys(edits, 0.)})
                accumulator['pixels'] += len(indices[0])
                for name in edits:
                    current = edits[name][indices]
                    if group.endswith('same_blade'):
                        current = current - previous[name][old_y[indices], old_x[indices]]
                    accumulator[name] += np.sum(np.square(current), dtype=np.float64)
        previous = edits
    for group in totals.values():
        if not group['pixels']:
            raise ValueError('no matching surface samples')
        for name in comparison_names:
            group[name] = float(np.sqrt(group[name] / group['pixels']))
    if reconstruction:
        totals['far_grass_mean_signed_edit'] = {'pixels': int(far_count), **{
            name: float(total / far_count) for name, total in signed_sums.items()}}
    if guard_reference:
        if not guard_count:
            raise ValueError('no far grass for guard comparison')
        totals['far_grass_distance_to_no_reconstruction'] = {
            'pixels': int(guard_count), **{name: float(np.sqrt(total / guard_count)) for name, total in guard_squares.items()}}
    return totals


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for argument in ('scene', 'pair'):
        parser.add_argument(argument, type=Path)
    parser.add_argument('repeat', type=Path, nargs='?')
    comparisons = parser.add_mutually_exclusive_group()
    comparisons.add_argument('--guard-reference', nargs=2, type=Path, metavar=('FULL_GUARD', 'NO_RECONSTRUCTION'))
    comparisons.add_argument('--reconstruction', action='store_true', help='compare off/on with a previous on run')
    args = parser.parse_args()
    if args.repeat is None and not args.reconstruction:
        parser.error('a strict repeat is required for foliage comparisons')
    print(json.dumps(measure(args.scene, args.pair, args.repeat, args.guard_reference, args.reconstruction), indent=2, allow_nan=False))
