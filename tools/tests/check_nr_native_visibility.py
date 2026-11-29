"""CPU-only reduced native guide feasibility on the pinned 90-frame presentation turn."""

import argparse
import csv
from dataclasses import replace
import hashlib
import json
import os
from pathlib import Path

import numpy as np

from check_nr_present_turn import FIXTURE, quality_gate
from measure_nr_turn import measure
from nr_native_visibility import Guide, Source, inverse_depth, visibility


TAPS = ((0, 0), (0, 1), (1, 0), (1, 1))
SHADER = 'f192b56cf979b5a845132139554f255886c7d6a443e3d533ba23b924f5b820a0'
FLOW_FIXTURE = {
    'guide-motion.rgba16f': 'ad6a147469fa897998be1589572c7a5b18a83dcd9597323e708b70e467d1fa4a',
    'guide-distrust.r8': '98337ecb90739531496df69b999bda1c96429654b7550069012956ed96fd74e2',
}


def digest(path):
    with path.open('rb') as source:
        return hashlib.file_digest(source, 'sha256').hexdigest()


def projection(phase, aspect):
    eye = np.array([3.65 * np.sin(phase), 1.89, -3.65 * np.cos(phase)])
    forward = np.array([0., 1.02, 0.]) - eye
    forward /= np.linalg.norm(forward)
    right = np.cross([0., 1., 0.], forward)
    right /= np.linalg.norm(right)
    view = np.eye(4)
    view[:3, :3] = [right, np.cross(forward, right), -forward]
    view[:3, 3] = -view[:3, :3] @ eye
    focal = 1. / np.tan(np.radians(47.) / 2.)
    return np.array([[focal/aspect, 0, 0, 0], [0, focal, 0, 0],
                     [0, 0, -180.1/179.9, -36/179.9], [0, 0, -1, 0]]) @ view


def synthesize(source, prior, input_depth, phase, previous_phase, jitter, previous_jitter):
    width, height = source.width // 2, source.height // 2
    rows, columns = np.indices((height, width), dtype='f4')
    xx = (columns + .5 - jitter[0]) * (source.width / width) - .5
    yy = (rows + .5 - jitter[1]) * (source.height / height) - .5
    sampled = input_depth[np.rint(yy).astype('i4').clip(0, source.height - 1),
                          np.rint(xx).astype('i4').clip(0, source.width - 1)]
    aspect = source.width / source.height
    camera, before = projection(phase, aspect), projection(previous_phase, aspect)
    ndc = np.empty((height, width, 4))
    ndc[..., 0] = (xx + .5) * (2 / source.width) - 1.
    ndc[..., 1] = 1. - (yy + .5) * (2 / source.height)
    device_depth = (sampled - 1. / 1800.) / (1. - 1. / 1800.)
    ndc[..., 2] = 1. - 2. * device_depth
    ndc[..., 3] = 1.
    projected = ndc @ (before @ np.linalg.inv(camera)).T
    with np.errstate(divide='ignore', invalid='ignore', over='ignore'):
        uv = projected[..., :2] / projected[..., 3:4]
        dx = (uv[..., 0] + 1.) * .5 * width - (columns + .5 - jitter[0])
        dy = (1. - uv[..., 1]) * .5 * height - (rows + .5 - jitter[1])
        vectors = np.stack(((dx + previous_jitter[0] - jitter[0]) / -.75,
                            (dy + previous_jitter[1] - jitter[1]) / 1.25), axis=-1).astype('<f2')
    depth = np.full((height + 11, width + 12), np.nan, '<f4')
    motion = np.full((height + 9, width + 15, 2), np.nan, '<f2')
    depth[5:5+height, 3:3+width] = device_depth
    motion[3:3+height, 7:7+width] = vectors
    return Guide(source, prior, depth, motion, (3, 5), (7, 3), (width, height), (-.75, 1.25),
                 jitter, previous_jitter, True)


def read_plane(path, dtype, shape):
    if path.stat().st_size != np.dtype(dtype).itemsize * np.prod(shape):
        raise ValueError(f'unexpected plane length: {path}')
    return np.memmap(path, dtype, 'r', shape=shape)


def smoothstep(low, high, value):
    fraction = ((value - low) / (high - low)).clip(0, 1)
    return fraction * fraction * (3. - 2. * fraction)


