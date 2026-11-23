"""Measure stop/turn/stop residual luminance and newly exposed ground against a fresh-NR control."""

import argparse
import csv
import json
from pathlib import Path

import numpy as np


def luma(colour):
    rgb = colour[..., :3].astype('f4')
    linear = np.where(rgb <= .04045, rgb / 12.92, ((np.maximum(rgb, .04045) + .055) / 1.055) ** 2.4)
    return linear @ np.array([.2126, .7152, .0722], dtype='f4')


def record_reveal(stats, mask, current, reference):
    pixels = current[mask]
    if not len(pixels):
        return
    fresh = reference[mask]
    codes = np.abs(pixels[:, :3].astype('f4') - fresh[:, :3].astype('f4')).max(axis=1) * 255
    stats['total'] += len(pixels)
    stats['unchanged'] += int(np.all(pixels.view('<u2') == fresh.view('<u2'), axis=1).sum())
    stats['peak_rgb_codes'] = max(stats['peak_rgb_codes'], float(codes.max()))
    above = set(map(tuple, np.argwhere(mask)[codes > 1.0].tolist()))
    stats['over_1_code'] += len(above)
    while above:
        pending = [above.pop()]
        count = 0
        while pending:
            row, column = pending.pop()
            count += 1
            for adjacent_row in range(row-1, row+2):
                for adjacent_column in range(column-1, column+2):
                    neighbour = (adjacent_row, adjacent_column)
                    if neighbour in above:
                        above.remove(neighbour)
                        pending.append(neighbour)
        stats['largest_8_connected_patch_over_1_code'] = max(stats['largest_8_connected_patch_over_1_code'], count)


