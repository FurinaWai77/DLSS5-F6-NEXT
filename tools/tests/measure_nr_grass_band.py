"""Measure a frozen grass light edge on screenshot-projected motion replays."""

import argparse
import hashlib
import json
from pathlib import Path

import numpy as np

from render_nr_photo_native import CENTRE_X, CENTRE_Y, CROP, FOCAL, normal, project, yaw_matrix


ROUTES = ('stationary', 'turn', 'forward', 'forward-turn')
SEGMENT_ROUTE = {'still': 'stationary', 'yaw': 'turn', 'forward': 'forward', 'forward-turn': 'forward-turn'}
LUMA = np.array((.2126, .7152, .0722))
COLOURS = {'raw': 'stage-original.rgba16f', 'prelook': 'stage-no-final-look.rgba16f',
           'fresh': 'stage-fresh.rgba16f'}
OFFSETS = np.arange(-8., 9.)
TANGENTS = np.array([-2., 0., 2.])


def require(condition, message):
    if not condition:
        raise ValueError(message)


def sha(path):
    with Path(path).open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def mapped(path, dtype, shape, checksum=None):
    path = Path(path)
    require(path.stat().st_size == np.prod(shape) * np.dtype(dtype).itemsize, f'wrong size: {path}')
    require(checksum is None or sha(path) == checksum, f'wrong digest: {path}')
    return np.memmap(path, dtype=dtype, mode='r', shape=shape)


def taps(shape, coordinates):
    height, width = shape[:2]
    col, row = coordinates[..., 0], coordinates[..., 1]
    inside = (col >= 0) & (col <= width - 1) & (row >= 0) & (row <= height - 1)
    col, row = col.clip(0, width - 1), row.clip(0, height - 1)
    left, top = np.floor(col).astype(int), np.floor(row).astype(int)
    right, bottom = np.ceil(col).astype(int), np.ceil(row).astype(int)
    return inside, (top, left), (top, right), (bottom, left), (bottom, right), col - left, row - top


def interpolate(array, coordinates):
    _, top_left, top_right, bottom_left, bottom_right, dx, dy = taps(array.shape, coordinates)
    if array.ndim == 3:
        dx, dy = dx[..., None], dy[..., None]
    return ((1. - dx) * array[top_left] + dx * array[top_right]) * (1. - dy) + (
        (1. - dx) * array[bottom_left] + dx * array[bottom_right]) * dy


def inside_mask(mask, coordinates):
    inside, *points, _, _ = taps(mask.shape, coordinates)
    return inside & np.logical_and.reduce([mask[point] for point in points])


def reference_probes(line):
    first, last = np.asarray(line, dtype='f8').reshape(2, 2)
    length = np.linalg.norm(last - first)
    require(length >= 4 and first[0] < last[0], 'band line must follow dark-to-bright edge from left to right')
    tangent = (last - first) / length
    toward_bright = np.array((tangent[1], -tangent[0]))
    anchors = first + np.arange(0, length + 1e-9, 4.)[:, None] * tangent
    return anchors[:, None, None] + OFFSETS[None, :, None, None] * toward_bright + TANGENTS[None, None, :, None] * tangent


def project_probes(probes, poses, plane, motions, masks):
    original = probes + CROP[:2]
    focal_coordinates = (original - (CENTRE_X, CENTRE_Y)) / FOCAL
    rays = np.concatenate((focal_coordinates, np.ones((*focal_coordinates.shape[:-1], 1))), axis=-1)
    world = rays / (rays @ plane)[..., None]
    coordinates = [np.stack(project((world - (0, 0, distance)) @ yaw_matrix(yaw).T), axis=-1) - CROP[:2]
                   for yaw, distance in poses]
    original_support = inside_mask(masks[0], probes).all(axis=(1, 2))
    valid = [original_support & inside_mask(mask, points).all(axis=(1, 2)) for mask, points in zip(masks, coordinates, strict=True)]
    closure = []
    for index, motion in enumerate(motions[1:], 1):
        points, previous = coordinates[index], coordinates[index - 1]
        error = np.linalg.norm(points + interpolate(motion, points) - previous, axis=-1)
        supported = valid[index] & valid[index - 1]
        closure.append(float(error[supported].max()) if supported.any() else None)
    require(all(value is None or value <= .02 for value in closure), 'analytic projection disagrees with original geometry MV')
    return coordinates, np.asarray(valid), closure


def linear_luma(rgb):
    rgb = np.asarray(rgb[..., :3], dtype='f8')
    linear = np.where(rgb <= .04045, rgb / 12.92, ((np.maximum(rgb, 0.) + .055) / 1.055) ** 2.4)
    return linear @ LUMA