def peak(value):
    return np.abs(value).max(axis=-1)


def reproject(raw, previous_raw, motion, distrust, x, y):
    height, width = x.shape
    finite = np.isfinite(motion).all(axis=-1)
    safe = np.where(finite[..., None], motion, 0.)
    xx, yy = x + safe[..., 0], y + safe[..., 1]
    inside = finite & (xx >= 0.) & (xx <= width - 1.) & (yy >= 0.) & (yy <= height - 1.)
    xx, yy = xx.clip(0, width - 1), yy.clip(0, height - 1)
    ix, iy = np.floor(xx).astype('i4'), np.floor(yy).astype('i4')
    fx, fy = (xx - ix).astype('f4'), (yy - iy).astype('f4')
    half_width, half_height = distrust.shape[1], distrust.shape[0]
    mask_x = np.floor((x + .5) * .5 - .5).astype('i4')
    mask_y = np.floor((y + .5) * .5 - .5).astype('i4')
    max_distrust = np.maximum.reduce([distrust[(mask_y + dy).clip(0, half_height - 1),
                                              (mask_x + dx).clip(0, half_width - 1)] for dy, dx in TAPS])
    visibility = np.zeros_like(x)
    supports = []
    for dy, dx in TAPS:
        row, col = (iy + dy).clip(0, height - 1), (ix + dx).clip(0, width - 1)
        error = peak(previous_raw[row, col] - raw)
        fraction = (fx if dx else 1. - fx) * (fy if dy else 1. - fy)
        weight = fraction * (1. - smoothstep(.35 * .12, .12, error))
        supports.append((row, col, weight))
        dominant = ((fx >= .5) == dx) & ((fy >= .5) == dy)
        visibility[dominant] = (1. - smoothstep(.040, .065, error))[dominant]
    support_sum = sum(weight for _, _, weight in supports)
    colour_trust = support_sum * visibility
    inside &= (max_distrust < 255) & (colour_trust > 1e-5)
    flow_trust = 1. - max_distrust.astype('f4') / 255.
    correspondence = np.where(inside, flow_trust * colour_trust.clip(0, 1), 0.)
    time_scale = 1.6 + .8 * smoothstep(.25, 1.25, np.linalg.norm(safe, axis=-1))
    return supports, support_sum, correspondence, np.exp(-(1. / 30.) / (time_scale * .1 * .85))


def final_patch_match(raw, previous_raw, motion, x, y):
    """Validate the proposed endpoint against a five-pixel final-colour neighbourhood."""
    height, width = x.shape
    safe = np.where(np.isfinite(motion), motion, 0.)
    px = np.floor((x + safe[..., 0]).clip(0, width - 1) + .5).astype('i4')
    py = np.floor((y + safe[..., 1]).clip(0, height - 1) + .5).astype('i4')
    rows, columns = y.astype('i4'), x.astype('i4')
    errors = [peak(raw[(rows + dy).clip(0, height - 1), (columns + dx).clip(0, width - 1)] -
                   previous_raw[(py + dy).clip(0, height - 1), (px + dx).clip(0, width - 1)])
              for dx, dy in ((0, 0), (-1, 0), (1, 0), (0, -1), (0, 1))]
    return (errors[0] < .065) & (sum(errors) < .040 * len(errors))


def admit_native_diagnostic(evidence, raw, previous_raw, distrust, x, y, optical):
    """Positive control only; the actual mask is not a native correspondence proof."""
    native = reproject(raw, previous_raw, evidence.proposal, distrust, x, y)
    admitted = (evidence.valid & ~evidence.predicted_occlusion & (native[2] > 0.) &
                final_patch_match(raw, previous_raw, evidence.proposal, x, y))
    supports = [tuple(np.where(admitted, a, b) for a, b in zip(native_tap, optical_tap))
                for native_tap, optical_tap in zip(native[0], optical[0])]
    return (supports, *(np.where(admitted, a, b) for a, b in zip(native[1:], optical[1:]))), admitted