def measure(scene, labelled, case, fresh=None, unfiltered=False, ground_regions=False):
    if ground_regions and (fresh is not None or unfiltered):
        raise ValueError('reveal scoring requires both sides of the same Evaluate')
    spec = json.loads((scene / 'scene.json').read_text())
    width, height, frames, lead, turn = (spec[key] for key in ('width', 'height', 'frames', 'lead', 'turn'))
    area = (height, width)
    layout = np.dtype([('colour', '<f2', (*area, 4)), ('depth', '<f4', area), ('motion', '<f2', (*area, 2))])
    inputs = np.memmap(scene / 'grass-input.bin', layout, 'r', shape=(frames,))
    originals = np.memmap(labelled / 'grass-input.bin', layout, 'r')
    labels = np.memmap(labelled / 'surface-ids.u32', '<u4', 'r', shape=(len(originals), *area))
    for folder in (case, fresh or case):
        if not (folder / 'grass-input.bin').samefile(scene / 'grass-input.bin'):
            raise ValueError(f'case does not use the given source: {folder}')
    def pixels(path):
        if path.stat().st_size != frames * height * width * 8:
            raise ValueError(f'incomplete output: {path}')
        return np.memmap(path, '<f2', 'r', shape=(frames, *area, 4))
    final = pixels(case / 'grass-output.rgba16f')
    reference = pixels(fresh / 'grass-output.rgba16f' if fresh else case / 'stage-fresh.rgba16f')
    original = inputs['colour'] if fresh else pixels(case / 'stage-original.rgba16f')
    if fresh is None:
        with (case / 'stage-frames.csv').open() as stream:
            records = [tuple(map(int, row)) for row in csv.reader(stream)]
        if [r[0] for r in records] != list(range(frames)) or len({(r[1], r[2]) for r in records}) != frames:
            raise ValueError('incomplete same-Evaluate recording sequence')
        if not np.array_equal(pixels(case / 'stage-final.rgba16f').view('<u2'), final.view('<u2')):
            raise ValueError('captured final is not the frame delivered by the host')
    if unfiltered:
        final = reference
    rows, columns = np.indices(area, dtype='i4')
    results = {key: {'far_same_leaf': [0., 0], 'actor_to_ground': [0., 0], 'far_edit_mean': []}
               for key in ('stopped_before', 'turn', 'stopped_after')}
    previous_ids = previous_edit = None
    reveal_errors = []
    unchanged = 0
    regions = {name: dict(total=0, unchanged=0, over_1_code=0, largest_8_connected_patch_over_1_code=0, peak_rgb_codes=0.)
               for name in ('grass', 'ground_and_foliage', 'stone')}
    for index, frame in enumerate(inputs):
        labelled_index = min(turn, max(0, index - lead + 1))
        if not np.array_equal(frame['colour'], originals[labelled_index]['colour']) or not np.array_equal(frame['depth'], originals[labelled_index]['depth']):
            raise ValueError(f'wrong surface labels for frame {index}')
        surface = labels[labelled_index]
        light = luma(final[index])
        edit = light - luma(original[index])
        far = (surface >= 10000) & (frame['depth'] <= .0125)
        stage = results['stopped_before' if index < lead else 'turn' if index < lead + turn else 'stopped_after']
        if index >= 4:
            stage['far_edit_mean'].append(float(edit[far].mean()))
            old_x = np.rint(columns + frame['motion'][..., 0]).astype('i4')
            old_y = np.rint(rows + frame['motion'][..., 1]).astype('i4')
            inside = (old_x >= 0) & (old_y >= 0) & (old_x < width) & (old_y < height)
            old_x = old_x.clip(0, width-1)
            old_y = old_y.clip(0, height-1)
            old_id = previous_ids[old_y, old_x]
            if ground_regions:
                revealed = inside & (old_id == 2)
                for name, material in (('grass', surface >= 10000), ('ground_and_foliage', surface == 1), ('stone', surface == 3)):
                    record_reveal(regions[name], revealed & material, final[index], reference[index])
            for name, mask, difference in (
                ('far_same_leaf', far & (surface == old_id), edit - previous_edit[old_y, old_x]),
                ('actor_to_ground', (surface >= 10000) & (old_id == 2), light - luma(reference[index])),
            ):
                samples = difference[inside & mask]
                stage[name][0] += np.square(samples).sum(dtype='f8')
                stage[name][1] += samples.size
                if name == 'actor_to_ground' and samples.size:
                    reveal_errors.append(np.abs(samples))
                    unchanged += np.all(final[index][inside & mask].view('<u2') == reference[index][inside & mask].view('<u2'), axis=1).sum().item()
        previous_ids, previous_edit = surface, edit
    for stage in results.values():
        curve = np.asarray(stage.pop('far_edit_mean'))
        stage['far_signed_mean'] = float(curve.mean())
        stage['far_mean_frame_delta_rms'] = float(np.sqrt(np.mean(np.diff(curve)**2)))
        for name in ('far_same_leaf', 'actor_to_ground'):
            energy, count = stage[name]
            stage[name] = dict(samples=count, rms=float(np.sqrt(energy/count)) if count else None)
    if reveal_errors:
        errors = np.concatenate(reveal_errors)
        results['reveal'] = dict(samples=errors.size, unchanged=unchanged, p95=float(np.quantile(errors, .95)),
                                 p99=float(np.quantile(errors, .99)), maximum=float(errors.max()))
    if ground_regions:
        results['ground_regions'] = regions
    return results


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('scene', 'labelled', 'case'):
        parser.add_argument(name, type=Path)
    parser.add_argument('fresh', type=Path, nargs='?', help='separate reference run; omit for authenticated same-Evaluate stages')
    parser.add_argument('--unfiltered', action='store_true', help='measure fresh NR before reconstruction')
    parser.add_argument('--ground-regions', action='store_true', help='score newly exposed grass, terrain and stone against same-Evaluate NR')
    args = parser.parse_args()
    result = measure(args.scene, args.labelled, args.case, args.fresh, args.unfiltered, args.ground_regions)
    print(json.dumps(result['ground_regions'] if args.ground_regions else result, indent=2, allow_nan=False))
