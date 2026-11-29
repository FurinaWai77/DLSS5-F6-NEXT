"""Score one closed-loop FP16 result on the pinned Genshin-style 90-frame sequence."""

import argparse
import hashlib
import json
import math
from pathlib import Path

from measure_nr_turn import measure


FIXTURE = {
    'grass-input.bin': 'ffc95d6d5ced6defc3a71397c7b73f5e52ddfe7cde0faceea3a3682f42b861ed',
    'stage-original.rgba16f': 'aabfb6e38c6d431f088bda4bf7e8049b4cb6bb04732e4bb311de180191cb14d4',
    'stage-fresh.rgba16f': 'eb4adb9040840fa5efd5d72b75d817c099034841d6ca5cbcfc4d455c860ff8cd',
    'stage-frames.csv': '9aedced0fa8a53014ec208a54185387018517774b4b250ac7aafa44e7559043b',
}
GRASS_BASELINE_SHA = 'dd190d08dddbb2640968407eec7db2362d7958fdec4ddc6684cae9e5e910ba88'
CONTOUR_POPULATION = (49080, 40725, 29907, 18835)
TURN_BUCKET_MAX = .0048
CONTOUR_RMS_MAX = .0012
CONTOUR_COMPONENT_MAX = 10
FIRST_STOP_FRAME = 66


def quality_gate(turn):
    picture = turn['picture']
    look = picture['fresh_edit_mean']
    values = {
        'final_leaf_rms': (picture['output_leaf_rms'], .01045),
        'screen_mean_delta_rms': (picture['output_screen_rms'], .001185),
        'actor_reveal_rms': (turn['actor_to_ground']['rms'], .000927),
        'relative_look_drift': (abs(turn['far_signed_mean'] - look)/abs(look) if look else None, .05),
    }
    checks = {name: {'actual': value, 'maximum': maximum,
                     'passed': value is not None and math.isfinite(value) and 0 <= value <= maximum}
              for name, (value, maximum) in values.items()}
    if picture['leaf_samples'] != 369108 or turn['actor_to_ground']['samples'] != 49080:
        raise ValueError('unexpected turn sample population')
    return checks


def grass_gate(result, baseline):
    legacy = quality_gate(result['turn'])
    checks = {'relative_look_drift': legacy['relative_look_drift']}

    def compare(key, value, limit):
        checks[key] = dict(actual=value, maximum=limit,
                           passed=math.isfinite(value) and math.isfinite(limit) and 0 <= value <= limit + 1e-9)

    for case in (result, baseline):
        contour = case['actor_contour']
        if (contour['reveal'], contour['matched'], contour['near_boundary'],
                contour['mirrored']['matched']) != CONTOUR_POPULATION:
            raise ValueError('unexpected actor contour control population')
    for band in ('all', 'boundary'):
        for metric in ('bright_rms', 'dark_rms', 'bright_p99', 'dark_p99', 'chroma_rms', 'chroma_p99'):
            compare(f'actor_contour/{band}/{metric}', result['actor_contour'][band][metric],
                    baseline['actor_contour'][band][metric])
    paired = result['actor_contour']['mirrored']
    for metric in ('rms_y', 'p99_abs_y', 'chroma_rms', 'chroma_p99'):
        compare(f'actor_contour/mirrored/{metric}', paired['reveal'][metric], paired['still_grass'][metric])
    for size in ('16', '32'):
        for phase in ('stopped_before', 'turn', 'stopped_after'):
            actual = result['grass_light'][size][phase]
            reference = baseline['grass_light'][size][phase]
            for name in ('brightness_step', 'step_beyond_raw', 'shade_bias_from_fresh', 'light_bias_from_fresh', 'contrast_error'):
                if actual[name]['count'] != reference[name]['count'] or not actual[name]['count']:
                    raise ValueError('different or empty grass patch populations')
                for metric in ('rms', 'p95_abs'):
                    value = actual[name][metric]
                    limit = reference[name][metric]
                    if name in ('brightness_step', 'step_beyond_raw'):
                        control = 'fresh_step' if name == 'brightness_step' else 'fresh_step_beyond_raw'
                        limit = min(limit, reference[control][metric])
                    compare(f'{size}/{phase}/{name}/{metric}', value, limit)
    return checks


