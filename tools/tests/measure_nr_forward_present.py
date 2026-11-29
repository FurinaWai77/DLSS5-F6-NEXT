"""Report same-Evaluate SDR Present diagnostics for labelled forward and forward-turn meadow replays."""

import argparse
import hashlib
import json
from pathlib import Path

import numpy as np

from measure_nr_turn import check_picture_contract, luma
from nr_actor_contour import ActorContour
from nr_grass_light import GrassLight, distribution


FAR_DEPTH_MAX = .0125
RAW_EDGE_MIN = .01
ROUTES = ('forward', 'forward-turn')
TILE_SIZES = (16, 32)
TURN_KEYS = ('turn_start_degrees', 'turn_degrees_per_second', 'camera_yaw_radians')


def forward_route(spec):
    frames, height, width = (spec[key] for key in ('frames', 'height', 'width'))
    path = spec['path']
    if (path not in ROUTES or any(type(value) is not int for value in (frames, height, width)) or
            frames < 4 or min(width, height) < 1):
        raise ValueError('requires a directly labelled forward route, at least four frames and positive dimensions')
    actor = np.asarray(spec['actor_positions'], dtype='f8')
    pose = np.asarray(spec['view_projection'], dtype='f8')
    fps, speed = (float(spec[key]) for key in ('fps', 'forward_units_per_second'))
    if (actor.shape != (frames,) or pose.shape != (frames, 4, 4) or
            not np.isfinite(actor).all() or not np.isfinite(pose).all() or not np.isfinite([fps, speed]).all() or
            fps <= 0 or speed <= 0 or np.any(np.diff(actor) <= 0) or
            not np.allclose(np.diff(actor), speed / fps, rtol=1e-6, atol=1e-8)):
        raise ValueError('requires continuous forward actor translation')

    planes = pose[:, [0, 1, 3], :3]
    lengths = np.linalg.norm(planes, axis=2, keepdims=True)
    if np.any(lengths < .01) or np.any(np.linalg.matrix_rank(pose) != 4):
        raise ValueError('invalid perspective camera matrices')
    try:
        centre = np.linalg.solve(planes, -pose[:, [0, 1, 3], 3, None])[..., 0]
    except np.linalg.LinAlgError as error:
        raise ValueError('camera centre cannot be recovered from the projection') from error
    actual_basis = planes / lengths
    relative = centre.copy()
    relative[:, 2] -= actor
    if path == 'forward-turn':
        if not all(key in spec for key in (*TURN_KEYS, 'orbit_radius')):
            raise ValueError('forward-turn requires the recorded continuous yaw sweep')
        start, rate, radius = (float(spec[key]) for key in ('turn_start_degrees', 'turn_degrees_per_second', 'orbit_radius'))
        yaw = np.asarray(spec['camera_yaw_radians'], dtype='f8')
        if (yaw.shape != (frames,) or not np.isfinite(yaw).all() or not np.isfinite([start, rate, radius]).all() or
                not 2e-6 < abs(np.radians(rate / fps)) < np.pi or radius <= 0 or
                not np.allclose(yaw, np.radians(start + np.arange(frames) * rate / fps), rtol=0, atol=1e-8)):
            raise ValueError('forward-turn requires the recorded continuous yaw sweep')
    else:
        if any(key in spec for key in TURN_KEYS):
            raise ValueError('fixed-heading forward route cannot declare a turn')
        yaw, radius = np.zeros(frames), -relative[0, 2]
    sine, cosine = np.sin(yaw), np.cos(yaw)
    pitch = actual_basis[0, 2, 1]
    horizontal = np.sqrt(max(0., 1. - pitch ** 2))
    heading = np.column_stack((-sine * horizontal, np.full(frames, pitch), cosine * horizontal))
    right = np.column_stack((cosine, np.zeros(frames), sine))
    expected_basis = np.stack((right, np.cross(heading, right), heading), axis=1)
    expected_offset = np.column_stack((radius * sine, np.full(frames, relative[0, 1]), -radius * cosine))
    if (radius <= 0 or horizontal < .01 or not np.allclose(actual_basis, expected_basis, rtol=0, atol=2e-6) or
            not np.allclose(relative, expected_offset, rtol=0, atol=2e-5)):
        raise ValueError(f'{path} camera heading and follow do not match the actor and recorded route')
    return (frames, height, width), float(actor[-1] - actor[0])


def exact_map(path, dtype, shape):
    size = int(np.prod(shape, dtype='int64')) * np.dtype(dtype).itemsize
    if path.stat().st_size != size:
        raise ValueError(f'wrong byte size for {path}: expected {size}')
    return np.memmap(path, dtype, 'r', shape=shape)