def resolve(raw, fresh, previous_edit, projected=None, reject=False):
    edit = fresh[..., :3].astype('f4') - raw
    result = fresh.copy()
    if projected is not None:
        support, weight_sum, correspondence, decay = projected
        history = sum(previous_edit[row, col].astype('f4') * weight[..., None] for row, col, weight in support)
        history /= np.maximum(weight_sum[..., None], 1e-5)
        difference = history - edit
        envelope = np.maximum(4. / 255., np.maximum(peak(history), peak(edit)) * (.25 + (.60 - .25) * .45))
        response = 1. - .75 * .75 * (1. - correspondence) * smoothstep(envelope, 4. * envelope, peak(difference))
        corrected = fresh[..., :3].astype('f4') + (response * correspondence * decay)[..., None] * difference
        present = ~np.asarray(reject) & (peak(edit) > 1e-5) & (correspondence > 0.) & (peak(corrected) <= 65504.)
        result[..., :3][present] = corrected[present].astype('<f2')
        edit = np.where(present[..., None], corrected - raw, edit)
    return result, edit.astype('<f2')


def moving_hud_holdout(current, previous, now, prior, older):
    rows, columns = np.indices((16, 24), dtype='f4')
    scene_rgb = np.array([.15, .22, .19], 'f4')
    hud_rgb = np.array([.70, .70, .25], 'f4')
    raw = np.broadcast_to(scene_rgb, (16, 24, 3)).copy()
    previous_raw = raw.copy()
    hud = (rows >= 5) & (rows < 11) & (columns >= 10) & (columns < 16)
    old_hud = (rows >= 7) & (rows < 13) & (columns >= 6) & (columns < 12)
    raw[hud] = hud_rgb
    previous_raw[old_hud] = hud_rgb
    fresh = np.ones((16, 24, 4), '<f2')
    fresh[..., :3] = raw + .05
    history = np.full((16, 24, 3), .125, '<f2')
    flow = np.broadcast_to(np.array([-4., 2.], 'f4'), (16, 24, 2)).copy()
    flow[old_hud & ~hud] = 0.
    trust = np.zeros((8, 12), 'u1')
    projected = reproject(raw, previous_raw, flow, trust, columns, rows)
    touched_geometry = visibility(current, previous, now, prior, older, columns, rows, flow, np.ones_like(hud))
    selective = visibility(current, previous, now, prior, older, columns, rows, flow, ~(hud | old_hud))
    assert (touched_geometry.predicted_occlusion & hud).any()
    assert not (selective.predicted_occlusion & (hud | old_hud)).any()
    control, _ = resolve(raw, fresh, history, projected)
    candidate, _ = resolve(raw, fresh, history, projected, selective.predicted_occlusion)
    revealed = old_hud & ~hud
    assert np.any(control[hud] != fresh[hud]) and np.array_equal(candidate[hud], control[hud])
    assert np.array_equal(candidate[revealed], fresh[revealed])
    assert np.array_equal(candidate[..., 3], fresh[..., 3])
    _, admitted = admit_native_diagnostic(selective, raw, previous_raw, trust, columns, rows, projected)
    assert not admitted.any()
    visible_scene = visibility(current, replace(previous, depth=current.depth), now, prior, older,
                               columns, rows, flow, ~(hud | old_hud))
    _, good = admit_native_diagnostic(visible_scene, raw, previous_raw, trust, columns, rows, projected)
    _, wrong_patch = admit_native_diagnostic(visible_scene, raw, previous_raw + .3, trust, columns, rows, projected)
    _, masked = admit_native_diagnostic(visible_scene, raw, previous_raw, trust + 255, columns, rows, projected)
    assert good.any() and not (good & (hud | old_hud)).any()
    assert not wrong_patch.any() and not masked.any()