def present_bucket_gate(result, baseline, fresh, output_sha256):
    from nr_actor_contour import CONTOUR_COMPONENT_THRESHOLD_Y

    checks = {}

    def record(key, actual, maximum, strict=False, **limits):
        valid = all(value is not None and math.isfinite(value) and value >= 0 for value in (actual, maximum))
        passed = valid and (actual < maximum if strict else actual <= maximum)
        checks[key] = dict(actual=actual, maximum=maximum, strict=strict, passed=passed, **limits)

    for case in (result, baseline):
        contour = case['actor_contour']
        population = contour['reveal'], contour['matched'], contour['near_boundary'], contour['mirrored']['matched']
        if (population != CONTOUR_POPULATION or contour['all']['samples'] != CONTOUR_POPULATION[1]
                or contour['boundary']['samples'] != CONTOUR_POPULATION[2]
                or any(contour['mirrored'][band]['samples'] != CONTOUR_POPULATION[3] for band in ('reveal', 'still_grass'))
                or contour['component_threshold_y'] != CONTOUR_COMPONENT_THRESHOLD_Y):
            raise ValueError('unexpected actor contour population or threshold')
    contour = result['actor_contour']
    record('actor_contour/all/rms_y', contour['all']['rms_y'], CONTOUR_RMS_MAX)
    for sign in ('bright', 'dark'):
        component = f'largest_{sign}_component'
        record(f'actor_contour/{component}', contour[component], CONTOUR_COMPONENT_MAX)

    turn = result['turn']
    look = turn['picture']['fresh_edit_mean']
    record('relative_look_drift', abs(turn['far_signed_mean'] - look) / abs(look) if look else None, .05)
    distinct = output_sha256 not in (FIXTURE['stage-fresh.rgba16f'], FIXTURE['stage-original.rgba16f'])
    checks['not_raw_or_fresh'] = dict(actual=output_sha256, passed=distinct)

    actual_turn = result['grass_light']['16']['turn']['brightness_step']['rms']
    baseline_turn = baseline['grass_light']['16']['turn']['brightness_step']['rms']
    record('16/turn/brightness_step/rms', actual_turn, min(TURN_BUCKET_MAX, baseline_turn), strict=True,
           absolute_cap=TURN_BUCKET_MAX, production=baseline_turn)
    for size in ('16', '32'):
        for phase in ('stopped_before', 'turn', 'stopped_after'):
            actual, reference, control = (case['grass_light'][size][phase] for case in (result, baseline, fresh))
            steps, reference_steps, fresh_steps = (case['frame_steps'] for case in (actual, reference, control))
            populations = [tuple((row['frame'], row['patches']) for row in rows)
                           for rows in (steps, reference_steps, fresh_steps)]
            if not populations[0] or any(population != populations[0] for population in populations[1:]):
                raise ValueError('different or empty grass frame populations')
            for name in ('brightness_step', 'shade_bias_from_fresh', 'light_bias_from_fresh', 'contrast_error'):
                if actual[name]['count'] <= 0 or not actual[name]['count'] == reference[name]['count'] == control[name]['count']:
                    raise ValueError('different or empty grass patch populations')

            if phase != 'turn':
                for name in ('shade_bias_from_fresh', 'light_bias_from_fresh', 'contrast_error'):
                    for metric in ('rms', 'p95_abs'):
                        record(f'{size}/{phase}/{name}/{metric}', actual[name][metric], reference[name][metric])
            if phase == 'stopped_before':
                record(f'{size}/{phase}/brightness_step/rms', actual['brightness_step']['rms'],
                       min(reference['brightness_step']['rms'], control['brightness_step']['rms']))
            if phase == 'stopped_after':
                if populations[0][0][0] != FIRST_STOP_FRAME:
                    raise ValueError('missing pinned first stop frame')
                reference_peak = max(row['rms'] for row in reference_steps)
                fresh_peak = max(row['rms'] for row in fresh_steps)
                reference_first, fresh_first = reference_steps[0]['rms'], fresh_steps[0]['rms']
                record(f'{size}/{phase}/peak_frame/rms', max(row['rms'] for row in steps),
                       min(reference_peak, fresh_peak), production=reference_peak, fresh=fresh_peak)
                record(f'{size}/{phase}/first_frame/rms', steps[0]['rms'],
                       min(reference_first, fresh_first), production=reference_first, fresh=fresh_first,
                       frame=FIRST_STOP_FRAME)
    return checks


