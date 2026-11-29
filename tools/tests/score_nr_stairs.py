import argparse
import csv
import hashlib
import json
import math
import re
import struct
from collections import Counter, defaultdict
from pathlib import Path


WIDTH, HEIGHT = 35, 21
PIXELS = WIDTH * HEIGHT
PIXEL = struct.Struct('<4e')
STRONG_STAIR_EDGE = .065
COHORTS = ('seed', 'outside', 'border', 'invalid_guide', 'actor_contour', 'actor_reveal', 'actor_cover',
           'actor_interior', 'stair_edge', 'tile_seam', 'light_up', 'light_down', 'raw_detail_change',
           'alias_neighbour', 'surface_detail', 'surface')
INPUTS = ('frames.csv', 'raw.rgba16f', 'fresh.rgba16f', 'target.rgba16f', 'guide.rgba16f', 'truth.u8')
BASELINE = '10359A561706C288EF0612564DA05FDC8B6BF57F5B344CDE44FA6ADCA505F5FE'


def require(condition, message):
    if not condition:
        raise ValueError(message)


def sha(data):
    return hashlib.sha256(data).hexdigest().upper()


def shader_identity(root, dll=None, cso=None):
    header = root / 'shaders/dlssnr/precompile/nr_genshin_endpoint.h'
    match = re.search(r'\bnr_genshin_endpoint\s*\[\s*\][^\{]*\{([^}]+)\}', header.read_text())
    require(match is not None, f'embedded Genshin endpoint not found: {header}')
    blob = bytes(int(token.strip(), 0) for token in match[1].split(',') if token.strip())
    require(blob.startswith(b'DXBC'), f'not an embedded DXIL container: {header}')
    identities = {'header_sha256': sha(header.read_bytes()), 'endpoint_dxil_sha256': sha(blob)}
    for path in ('shaders/dlssnr/DlssNr_PresentFb16.h', 'shaders/dlssnr/DlssNr_DetailReuseConstants.h',
                 'dlssnr/NrRejectionTuning.h', 'runtime/tests/NrPresentFb16WarpTests.cpp'):
        identities[path] = sha((root / path).read_bytes())
    if dll is not None:
        image = dll.read_bytes()
        identities['dll_sha256'] = sha(image)
        require(identities['dll_sha256'] == BASELINE, f'wrong complete baseline DLL: {dll}')
        require(blob in image, f'endpoint DXIL is not embedded in baseline: {dll}')
    if cso is not None:
        require(blob == cso.read_bytes(), f'endpoint DXIL is not identical to frozen CSO: {cso}')
    return identities


def linear(value):
    require(math.isfinite(value) and 0 <= value <= 1, f'bad SDR component {value}')
    return value / 12.92 if value <= .04045 else ((value + .055) / 1.055) ** 2.4


def luma(data):
    return [sum(linear(channel) * weight for channel, weight in zip(pixel, (.2126, .7152, .0722)))
            for pixel in PIXEL.iter_unpack(data)]


def interpolate(values, index, guide):
    motion_x, motion_y, _, _ = guide
    hit_x = index % WIDTH + motion_x
    hit_y = index // WIDTH + motion_y
    require(0 <= hit_x <= WIDTH - 1 and 0 <= hit_y <= HEIGHT - 1, 'temporal endpoint outside')
    left, top = math.floor(hit_x), math.floor(hit_y)
    right, bottom = min(left + 1, WIDTH - 1), min(top + 1, HEIGHT - 1)
    phase_x, phase_y = hit_x - left, hit_y - top
    return ((values[top * WIDTH + left] * (1 - phase_x) + values[top * WIDTH + right] * phase_x) * (1 - phase_y)
            + (values[bottom * WIDTH + left] * (1 - phase_x) + values[bottom * WIDTH + right] * phase_x) * phase_y)