def profiles(frames, coordinates):
    result = []
    for frame, probes in zip(frames, coordinates, strict=True):
        _, *points, dx, dy = taps(frame.shape, probes)
        values = [linear_luma(frame[point]) for point in points]
        top = values[0] * (1. - dx) + values[1] * dx
        bottom = values[2] * (1. - dx) + values[3] * dx
        result.append(((1. - dy) * top + dy * bottom).mean(axis=-1))
    values = np.asarray(result)
    require(np.isfinite(values).all(), 'nonfinite sampled luma')
    return values


def components(profile):
    bright, dark = profile[..., OFFSETS >= 4].mean(axis=-1), profile[..., OFFSETS <= -4].mean(axis=-1)
    smooth = (profile[..., :-2] + 2 * profile[..., 1:-1] + profile[..., 2:]) * .25
    gradient = np.diff(smooth, axis=-1)
    weights = np.maximum(gradient, 0.)
    mass = weights.sum(axis=-1)
    midpoint = (OFFSETS[1:-2] + OFFSETS[2:-1]) * .5
    position = np.where((bright > dark) & (mass > 0), (weights @ midpoint) / np.maximum(mass, 1e-15), np.nan)
    return dict(bright=bright, dark=dark, contrast=bright - dark, gradient=gradient, position=position)


def summaries(values):
    return {name: float(np.mean(data)) if data.size and np.isfinite(data).all() else None for name, data in values.items()}


def rms(values):
    return float(np.sqrt(np.mean(np.square(values)))) if values.size and np.isfinite(values).all() else None


def reduce_stages(stages, geometric, chosen_pairs):
    before = np.array([pair[0] for pair in chosen_pairs], dtype=int)
    after = np.array([pair[1] for pair in chosen_pairs], dtype=int)
    support = geometric[before] & geometric[after]
    for field in ('bright', 'dark', 'contrast', 'position'):
        require(stages['raw'][field].shape == geometric.shape, 'stages and geometry differ')
    raw = stages['raw']
    raw_gradient = raw['gradient'][after][support]
    energy = float(np.sum(raw_gradient ** 2))
    position_support = {stage: support & np.isfinite(metrics['position'][before]) & np.isfinite(metrics['position'][after])
                        for stage, metrics in stages.items()}
    common_position = np.logical_and.reduce(list(position_support.values()))
    results = {}
    for stage, metrics in stages.items():
        rows = {name: data[after][support] for name, data in metrics.items()}
        slopes = rows['gradient']
        absolute, excess = {}, {}
        for field, series in metrics.items():
            selected = common_position if field == 'position' else support
            stage_step = (series[after] - series[before])[selected]
            raw_step = (raw[field][after] - raw[field][before])[selected]
            absolute[field] = rms(stage_step)
            excess[field] = rms(stage_step - raw_step)
        results[stage] = dict(levelMean=summaries({name: rows[name] for name in ('bright', 'dark', 'contrast')}),
                              gradientRms=rms(slopes), gradientProjectionOnRaw=float(np.sum(slopes * raw_gradient)) / energy if energy else None,
                              positionUnavailableOnGeometry=int(support.sum() - position_support[stage].sum()),
                              positionOffsetFromRawRms=rms((metrics['position'][after] - raw['position'][after])[common_position]),
                              stepRms=absolute, stepBeyondRawRms=excess)
    return dict(pairs=chosen_pairs, geometricAnchorPairs=int(support.sum()), commonPositionPairs=int(common_position.sum()),
                rawGradientEnergy=energy, stages=results)


def classify_steps(poses, warmup):
    routes = {name: [] for name in ROUTES}
    for index, (yaw, forward) in enumerate(np.diff(poses, axis=0), 1):
        if index <= warmup:
            continue
        turn, walk = abs(yaw) > 1e-10, abs(forward) > 1e-10
        name = 'forward-turn' if turn and walk else 'turn' if turn else 'forward' if walk else 'stationary'
        routes[name].append((index - 1, index))
    return routes


def segment_steps(poses, segments, warmup):
    if not segments:
        return classify_steps(poses, warmup)
    all_routes = classify_steps(poses, 0)
    routes = {name: [] for name in ROUTES}
    previous_stop = 0
    for segment in segments:
        name = segment['name']
        start, stop = segment['frame_start'], segment['frame_stop']
        require(type(start) is type(stop) is int and previous_stop == start < stop <= len(poses),
                'segments do not partition frame sequence')
        previous_stop = stop
        if name == 'warmup':
            require(start == 0 and stop == warmup and segment['scored'] is False, 'bad warmup extent')
            continue
        route = SEGMENT_ROUTE.get(name)
        require(route in routes and start >= warmup and segment['scored'] is True, 'bad declared scored segment')
        pairs = list(zip(range(start, stop - 1), range(start + 1, stop)))
        require(all(pair in all_routes[route] for pair in pairs), 'segment motion contradicts declared route')
        routes[route].extend(pairs)
    require(previous_stop == len(poses), 'segments do not reach last frame')
    return routes


