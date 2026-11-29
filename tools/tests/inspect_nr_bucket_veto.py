"""Audit a finished SDR bucket replay; oracle masks never feed the reconstruction."""

import argparse
import json
from pathlib import Path

import numpy as np

from check_nr_present_turn import FIXTURE, verify_file
from inspect_nr_present_guides import digest, frames
from measure_nr_turn import luma
from nr_actor_contour import ActorContour


def project(shape, motion):
    height, width = shape
    rows, columns = np.indices(shape)
    target_x = np.rint(columns + motion[..., 0]).astype('i4')
    target_y = np.rint(rows + motion[..., 1]).astype('i4')
    valid = (target_x >= 0) & (target_x < width) & (target_y >= 0) & (target_y < height)
    return valid, (target_y.clip(0, height - 1), target_x.clip(0, width - 1))


def partition(current_ids, previous_ids, motion):
    valid, indices = project(current_ids.shape, motion)
    prior = previous_ids[indices]
    grass = current_ids >= 10000
    actor = valid & (prior == 2)
    return grass, actor, valid, grass & valid & (prior >= 10000)


def audit(scene, labelled, case):
    for name in ('grass-input.bin', 'stage-original.rgba16f', 'stage-fresh.rgba16f', 'stage-frames.csv'):
        verify_file(case / name, FIXTURE[name])
    verify_file(labelled / 'surface-ids.u32', 'a65ed558b7fd144372e92d91c65368cdd9842af9652b80bc564cbe7bd0def620')
    verify_file(scene / 'scene.json', 'e3cde976e2dab7b4cf8a62b144290d8289b41ac42c83f66a64304e1a68fa7db1')
    spec = json.loads((scene / 'scene.json').read_text())
    height, width, count, lead, turn = (spec[key] for key in ('height', 'width', 'frames', 'lead', 'turn'))
    shape = height, width
    image_shape = (count, *shape, 4)
    raw = frames(case / 'stage-original.rgba16f', '<f2', image_shape)
    fresh = frames(case / 'stage-fresh.rgba16f', '<f2', image_shape)
    final = frames(case / 'stage-final.rgba16f', '<f2', image_shape)
    forbidden = frames(case / 'fb-forbidden.r8', 'u1', (count, *shape))
    fb_only = frames(case / 'fb-only.r8', 'u1', (count, *shape))
    ids = np.memmap(labelled / 'surface-ids.u32', '<u4', 'r').reshape(-1, *shape)
    layout = np.dtype([('colour', '<f2', (*shape, 4)), ('depth', '<f4', shape), ('motion', '<f2', (*shape, 2))])
    ground_truth = frames(case / 'grass-input.bin', layout, (count,))
    actual, force_reveal = ActorContour(), ActorContour()
    counts = dict(reveal=0, reveal_forbidden=0, reveal_allowed_changed=0, persistent_grass=0,
                  persistent_grass_forbidden=0, reveal_fb_only=0, persistent_grass_fb_only=0,
                  all_forbidden=0, patches=0, fully_forbidden_patches=0)
    rows, cols = np.indices(shape)
    tiles = rows // 16 * ((width + 15) // 16) + cols // 16
    areas = np.bincount(tiles.ravel())
    fixed_energy = 0.
    for index in range(count):
        mask = forbidden[index]
        if ((mask != 0) & (mask != 255)).any() or (index == 0 and not mask.all()):
            raise ValueError(f'invalid FB mask at frame {index}')
        hard = mask == 255
        pure = fb_only[index] == 255
        if ((fb_only[index] != 0) & ~pure).any() or (pure & ~hard).any():
            raise ValueError(f'invalid standalone FB veto at frame {index}')
        different = (final[index].view('<u2') != fresh[index].view('<u2')).any(axis=2)
        if (different & hard).any():
            raise ValueError(f'hard veto did not preserve fresh at frame {index}')
        counts['all_forbidden'] += int(hard.sum())
        offset = index - lead
        if not 0 <= offset < turn:
            continue
        frame = ground_truth[index]
        grass, actor, valid, persistent = partition(ids[offset + 1], ids[offset], frame['motion'])
        reveal = grass & actor
        counts['reveal'] += int(reveal.sum())
        counts['reveal_forbidden'] += int((hard & reveal).sum())
        counts['reveal_allowed_changed'] += int((different & ~hard & reveal).sum())
        counts['persistent_grass'] += int(persistent.sum())
        counts['persistent_grass_forbidden'] += int((hard & persistent).sum())
        counts['persistent_grass_fb_only'] += int((pure & persistent).sum())
        counts['reveal_fb_only'] += int((pure & reveal).sum())
        _, prior = project(shape, frame['motion'])
        blocked = hard & (forbidden[index - 1][prior] == 255)
        groups = tiles[persistent]
        samples = np.bincount(groups, minlength=areas.size)
        mutable = np.bincount(tiles[persistent & ~blocked], minlength=areas.size)
        scored = samples >= np.maximum(4, .25 * areas)
        fixed = scored & (mutable == 0)
        step = luma(fresh[index]) - luma(fresh[index - 1])[prior]
        steps = np.bincount(groups, weights=step[persistent], minlength=areas.size)
        fixed_energy += np.square(steps[fixed] / samples[fixed]).sum()
        counts['patches'] += int(scored.sum())
        counts['fully_forbidden_patches'] += int(fixed.sum())
        corrected = final[index].copy()
        corrected[reveal] = fresh[index][reveal]
        for meter, image in ((actual, final[index]), (force_reveal, corrected)):
            meter.add(raw[index], fresh[index], image, frame['depth'], grass, actor, valid)
    if (counts['reveal'], counts['patches']) != (49080, 25584):
        raise ValueError('unexpected turn sample population')
    return dict(counts=counts, actual=actual.summary(), oracle_fresh_on_revealed_grass_only=force_reveal.summary(),
                turn_rms_lower_bound_from_fully_forbidden_patches=float(np.sqrt(fixed_energy / counts['patches'])),
                mask_sha256=digest(case / 'fb-forbidden.r8'), fb_only_sha256=digest(case / 'fb-only.r8'),
                final_sha256=digest(case / 'stage-final.rgba16f'))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ('scene', 'labelled', 'case'):
        parser.add_argument(arg, type=Path)
    args = parser.parse_args()
    print(json.dumps(audit(args.scene, args.labelled, args.case), allow_nan=False, indent=2))