def holdouts():
    older, prior, now = (Source(11, 2, 31, ordinal, ordinal + 9, 24, 16) for ordinal in (1, 2, 3))
    x = np.array([[12., 12., 12.]], 'f4')
    y = np.array([[8., 8., 8.]], 'f4')
    flow = np.array([[[-4., 2.], [-4., 2.], [-4., 2.]]], 'f4')
    previous_jitter, jitter = (-.25, .375), (.375, -.125)
    mask = np.array([[True, False, True]])
    current = synthesize(now, prior, np.full((16, 24), .01, 'f4'), 0., 0., jitter, previous_jitter)
    previous = synthesize(prior, older, np.full((16, 24), .1, 'f4'), 0., 0., previous_jitter, (0., 0.))
    width, height = current.render_extent
    left, top = current.motion_origin
    current.motion[top:top+height, left:left+width] = ((-2. + previous_jitter[0] - jitter[0]) / -.75,
                                                      (1. + previous_jitter[1] - jitter[1]) / 1.25)
    evidence = visibility(current, previous, now, prior, older, x, y, flow, mask)
    veto = evidence.flow_and_predicted_occlusion
    assert np.max(np.abs(evidence.proposal - flow)) < .005 and np.array_equal(evidence.valid, mask)
    assert np.array_equal(veto, mask) and np.array_equal(evidence.predicted_occlusion, veto)
    reversed_value = current.depth[current.depth_origin[1], current.depth_origin[0]]
    assert abs(float(inverse_depth(reversed_value, True)) - .01) < 1e-7
    assert abs(float(inverse_depth(1 - reversed_value, False)) - .01) < 1e-7
    previous_forward = replace(previous, depth=1. - previous.depth, reversed_z=False)
    current_forward = replace(current, depth=1. - current.depth, reversed_z=False)
    assert np.array_equal(visibility(current_forward, previous_forward, now, prior, older, x, y, flow,
                                     mask).flow_and_predicted_occlusion, veto)
    jump = flow.copy()
    jump[..., 0] = 50.
    jump_evidence = visibility(current, previous, now, prior, older, x, y, jump, mask)
    assert np.array_equal(jump_evidence.predicted_occlusion, veto) and not jump_evidence.flow_and_predicted_occlusion.any()
    for present, past, source, prior_source in (
            (None, previous, now, prior),
            (current, None, now, prior),
            (replace(current, source=replace(now, evaluate=now.evaluate-1)), previous, now, prior),
            (replace(current, previous_jitter=(0., 0.)), previous, now, prior),
            (replace(current, depth_origin=(1000, 5)), previous, now, prior),
            (replace(current, mv_scale=(np.nan, 1.)), previous, now, prior),
            (current, previous, replace(now, queue=99), prior),
            (current, previous, replace(now, generation=3), prior),
            (replace(current, source=replace(now, ordinal=8)), previous, replace(now, ordinal=8), prior)):
        unsupported = visibility(present, past, source, prior_source, older, x, y, flow, mask)
        assert not (unsupported.valid | unsupported.predicted_occlusion | unsupported.flow_and_predicted_occlusion).any()
    original = np.zeros((1, 3, 3), 'f4')
    fresh = np.full((1, 3, 4), .2, '<f2')
    fresh[..., 3] = .75
    previous_edit = np.full_like(original, .1, dtype='<f2')
    weight = np.ones(x.shape, 'f4')
    samples = [(np.zeros(x.shape, 'i4'), np.arange(3, dtype='i4')[None, :], weight)]
    result, _ = resolve(original, fresh, previous_edit, (samples, weight, weight, weight), veto)
    assert np.array_equal(result[veto], fresh[veto]) and np.any(result[~veto] != fresh[~veto])
    denied, _ = resolve(original, fresh, previous_edit, (samples, weight, np.zeros_like(weight), weight))
    reset, history_seed = resolve(original, fresh, previous_edit)
    assert np.array_equal(denied, fresh) and np.array_equal(reset, fresh)
    assert np.array_equal(history_seed, fresh[..., :3])
    moving_hud_holdout(current, previous, now, prior, older)
    return ('crop_signed_scale_and_jitter', 'reversed_and_forward_depth', 'negative_geometry_on_scene_only',
            'predicted_occlusion_not_a_flow_endpoint_certificate',
            'missing_stale_changed_queue_and_gap_bypass_veto', 'untrusted_flow_and_history_gap_use_fresh',
            'independently_moving_hud_and_newly_revealed_hud_edge',
            'native_proposal_cannot_override_occlusion_mask_or_final_patch')