def analyze(scene_dir, receipt_path, replays, line, warmup=None):
    scene_path = scene_dir / 'scene.json'
    scene = json.loads(scene_path.read_bytes())
    length, height, width = (scene[key] for key in ('frames', 'height', 'width'))
    receipt = json.loads(receipt_path.read_bytes())
    shape = (length, height, width)
    require(tuple(receipt[key] for key in ('frames', 'height', 'width')) == shape, 'wrong stage shape')
    require(scene.get('source_scale') == 1 and scene.get('color_encoding') == 'sRGB' and
            scene.get('motion_encoding') == 'current to previous pixels, +x right, +y down', 'unsupported scene encoding')
    poses = np.asarray(scene['poses_yaw_deg_forward_m'], dtype='f8')
    require(poses.shape == (length, 2) and np.isfinite(poses).all() and np.all(poses[0] == 0.), 'invalid reference pose table')
    require(tuple(scene['native_crop_xyxy']) == CROP, 'wrong native crop')
    planes = [item for item in scene['planes_reference_local_polygons'] if item[0] == 'far_hillside']
    require(len(planes) == 1, 'missing far hillside plane')
    layout = np.dtype([('colour', '<f2', (height, width, 4)), ('depth', '<f4', (height, width)),
                       ('motion', '<f2', (height, width, 2))])
    inputs = mapped(scene_dir / scene['input'], layout, (length,), receipt['input_sha256'])
    mask_path = scene_dir / scene['far_grass_mask']
    mask = mapped(mask_path, 'u1', shape)
    require(np.logical_or(mask == 0, mask == 255).all(), 'bad far grass mask')
    coordinates, valid, closure = project_probes(reference_probes(line), poses, normal(*planes[0][1:3]), inputs['motion'], mask == 255)
    specs = {name: receipt['planes'][filename] for name, filename in COLOURS.items()}
    sequence = receipt['stage_sequence']
    require(sha(sequence['path']) == sequence['sha256'], 'stage sequence changed')
    sequence_rows = [tuple(map(int, line.split(','))) for line in Path(sequence['path']).read_text().splitlines()]
    require(len(sequence_rows) == length and all(len(row) == 3 and row[0] == index and row[1] == sequence_rows[0][1] + index
                                               for index, row in enumerate(sequence_rows)), 'stage sequence mismatch')
    stages = {name: components(profiles(mapped(spec['path'], '<f2', (*shape, 4), spec['sha256']), coordinates))
              for name, spec in specs.items()}
    dups = set(stages)
    replay_ids = {}
    for name, directory in replays:
        require(name not in dups, f'duplicate stage: {name}')
        dups.add(name)
        path = Path(directory)
        replay = json.loads((path / 'replay.json').read_bytes())
        require(replay['input_sha256'] == {'raw': specs['raw']['sha256'], 'fresh': specs['fresh']['sha256'],
                'scene': sha(scene_path)} and replay['model']['receipt_sha256'] == sha(receipt_path)
                and replay['size'] == [width, height] and replay['frames'] == length, 'replay input mismatch')
        stages[name] = components(profiles(mapped(path / 'corrected.rgba16f', '<f2', (*shape, 4), replay['corrected_sha256']), coordinates))
        replay_ids[name] = sha(path / 'replay.json')
    segments = scene.get('segments')
    if warmup is None:
        warmup = next((segment['frame_stop'] for segment in segments or () if segment['name'] == 'warmup'), 0)
    require(0 <= warmup < length, 'warmup out of range')
    routes = segment_steps(poses, segments, warmup)
    return dict(sceneSha256=sha(scene_path), sourceSha256=receipt['input_sha256'], modelReceiptSha256=sha(receipt_path),
                modelSha256=receipt['pin_sha256']['nvngx_dlssnr.dll'], modelSize=receipt['model_size'], look=receipt['look'],
                replayReceiptSha256=replay_ids, maskSha256=sha(mask_path), rawBandLineXY=line,
                offsets=OFFSETS.tolist(), tangentAveraging=TANGENTS.tolist(), warmupFrames=warmup,
                geometry='project fixed original probes using far-slope plane and camera poses; verify against scene MV, not output flow',
                validAnchorsByFrame=valid.sum(axis=1).tolist(), maxProjectionDisagreementByPair=closure,
                routes={route: reduce_stages(stages, valid, pairs) for route, pairs in routes.items()},
                byPair=[dict(route=route, **reduce_stages(stages, valid, [pair])) for route, pairs in routes.items() for pair in pairs])


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('scene', type=Path)
    parser.add_argument('model_receipt', type=Path)
    parser.add_argument('--replay', nargs=2, action='append', metavar=('LABEL', 'DIR'), default=[])
    parser.add_argument('--band-line', nargs=4, default=[298., 129., 370., 121.], type=float)
    parser.add_argument('--warmup', type=int)
    args = parser.parse_args()
    print(json.dumps(analyze(args.scene, args.model_receipt, args.replay, args.band_line, args.warmup), indent=2, allow_nan=False))