def read_replay(directory):
    files = {name: (directory / name).read_bytes() for name in (*INPUTS, 'fused.rgba16f')}
    frames = list(csv.DictReader(files['frames.csv'].decode('utf-8').splitlines()))
    require(frames, 'empty replay')
    schedules = Counter((frame['case'], frame['schedule']) for frame in frames)
    require(sum(count for (_, schedule), count in schedules.items() if schedule == 'no_model') == 1,
            'missing no-model control')
    require(sum(count for (_, schedule), count in schedules.items() if schedule == 'not_scheduled') == 1,
            'missing no-dispatch control')
    require(sum(frame['reset'] == 'hard_cut' for frame in frames) == 1, 'missing hard-cut seed')
    raw_index = fresh_index = fused_index = 0
    prev = None
    for frame in frames:
        same_case = prev and frame['case'] == prev['case']
        require(int(frame['frame']) == (int(prev['frame']) + 1 if same_case else 0), 'frame sequence mismatch')
        recorded = frame['schedule'] == 'recorded'
        has_model = frame['schedule'] != 'no_model'
        require(frame['raw_index'] == str(raw_index), 'raw stream offset mismatch')
        require(frame['fresh_index'] == (str(fresh_index) if has_model else ''), 'fabricated/missing model output')
        require(frame['fused_index'] == (str(fused_index) if recorded else ''), 'fabricated/missing dispatch output')
        reset = ('' if not recorded else 'first_frame' if not same_case else
                 'hard_cut' if frame['case'] == 'stairs_gaps' and frame['frame'] == '23' else
                 {'no_model': 'no_model_gap', 'not_scheduled': 'no_dispatch_gap'}.get(prev['schedule'], ''))
        require(frame['reset'] == reset and frame['history'] == str(int(recorded and not reset)),
                'history linked across a gap')
        raw_index += 1
        fresh_index += has_model
        fused_index += recorded
        prev = frame
    counts = {'raw': raw_index, 'fresh': fresh_index, 'target': fresh_index, 'guide': fused_index, 'fused': fused_index}
    for stage, count in counts.items():
        require(len(files[f'{stage}.rgba16f']) == count * PIXELS * PIXEL.size, f'incomplete {stage} stream')
    require(len(files['truth.u8']) == fused_index * PIXELS * 2, 'incomplete truth stream')
    return frames, files


def subset(data, index, stride):
    start = int(index) * PIXELS * stride
    return data[start:start + PIXELS * stride]


def rms(values):
    return math.sqrt(sum(value * value for value in values) / len(values))


def percentile95(values):
    return sorted(values)[math.ceil(len(values) * .95) - 1]


def raw_footprint_delta(values, index):
    row, col = divmod(index, WIDTH)
    neighbours = (max(row - 1, 0) * WIDTH + col, row * WIDTH + max(col - 1, 0),
                  row * WIDTH + min(col + 1, WIDTH - 1), min(row + 1, HEIGHT - 1) * WIDTH + col)
    return max(abs(values[index] - values[tap]) for tap in neighbours)