def save_guides(path, depths, sources, lead, turn):
    width, height = sources[0].width // 2, sources[0].height // 2
    deltas = ((.375, -.125), (-.25, .375), (.125, -.375), (-.375, .25))
    stored_depth = np.empty((len(sources), height + 11, width + 12), '<f4')
    stored_motion = np.empty((len(sources), height + 9, width + 15, 2), '<f2')
    jitter = [deltas[index % len(deltas)] for index in range(len(sources))]
    for index, source in enumerate(sources):
        prior = sources[max(0, index-1)]
        phase = 2. * np.pi * min(turn, max(0, index - lead + 1)) / 150.
        previous_phase = 2. * np.pi * min(turn, max(0, index - lead)) / 150.
        guide = synthesize(source, prior, depths[index], phase, previous_phase,
                           jitter[index], jitter[max(0, index-1)])
        stored_depth[index], stored_motion[index] = guide.depth, guide.motion
    np.savez(path, depth=stored_depth, motion=stored_motion,
             sources=np.asarray([[source.stream, source.generation, source.queue, source.ordinal, source.evaluate,
                                  source.width, source.height] for source in sources]),
             depth_origin=(3, 5), motion_origin=(7, 3), render_extent=(width, height),
             mv_scale=(-.75, 1.25), jitter=np.array(jitter), reversed_z=True)


def load_guides(path):
    with np.load(path, allow_pickle=False) as packed:
        sources = [Source(*map(int, row)) for row in packed['sources']]
        depth, motion, jitter = (packed[key] for key in ('depth', 'motion', 'jitter'))
        crops = [tuple(packed[key]) for key in ('depth_origin', 'motion_origin', 'render_extent', 'mv_scale')]
        reversed_z = bool(packed['reversed_z'])
    return [Guide(source, sources[max(0, index-1)], depth[index], motion[index], *crops,
                  tuple(jitter[index]), tuple(jitter[max(0, index-1)]), reversed_z)
            for index, source in enumerate(sources)]