def file_digest(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def verify_file(path, expected):
    if file_digest(path) != expected:
        raise ValueError(f'{path} does not match the archived fixture')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('scene', 'labelled', 'case'):
        parser.add_argument(name, type=Path)
    parser.add_argument('--fresh-blend-bound', action='store_true',
                        help='also measure the noncausal leaf RMS floor for this fixed picture blended with fresh')
    parser.add_argument('--grass-light', action='store_true',
                        help='also report patch luminance flicker and tone for stationary and turning grass')
    baseline_mode = parser.add_mutually_exclusive_group()
    baseline_mode.add_argument('--grass-light-baseline', type=Path, metavar='CASE',
                               help='use the historical pinned-production regional diagnostics as the exit gate')
    baseline_mode.add_argument('--present-bucket-baseline', type=Path, metavar='CASE',
                               help='use the pinned-production present bucket and actor contour acceptance gate')
    args = parser.parse_args()
    inputs = {args.case / name: expected for name, expected in FIXTURE.items()}
    inputs[args.labelled / 'surface-ids.u32'] = 'a65ed558b7fd144372e92d91c65368cdd9842af9652b80bc564cbe7bd0def620'
    inputs[args.scene / 'scene.json'] = 'e3cde976e2dab7b4cf8a62b144290d8289b41ac42c83f66a64304e1a68fa7db1'
    for path, expected in inputs.items():
        verify_file(path, expected)
    reference = args.present_bucket_baseline or args.grass_light_baseline
    if reference:
        for name, expected in FIXTURE.items():
            verify_file(reference / name, expected)
        verify_file(reference / 'grass-output.rgba16f', GRASS_BASELINE_SHA)
    result = measure(args.scene, args.labelled, args.case, ground_regions=True, picture_metrics=True,
                     fresh_blend_bound=args.fresh_blend_bound, grass_light=args.grass_light or bool(reference))
    checks = quality_gate(result['turn'])
    passed = all(check['passed'] for check in checks.values())
    report = {'offline_pixel_gate': passed, 'checks': checks, 'measurements': result}
    if reference:
        baseline = measure(args.scene, args.labelled, reference, picture_metrics=True, grass_light=True)
        regional = grass_gate(result, baseline)
        passed = all(check['passed'] for check in regional.values())
        report.update(grass_light_gate=passed, grass_light_checks=regional, exit_gate='grass_light_gate',
                      grass_light_baseline_sha256=GRASS_BASELINE_SHA)
    if args.present_bucket_baseline:
        fresh = measure(args.scene, args.labelled, reference, unfiltered=True, picture_metrics=True, grass_light=True)
        output_sha256 = file_digest(args.case / 'grass-output.rgba16f')
        bucket = present_bucket_gate(result, baseline, fresh, output_sha256)
        passed = all(check['passed'] for check in bucket.values())
        report.update(present_bucket_gate=passed, present_bucket_checks=bucket, exit_gate='present_bucket_gate',
                      present_bucket_baseline_sha256=GRASS_BASELINE_SHA, output_sha256=output_sha256)
    print(json.dumps(report, allow_nan=False, indent=2))
    return 0 if passed else 1


if __name__ == '__main__':
    raise SystemExit(main())