def verify_stage_sequence(path, frames):
    digest = hashlib.sha256()
    with path.open('rb') as stream:
        first_ordinal = None
        for index in range(frames):
            line = stream.readline(256)
            digest.update(line)
            try:
                frame, ordinal, generation = map(int, line.split(b','))
            except ValueError as error:
                raise ValueError('invalid same-Evaluate stage sequence') from error
            if first_ordinal is None:
                first_ordinal = ordinal
            if frame != index or ordinal < 0 or ordinal != first_ordinal + index or generation <= 0:
                raise ValueError('invalid same-Evaluate stage sequence')
        if stream.read(1):
            raise ValueError('extra same-Evaluate stage records')
    return digest.hexdigest()


class GrassEdgeDetail:
    """Sum same-frame adjacent gradient projections in linear SDR luminance."""

    def __init__(self):
        self.bands = {name: dict(samples=0, fresh_gradient_energy=0., cross_energy=0.) for name in ('near', 'far')}

    def frame(self, surface, depth, output, raw, fresh):
        for first, second in ((np.s_[:-1, :], np.s_[1:, :]), (np.s_[:, :-1], np.s_[:, 1:])):
            first_id, second_id = surface[first], surface[second]
            first_grass, second_grass = first_id >= 10000, second_id >= 10000
            eligible = ((first_id != second_id) & ((first_grass & (second_id == 1)) |
                        (second_grass & (first_id == 1)) | (first_grass & second_grass)))
            eligible &= np.abs(raw[first] - raw[second]) >= RAW_EDGE_MIN
            far = np.where(first_grass, depth[first], depth[second]) <= FAR_DEPTH_MAX
            for name, selected in (('near', eligible & ~far), ('far', eligible & far)):
                reference = (fresh[first][selected] - fresh[second][selected]).astype('f8')
                result = (output[first][selected] - output[second][selected]).astype('f8')
                band = self.bands[name]
                band['samples'] += reference.size
                band['fresh_gradient_energy'] += float(np.sum(reference * reference))
                band['cross_energy'] += float(np.sum(result * reference))

    def report(self):
        return {name: dict(samples=band['samples'], fresh_gradient_energy=band['fresh_gradient_energy'],
                           signed_projection=(band['cross_energy'] / band['fresh_gradient_energy']
                                              if band['fresh_gradient_energy'] else None))
                for name, band in self.bands.items()}


class DepthBand:
    def __init__(self, area, phase):
        self.phase = phase
        self.meters = {size: GrassLight(area, size) for size in TILE_SIZES}
        self.steps_from_fresh = {size: [] for size in TILE_SIZES}
        self.parallax = []

    def frame(self, index, grass, persistent, lights, prior, motion):
        for size, meter in self.meters.items():
            meter.frame(self.phase, index, grass, persistent, *lights, *prior)
            output, _, fresh = lights
            prior_output, _, prior_fresh = prior
            delta, = meter.means(persistent, ((output - fresh) - (prior_output - prior_fresh),))
            if delta.size:
                self.steps_from_fresh[size].append(delta)
        if index:
            speed = np.hypot(*motion[persistent].astype('f4').T)
            self.parallax.append(dict(frame=index, same_blade_samples=int(speed.size),
                                      mean_pixels=float(speed.mean(dtype='f8')) if speed.size else None))

    def report(self):
        count = sum(row['same_blade_samples'] for row in self.parallax)
        speed = sum(row['same_blade_samples'] * row['mean_pixels'] for row in self.parallax
                    if row['same_blade_samples'])
        patches = {}
        for size, meter in self.meters.items():
            stats = meter.report()[self.phase]
            for key in ('brightness_step', 'raw_step', 'fresh_step', 'step_beyond_raw', 'fresh_step_beyond_raw',
                        'bias_from_fresh', 'shade_bias_from_fresh', 'light_bias_from_fresh', 'contrast_error'):
                stats.setdefault(key, distribution([]))
            stats['step_beyond_fresh'] = distribution(self.steps_from_fresh[size])
            patches[str(size)] = stats
        return dict(parallax=dict(same_blade_samples=count, mean_pixels=speed / count if count else None,
                                  by_frame=self.parallax), patches=patches)