def score(baseline, candidate_a, candidate_b, output):
    frames, baseline_files = read_replay(baseline)
    variants = {'baseline': baseline_files}
    require((candidate_a is None) == (candidate_b is None), 'candidate requires both A and B')
    if candidate_a is not None:
        _, candidate_a_files = read_replay(candidate_a)
        _, candidate_b_files = read_replay(candidate_b)
        for name in INPUTS:
            require(baseline_files[name] == candidate_a_files[name] == candidate_b_files[name], f'A/B input differs: {name}')
        require(baseline_files['fused.rgba16f'] == candidate_a_files['fused.rgba16f'], 'candidate A differs from frozen output')
        variants['candidate_b'] = candidate_b_files

    cohorts = defaultdict(lambda: defaultdict(list))
    paired = defaultdict(lambda: defaultdict(list))
    stair_edges = defaultdict(lambda: defaultdict(list))
    counterexamples = {}
    counts = Counter()
    previous = None
    for frame in frames:
        case = frame['case']
        phase = 'moving' if frame['moving'] == '1' else 'still'
        if frame['schedule'] != 'recorded':
            previous = None
            continue
        raw = subset(baseline_files['raw.rgba16f'], frame['raw_index'], PIXEL.size)
        fresh = subset(baseline_files['fresh.rgba16f'], frame['fresh_index'], PIXEL.size)
        target = luma(subset(baseline_files['target.rgba16f'], frame['fresh_index'], PIXEL.size))
        guide = list(PIXEL.iter_unpack(subset(baseline_files['guide.rgba16f'], frame['fused_index'], PIXEL.size)))
        truth = subset(baseline_files['truth.u8'], frame['fused_index'], 2)
        outputs = {name: subset(files['fused.rgba16f'], frame['fused_index'], PIXEL.size)
                   for name, files in variants.items()}
        pictures = {'raw': luma(raw), 'fresh': luma(fresh), **{name: luma(data) for name, data in outputs.items()}}
        errors = {name: [observed - expected for observed, expected in zip(values, target)]
                  for name, values in pictures.items()}

        for index in range(PIXELS):
            label = COHORTS[truth[index]]
            history = frame['history'] == '1'
            temporal = bool(truth[PIXELS + index])
            require(history == (label != 'seed'), 'mislabeled seed/active history')
            require(not temporal or (previous and history and label not in COHORTS[:7]), 'invalid temporal cohort')
            pixels = slice(index * PIXEL.size, (index + 1) * PIXEL.size)
            before = fresh[pixels]
            for name, data in outputs.items():
                after = data[pixels]
                require(after[-2:] == before[-2:], f'{name} changed fresh alpha in {case}/{label}')
                require(label not in ('seed', 'outside', 'invalid_guide') or after == before,
                        f'{name} changed required passthrough in {case}/{label}')
                stats = cohorts[(name, case, phase, label)]
                stats['changed'].append(after != before)
                for stage in ('raw', 'fresh', name):
                    err = errors[stage][index]
                    stats[f'{stage}_error'].append(err)
                    if temporal:
                        stats[f'{stage}_jitter'].append(err - interpolate(previous[stage], index, guide[index]))
                    if label == 'alias_neighbour' and index % WIDTH < WIDTH - 1 and truth[index + 1] >= COHORTS.index('tile_seam'):
                        stats[f'{stage}_gradient_error'].append(errors[stage][index + 1] - err)
                stats['added_abs_error'].append(abs(errors[name][index]) - abs(errors['fresh'][index]))
                stats['correction'].append(pictures[name][index] - pictures['fresh'][index])
            if candidate_b is not None:
                pair = paired[(case, phase, label)]
                different = outputs['candidate_b'][pixels] != outputs['baseline'][pixels]
                delta_error = abs(errors['candidate_b'][index]) - abs(errors['baseline'][index])
                pair['different'].append(different)
                pair['delta_abs_error'].append(delta_error)
                if label == 'stair_edge':
                    stratum = 'strong_raw' if raw_footprint_delta(pictures['raw'], index) >= STRONG_STAIR_EDGE else 'weak_raw'
                    edges = stair_edges[(case, phase, stratum)]
                    edges['different'].append(different)
                    for stage in pictures:
                        edges[stage].append(errors[stage][index])
                key = (case, phase, label)
                if delta_error > 0 and (key not in counterexamples or delta_error > counterexamples[key]['added_abs_error']):
                    row, column = divmod(index, WIDTH)
                    counterexamples[key] = dict(case=case, phase=phase, cohort=label, frame=int(frame['frame']),
                                                x=column, y=row, added_abs_error=delta_error,
                                                raw_cross_delta=raw_footprint_delta(pictures['raw'], index),
                                                guide_x=guide[index][0], guide_y=guide[index][1], target_y=target[index],
                                                **{f'{stage}_y': picture[index] for stage, picture in pictures.items()})
            counts[label] += 1
        previous = errors

    require(all(counts[label] for label in COHORTS), f'empty truth cohort: {counts}')
    require(any(sum(stats['changed']) for (name, _, _, label), stats in cohorts.items()
                if name == 'baseline' and label in ('stair_edge', 'tile_seam', 'surface_detail')),
            'baseline positive control never changed any tracked texture/geometry')

    rows = []
    for (name, case, phase, label), stats in sorted(cohorts.items()):
        count = len(stats['changed'])
        row = dict(variant=name, case=case, phase=phase, cohort=label, samples=count,
                   changed=sum(stats['changed']), temporal_samples=len(stats['fresh_jitter']))
        for stage, title in (('raw', 'raw'), ('fresh', 'fresh'), (name, 'fused')):
            row[f'{title}_error_rmse'] = rms(stats[f'{stage}_error'])
            row[f'{title}_temporal_rms'] = rms(stats[f'{stage}_jitter']) if stats[f'{stage}_jitter'] else ''
            row[f'{title}_gradient_error_rms'] = rms(stats[f'{stage}_gradient_error']) if stats[f'{stage}_gradient_error'] else ''
        row['max_abs_correction'] = max(map(abs, stats['correction']))
        row['mean_signed_correction'] = sum(stats['correction']) / count
        row['p95_added_abs_error'] = percentile95(stats['added_abs_error'])
        row['max_added_abs_error'] = max(stats['added_abs_error'])
        row['worse_than_fresh_gt_001'] = sum(value > .001 for value in stats['added_abs_error'])
        rows.append(row)
    write_csv(output / 'cohorts.csv', rows)
    if paired:
        write_csv(output / 'paired.csv', [dict(case=case, phase=phase, cohort=label, samples=len(stats['different']),
                                               pixels_changed=sum(stats['different']),
                                               max_candidate_added_abs_error=max(stats['delta_abs_error']),
                                               p95_candidate_added_abs_error=percentile95(stats['delta_abs_error']),
                                               candidate_worse_gt_001=sum(value > .001 for value in stats['delta_abs_error']))
                                          for (case, phase, label), stats in sorted(paired.items())])
    if stair_edges:
        write_csv(output / 'stair_edges.csv', [dict(case=case, phase=phase, edge=stratum, samples=len(stats['different']),
                                                     pixels_changed=sum(stats['different']),
                                                     **{f'{stage}_error_rmse': rms(stats[stage]) for stage in ('raw', 'fresh', *variants)})
                                               for (case, phase, stratum), stats in sorted(stair_edges.items())])
    if counterexamples:
        write_csv(output / 'counterexamples.csv', sorted(counterexamples.values(), key=lambda item: -item['added_abs_error']))
    schedule = [dict(case=case, schedule=status, frames=count)
                for (case, status), count in sorted(Counter((frame['case'], frame['schedule']) for frame in frames).items())]
    write_csv(output / 'schedule.csv', schedule)
    receipt = {'frames': len(frames), 'cohort_samples': dict(counts),
               'inputs': {name: sha(baseline_files[name]) for name in INPUTS},
               'fused': {name: sha(data['fused.rgba16f']) for name, data in variants.items()},
               'candidate_a_matches_frozen': None if candidate_a is None else True,
               'strong_stair_edge_linear_luma_threshold': STRONG_STAIR_EDGE,
               'variant_status': ('baseline_only' if candidate_b is None else 'paired_identical_output'
                                  if sum(sum(values['different']) for values in paired.values()) == 0 else 'paired_changed')}
    (output / 'score.json').write_text(json.dumps(receipt, indent=2) + '\n', encoding='utf-8')
    print(f"{receipt['variant_status']}: {len(frames)} frames, {sum(counts.values())} scored pixels")


def write_csv(path, rows):
    with path.open('w', newline='', encoding='utf-8') as stream:
        writer = csv.DictWriter(stream, fieldnames=list(rows[0]))
        writer.writeheader()
        writer.writerows(rows)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest='command', required=True)
    identify = commands.add_parser('identify')
    identify.add_argument('source', type=Path)
    identify.add_argument('--dll', type=Path)
    identify.add_argument('--cso', type=Path)
    measure = commands.add_parser('score')
    measure.add_argument('baseline', type=Path)
    measure.add_argument('output', type=Path)
    measure.add_argument('--candidate-a', type=Path)
    measure.add_argument('--candidate-b', type=Path)
    args = parser.parse_args()
    if args.command == 'identify':
        print(json.dumps(shader_identity(args.source, args.dll, args.cso), indent=2))
    else:
        score(args.baseline, args.candidate_a, args.candidate_b, args.output)


if __name__ == '__main__':
    main()
