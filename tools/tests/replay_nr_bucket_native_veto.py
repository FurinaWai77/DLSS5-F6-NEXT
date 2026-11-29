"""Overlay a synthetic-only, projection-derived native veto on a frozen FB16 output."""

import argparse
import csv
import json
import os
from pathlib import Path

import numpy as np

from check_nr_native_visibility import digest, load_guides, read_plane
from check_nr_present_turn import FIXTURE, verify_file
from nr_native_visibility import Source, visibility


BASELINE_SHA = '3338633bc1a304dd58616c8ec6d79f36a26937bd02bf6fc3e4b30a1e97848850'
BASELINE_MASK_SHA = '930d80bb7fc122f5709042962625dd1d5b16d19e5e9c5b38a0b58ebda4f534d8'
GUIDE_SHA = '1f2fde5f9f8bffe2d8b940f9d025a4d66144eee2fa5f378dc592cf7952551669'


def overlay(fb16, guide_path, output, explicit_coverage):
    if not explicit_coverage:
        raise ValueError('the synthetic scene coverage must be explicitly declared')
    for name, expected in FIXTURE.items():
        verify_file(fb16 / name, expected)
    verify_file(fb16 / 'stage-final.rgba16f', BASELINE_SHA)
    verify_file(fb16 / 'fb-forbidden.r8', BASELINE_MASK_SHA)
    verify_file(guide_path, GUIDE_SHA)
    count, height, width = 90, 360, 640
    with (fb16 / 'stage-frames.csv').open() as stream:
        records = [tuple(map(int, row)) for row in csv.reader(stream)]
    if [record[0] for record in records] != list(range(count)):
        raise ValueError('unexpected stage frame sequence')
    sources = [Source(1, 1, 1, ordinal, evaluate, width, height) for _, evaluate, ordinal in records]
    guides = load_guides(guide_path)
    if [guide.source for guide in guides] != sources:
        raise ValueError('the synthetic guide is not bound to both Evaluate and real source identity')
    shape = (count, height, width, 4)
    fresh = read_plane(fb16 / 'stage-fresh.rgba16f', '<f2', shape)
    final = read_plane(fb16 / 'stage-final.rgba16f', '<f2', shape)
    fb = read_plane(fb16 / 'fb-forbidden.r8', 'u1', shape[:-1])
    y, x = np.indices((height, width), dtype='f4')
    coverage = np.ones((height, width), dtype=bool)
    no_veto = np.zeros_like(coverage)
    output.mkdir(parents=True)
    mask_path = output / 'native-reveal-veto.r8'
    union_path = output / 'fb-forbidden.r8'
    output_path = output / 'grass-output.rgba16f'
    stats = []
    with mask_path.open('xb') as native_stream, union_path.open('xb') as union_stream, output_path.open('xb') as image_stream:
        for index, source in enumerate(sources):
            native = no_veto
            valid = no_veto
            if index >= 2:
                evidence = visibility(guides[index], guides[index-1], source, sources[index-1], sources[index-2],
                                      x, y, None, coverage)
                native, valid = evidence.predicted_occlusion, evidence.valid
            final_picture = final[index].copy()
            final_picture[native] = fresh[index][native]
            prior_protected = fb[index] == 255
            union = prior_protected | native
            if not np.array_equal(final_picture[union].view('u2'), fresh[index][union].view('u2')):
                raise ValueError(f'invalid protected pixel in frame {index}')
            changed = np.any(final_picture.view('u2') != final[index].view('u2'), axis=-1)
            if (changed & ~native).any():
                raise ValueError(f'changed a pixel outside the veto in frame {index}')
            (native.astype('u1') * 255).tofile(native_stream)
            (union.astype('u1') * 255).tofile(union_stream)
            final_picture.tofile(image_stream)
            stats.append(dict(frame=index, validated_projection_sites=int(valid.sum()), native=int(native.sum()),
                              added_to_fb=int((native & ~prior_protected).sum()), changed=int(changed.sum())))
    for name in (*FIXTURE, 'fb-only.r8'):
        os.link(fb16 / name, output / name)
    os.link(output_path, output / 'stage-final.rgba16f')
    turn = stats[24:66]
    def totals(records):
        return {name: sum(record[name] for record in records) for name in stats[0] if name != 'frame'}
    receipt = {'synthetic_only': True, 'no_runtime_authorization': True, 'not_closed_loop': True,
               'guide': {'file': str(guide_path.resolve()), 'sha256': GUIDE_SHA, 'grid': [320, 180],
                         'depth_crop_xy': [3, 5], 'motion_crop_xy': [7, 3], 'reverse_device_z': True,
                         'mv_scale': [-.75, 1.25], 'depth_format': 'f32', 'motion_format': 'fp16x2',
                         'coverage': 'explicit no-composited-HUD synthetic fixture assumption only',
                         'source_and_phase': 'adjacent Evaluate/source, same stream/queue/generation/crops/scale and matched prior jitter',
                         'criterion': 'current and native-reprojected prior inverse-depth taps valid, cohesive ratio <= 1.15; all prior taps closer > 1.35 times nearest current tap'},
               'uses_full_resolution_ideal_motion_or_labels': False,
               'fb16': {'file': str((fb16 / 'stage-final.rgba16f').resolve()), 'sha256': BASELINE_SHA,
                        'mask_sha256': BASELINE_MASK_SHA},
               'veto': {'file': mask_path.name, 'format': 'R8_UNORM', 'shape_frames_rows_columns': list(shape[:-1]),
                        'packing': 'tightly packed frame-major, row-major', 'sha256': digest(mask_path),
                        'semantics': '255 force bit-exact fresh and forbid bucket evidence; 0 no extra veto, not authorization'},
               'fb_union_sha256': digest(union_path), 'output_sha256': digest(output_path),
               'all': totals(stats), 'turn': totals(turn), 'per_frame': stats}
    (output / 'provenance.json').write_text(json.dumps(receipt, indent=2, allow_nan=False) + '\n')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('fb16', 'native_guide', 'output'):
        parser.add_argument(name, type=Path)
    parser.add_argument('--assume-synthetic-scene-coverage', action='store_true')
    args = parser.parse_args()
    overlay(args.fb16, args.native_guide, args.output, args.assume_synthetic_scene_coverage)


if __name__ == '__main__':
    main()