def measure(scene, case, expected_path=None):
    scene_json = (scene / 'scene.json').read_bytes()
    spec = json.loads(scene_json)
    path = spec['path']
    if expected_path is not None and path != expected_path:
        raise ValueError(f'expected {expected_path} scene, found {path}')
    shape, advance = forward_route(spec)
    frames, height, width = shape
    area = (height, width)
    source, case_input = (folder / 'grass-input.bin' for folder in (scene, case))
    if (source.is_symlink() or case_input.is_symlink() or source.resolve() == case_input.resolve() or
            not source.samefile(case_input)):
        raise ValueError('case must hard-link the given scene input')
    layout = np.dtype([('colour', '<f2', (*area, 4)), ('depth', '<f4', area), ('motion', '<f2', (*area, 2))])
    inputs = exact_map(source, layout, (frames,))
    labels = exact_map(scene / 'surface-ids.u32', '<u4', shape)
    sequence_sha = verify_stage_sequence(case / 'stage-frames.csv', frames)
    stage_paths = {'raw': 'stage-original.rgba16f', 'fresh': 'stage-fresh.rgba16f',
                   'final': 'stage-final.rgba16f', 'delivered': 'grass-output.rgba16f'}
    raw, fresh, final, delivered = (exact_map(case / name, '<f2', (*shape, 4)) for name in stage_paths.values())
    hashes = {name: hashlib.sha256() for name in ('source', 'surface_ids', 'raw', 'fresh', 'final')}
    bands = {name: DepthBand(area, path) for name in ('near', 'far')}
    edge_detail = GrassEdgeDetail()
    contour = ActorContour()
    rows, columns = np.indices(area, dtype='i4')
    empty = np.zeros(area, dtype=bool)
    no_edit = 0
    for index, frame in enumerate(inputs):
        surface, depth, motion = labels[index], frame['depth'], frame['motion']
        original_rgb, fresh_rgb, final_rgb = raw[index], fresh[index], final[index]
        if any(not np.isfinite(plane).all() for plane in (frame['colour'], depth, motion, original_rgb, fresh_rgb)):
            raise ValueError(f'nonfinite scene input or stage at frame {index}')
        if np.any(depth < 0) or np.any(depth > 1.00001) or not np.array_equal(depth == 0, surface == 0):
            raise ValueError(f'surface labels do not match scene depth at frame {index}')
        no_edit += check_picture_contract(original_rgb, fresh_rgb, final_rgb)
        if not np.array_equal(final_rgb.view('<u2'), delivered[index].view('<u2')):
            raise ValueError(f'captured final is not the frame delivered by the host at frame {index}')
        for name, buffer in zip(hashes, (inputs[index:index + 1], surface, original_rgb, fresh_rgb, final_rgb)):
            hashes[name].update(buffer)
        lights = tuple(luma(image) for image in (final_rgb, original_rgb, fresh_rgb))
        edge_detail.frame(surface, depth, *lights)
        grass = surface >= 10000
        far = depth <= FAR_DEPTH_MAX
        prior = lights
        same_blade = old_far = empty
        if index:
            old_x = np.rint(columns + motion[..., 0]).astype('i4')
            old_y = np.rint(rows + motion[..., 1]).astype('i4')
            inside = (old_x >= 0) & (old_x < width) & (old_y >= 0) & (old_y < height)
            projection = old_y.clip(0, height - 1), old_x.clip(0, width - 1)
            old_ids = previous_ids[projection]
            old_far = previous_far[projection]
            prior = tuple(image[projection] for image in previous_lights)
            same_blade = inside & grass & (old_ids == surface)
            contour.add(original_rgb, fresh_rgb, final_rgb, depth, grass, old_ids == 2, inside)
        for name, selection, previous in (('near', ~far, ~old_far), ('far', far, old_far)):
            bands[name].frame(index, grass & selection, same_blade & selection & previous, lights, prior, motion)
        previous_ids, previous_far, previous_lights = surface, far, lights

    regions = {name: band.report() for name, band in bands.items()}
    for name, detail in edge_detail.report().items():
        regions[name]['edge_detail'] = detail
    paired = [near['mean_pixels'] - far['mean_pixels']
              for near, far in zip(bands['near'].parallax, bands['far'].parallax)
              if near['same_blade_samples'] and far['same_blade_samples']]
    yaw = spec.get('camera_yaw_radians')
    return dict(scope='offline_synthetic_same_evaluate_sdr', visual_acceptance=None, hud_acceptance=None,
                route=dict(path=path, frames=frames, size=[width, height], actor_travel=advance,
                           fixed_heading_camera=path == 'forward', frozen_wind=spec.get('frozen_wind'),
                           camera_yaw_sweep_degrees=float(np.degrees(yaw[-1] - yaw[0])) if yaw is not None else 0.,
                           character_animation='rigid translation; no locomotion animation'),
                sha256={**{name: digest.hexdigest() for name, digest in hashes.items()},
                        'scene_json': hashlib.sha256(scene_json).hexdigest(), 'stage_sequence': sequence_sha},
                no_edit_samples=no_edit, far_reverse_depth_max=FAR_DEPTH_MAX, edge_detail_raw_gradient_min=RAW_EDGE_MIN,
                parallax_motion='scene reprojection; includes yaw or wind when enabled',
                grass=regions, near_minus_far_parallax=dict(paired_frames=len(paired),
                    mean_pixels=float(np.mean(paired)) if paired else None), actor_contour=contour.summary())


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('scene', type=Path)
    parser.add_argument('case', type=Path)
    parser.add_argument('--expected-path', choices=ROUTES)
    args = parser.parse_args()
    print(json.dumps(measure(args.scene, args.case, args.expected_path), indent=2, allow_nan=False))