def replay(scene, labelled, production, output):
    """Run the hypotheses without exposing ideal motion to the estimator."""
    meta = json.loads((production / 'manifest.json').read_text())
    if meta['shader_sha256'] != SHADER or meta['ideal_motion_loaded_by_runner'] or meta['depth'] != 'none':
        raise ValueError('not the frozen embedded OpticalFlow / mode101 run')
    if meta['output_sha256'] != digest(production / 'stage-final.rgba16f'):
        raise ValueError('frozen DXIL output hash mismatch')
    for name, expected in FIXTURE.items():
        if digest(production / name) != expected:
            raise ValueError(f'unexpected stage input: {name}')
    if not (production / 'grass-input.bin').samefile(scene / 'grass-input.bin'):
        raise ValueError('unbound scene input')
    if (digest(scene / 'scene.json') != 'e3cde976e2dab7b4cf8a62b144290d8289b41ac42c83f66a64304e1a68fa7db1' or
            digest(labelled / 'surface-ids.u32') != 'a65ed558b7fd144372e92d91c65368cdd9842af9652b80bc564cbe7bd0def620'):
        raise ValueError('unbound acceptance inputs')
    manifest_flows = [production / name for name in FLOW_FIXTURE]
    flow_hashes = {path.name: digest(path) for path in manifest_flows}
    if flow_hashes != FLOW_FIXTURE:
        raise ValueError('unexpected frozen embedded OpticalFlow / trust dump')
    spec = json.loads((scene / 'scene.json').read_text())
    width, height, frames, lead, turn = (spec[key] for key in ('width', 'height', 'frames', 'lead', 'turn'))
    shape = frames, height, width, 4
    layout = np.dtype({'names': ['depth'], 'formats': [('<f4', (height, width))],
                       'offsets': [width * height * 8], 'itemsize': width * height * 16})
    depths = read_plane(scene / 'grass-input.bin', layout, (frames,))['depth']
    raw = read_plane(production / 'stage-original.rgba16f', '<f2', shape)
    fresh = read_plane(production / 'stage-fresh.rgba16f', '<f2', shape)
    dxil = read_plane(production / 'stage-final.rgba16f', '<f2', shape)
    motion = read_plane(manifest_flows[0], '<f2', shape)
    masks = read_plane(manifest_flows[1], 'u1', (frames, height // 2, width // 2))
    with (production / 'stage-frames.csv').open() as stream:
        records = [tuple(map(int, row)) for row in csv.reader(stream)]
    sources = [Source(1, 1, 1, row[2], row[1], width, height) for row in records]
    y, x = np.indices((height, width), dtype='f4')
    covered = np.ones(x.shape, bool)
    candidates = ('both-endpoints', 'native-predicted')
    diagnostic = 'diagnostic-native-endpoint'
    cases = {name: output / name for name in ('cpu-flow', *candidates, diagnostic)}
    for case in cases.values():
        case.mkdir(parents=True)
        for name in FIXTURE:
            os.link(production / name, case / name)
    planes = {name: np.memmap(case / 'grass-output.rgba16f', '<f2', 'w+', shape=shape)
              for name, case in cases.items()}
    guide_file = output / 'native-guide.npz'
    save_guides(guide_file, depths, sources, lead, turn)
    guides = load_guides(guide_file)
    previous_edit = {name: None for name in cases}
    different_dxil, max_dxil, turn_proposal = 0, 0., 0
    whole_veto = {name: 0 for name in candidates}
    turn_veto = whole_veto.copy()
    turn_native_admitted = 0
    for index, source in enumerate(sources):
        prior = sources[max(0, index-1)]
        current_raw = raw[index, ..., :3].astype('f4')
        flow = motion[index, ..., :2].astype('f4')
        vetoes = {}
        projected = None
        diagnostic_projection = None
        if index:
            prior_raw = raw[index-1, ..., :3].astype('f4')
            projected = reproject(current_raw, prior_raw, flow, masks[index], x, y)
            diagnostic_projection = projected
        if index >= 2:
            evidence = visibility(guides[index], guides[index-1], source, prior, sources[index-2], x, y, flow, covered)
            diagnostic_projection, admitted = admit_native_diagnostic(evidence, current_raw, prior_raw,
                                                                       masks[index], x, y, projected)
            vetoes = dict(zip(candidates, (evidence.flow_and_predicted_occlusion, evidence.predicted_occlusion)))
            for name, veto in vetoes.items():
                count = int(np.sum(veto & (projected[2] > 0.)))
                whole_veto[name] += count
                if lead <= index < lead + turn:
                    turn_veto[name] += count
            if lead <= index < lead + turn:
                turn_proposal += int(evidence.valid.sum())
                turn_native_admitted += int(admitted.sum())
            vetoes[diagnostic] = evidence.predicted_occlusion
        for name in cases:
            projection_control = diagnostic_projection if name == diagnostic else projected
            picture, previous_edit[name] = resolve(current_raw, fresh[index], previous_edit[name], projection_control,
                                                   vetoes.get(name, False))
            planes[name][index] = picture
        cpu = planes['cpu-flow'][index]
        different_dxil += int(np.any(cpu.view('<u2') != dxil[index].view('<u2'), axis=-1).sum())
        max_dxil = max(max_dxil, float(peak(cpu.astype('f4') - dxil[index].astype('f4')).max()))
    for name, case in cases.items():
        planes[name].flush()
        os.link(case / 'grass-output.rgba16f', case / 'stage-final.rgba16f')
    checks = {name: quality_gate(measure(scene, labelled, case, ground_regions=True,
                                       picture_metrics=True)['turn']) for name, case in cases.items()}
    exact_dxil = json.loads((production / 'gate.json').read_text())['checks']
    return {'exact_embedded_dxil': exact_dxil, 'cpu_comparison': checks, 'flow_hashes': flow_hashes,
            'guide_hash': digest(guide_file), 'fixture_assumes_scene_coverage': True,
            'cpu_vs_dxil': {'different_pixels': different_dxil, 'pixels': width * height * frames,
                            'max_abs_channel': max_dxil},
            'vetoed_eligible_flow_pixels_all': whole_veto, 'vetoed_eligible_flow_pixels_turn': turn_veto,
            'native_proposal_valid_pixels_turn': turn_proposal,
            'diagnostic_native_endpoint_admitted_pixels_turn': turn_native_admitted}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--holdouts', action='store_true', help='run only independent synthetic holdouts')
    for name in ('scene', 'labelled', 'production', 'output'):
        parser.add_argument(name, type=Path, nargs='?')
    args = parser.parse_args()
    result = {'holdouts_passed': holdouts()}
    if not args.holdouts:
        if not all((args.scene, args.labelled, args.production, args.output)):
            parser.error('expected scene, labelled, production, and fresh output directory')
        result.update(replay(args.scene, args.labelled, args.production, args.output))
        (args.output / 'report.json').write_text(json.dumps(result, indent=2, allow_nan=False) + '\n')
    print(json.dumps(result, indent=2, allow_nan=False))


if __name__ == '__main__':
    main()
