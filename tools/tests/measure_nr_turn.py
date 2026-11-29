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


def fresh_blend_gap(current, fresh, prior, prior_fresh):
    """Least possible luminance gap with independent endpoint weights per RGB channel and frame."""
    current_low = luma(np.minimum(current, fresh))
    current_high = luma(np.maximum(current, fresh))
    prior_low = luma(np.minimum(prior, prior_fresh))
    prior_high = luma(np.maximum(prior, prior_fresh))
    return np.maximum(0., np.maximum(current_low - prior_high, prior_low - current_high))


def check_picture_contract(raw, fresh, output):
    if not np.isfinite(output).all():
        raise ValueError('nonfinite final picture')
    if not np.array_equal(output[..., 3].view('<u2'), fresh[..., 3].view('<u2')):
        raise ValueError('reconstruction changed fresh alpha')
    no_edit = np.all(fresh[..., :3] == raw[..., :3], axis=-1)
    if not np.array_equal(output[no_edit].view('<u2'), fresh[no_edit].view('<u2')):
        raise ValueError('reconstruction changed a pixel with no NR edit')
    return int(no_edit.sum())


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


def measure(scene, labelled, case, fresh=None, unfiltered=False, ground_regions=False, picture_metrics=False,
            fresh_blend_bound=False, grass_light=False):
    if fresh_blend_bound and (not picture_metrics or fresh is not None or unfiltered):
        raise ValueError('blend bound requires same-Evaluate final picture scoring')
    if ground_regions and (fresh is not None or unfiltered):
        raise ValueError('reveal scoring requires both sides of the same Evaluate')
    spec = json.loads((scene / 'scene.json').read_text())
    width, height, frames, lead, turn = (spec[key] for key in ('width', 'height', 'frames', 'lead', 'turn'))
    area = (height, width)
    meters = {}
    contour = None
    if grass_light:
        if not picture_metrics or fresh is not None:
            raise ValueError('grass light requires same-Evaluate picture metrics')
        from nr_grass_light import GrassLight
        from nr_actor_contour import ActorContour
        meters = {size: GrassLight(area, size) for size in (16, 32)}
        contour = ActorContour()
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
    picture = {phase: {'leaf_energy': 0., 'raw_leaf_energy': 0., 'samples': 0, 'no_edit': 0, 'means': [], 'raw_means': [],
                       'fresh_edit_means': []} for phase in results} if picture_metrics else None
    previous_light = previous_raw = None
    previous_fresh = None
    reveal_errors = []
    unchanged = 0
    bound_energy = 0.
    regions = {name: dict(total=0, unchanged=0, over_1_code=0, largest_8_connected_patch_over_1_code=0, peak_rgb_codes=0.)
               for name in ('grass', 'ground_and_foliage', 'stone')}
    for index, frame in enumerate(inputs):
        labelled_index = min(turn, max(0, index - lead + 1))
        if not np.array_equal(frame['colour'], originals[labelled_index]['colour']) or not np.array_equal(frame['depth'], originals[labelled_index]['depth']):
            raise ValueError(f'wrong surface labels for frame {index}')
        surface = labels[labelled_index]
        light = luma(final[index])
        raw_light = luma(original[index])
        if meters:
            fresh_light = luma(reference[index])
        edit = light - raw_light
        far = (surface >= 10000) & (frame['depth'] <= .0125)
        phase = 'stopped_before' if index < lead else 'turn' if index < lead + turn else 'stopped_after'
        stage = results[phase]
        if picture is not None:
            picture[phase]['no_edit'] += check_picture_contract(original[index], reference[index], final[index])
        if index >= 4:
            stage['far_edit_mean'].append(float(edit[far].mean()))
            old_x = np.rint(columns + frame['motion'][..., 0]).astype('i4')
            old_y = np.rint(rows + frame['motion'][..., 1]).astype('i4')
            inside = (old_x >= 0) & (old_y >= 0) & (old_x < width) & (old_y < height)
            old_x = old_x.clip(0, width-1)
            old_y = old_y.clip(0, height-1)
            old_id = previous_ids[old_y, old_x]
            if meters:
                grass = surface >= 10000
                persistent = inside & grass & (old_id >= 10000)
                prior = (old_y, old_x)
                prior_images = (previous_light[prior], previous_raw[prior], previous_fresh[prior])
                for meter in meters.values():
                    meter.frame(phase, index, grass, persistent, light, raw_light, fresh_light, *prior_images)
                if phase == 'turn':
                    contour.add(original[index], reference[index], final[index], frame['depth'], grass, inside & (old_id == 2), inside)
            if picture is not None:
                same_leaf = inside & far & (surface == old_id)
                stats = picture[phase]
                stats['samples'] += int(same_leaf.sum())
                if fresh_blend_bound and phase == 'turn':
                    previous_leaf = (old_y[same_leaf], old_x[same_leaf])
                    gap = fresh_blend_gap(final[index][same_leaf], reference[index][same_leaf],
                                          final[index-1][previous_leaf], reference[index-1][previous_leaf])
                    bound_energy += np.square(gap).sum(dtype='f8')
                for image, previous, key in ((light, previous_light, 'leaf_energy'),
                                             (raw_light, previous_raw, 'raw_leaf_energy')):
                    delta = (image - previous[old_y, old_x])[same_leaf]
                    stats[key] += np.square(delta).sum(dtype='f8')
                stats['means'].append(float(light.mean(dtype='f8')))
                stats['raw_means'].append(float(raw_light.mean(dtype='f8')))
                stats['fresh_edit_means'].append(float((luma(reference[index])-raw_light)[far].mean()))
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
        if meters:
            previous_fresh = fresh_light
        if picture is not None:
            previous_light, previous_raw = light, raw_light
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
    if picture is not None:
        for phase, stats in picture.items():
            count = stats['samples']
            results[phase]['picture'] = {
                'leaf_samples': count,
                'unchanged_no_edit_samples': stats['no_edit'],
                'output_leaf_rms': float(np.sqrt(stats['leaf_energy']/count)) if count else None,
                'raw_leaf_rms': float(np.sqrt(stats['raw_leaf_energy']/count)) if count else None,
                'output_screen_rms': float(np.sqrt(np.mean(np.diff(stats['means'])**2))) if len(stats['means']) > 1 else None,
                'raw_screen_rms': float(np.sqrt(np.mean(np.diff(stats['raw_means'])**2))) if len(stats['raw_means']) > 1 else None,
                'fresh_edit_mean': float(np.mean(stats['fresh_edit_means'])) if stats['fresh_edit_means'] else None,
            }
    if fresh_blend_bound:
        samples = picture['turn']['samples']
        results['turn']['fresh_blend_lower_bound'] = dict(samples=samples, energy=float(bound_energy),
            rms=float(np.sqrt(bound_energy / samples)) if samples else None)
    if meters:
        results['grass_light'] = {str(size): meter.report() for size, meter in meters.items()}
        results['actor_contour'] = contour.summary()
    return results


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('scene', 'labelled', 'case'):
        parser.add_argument(name, type=Path)
    parser.add_argument('fresh', type=Path, nargs='?', help='separate reference run; omit for authenticated same-Evaluate stages')
    parser.add_argument('--unfiltered', action='store_true', help='measure fresh NR before reconstruction')
    parser.add_argument('--ground-regions', action='store_true', help='score newly exposed grass, terrain and stone against same-Evaluate NR')
    parser.add_argument('--picture-metrics', action='store_true', help='include aligned final and raw luminance as well as the NR edit')
    args = parser.parse_args()
    result = measure(args.scene, args.labelled, args.case, args.fresh, args.unfiltered, args.ground_regions, args.picture_metrics)
    print(json.dumps(result['ground_regions'] if args.ground_regions else result, indent=2, allow_nan=False))
