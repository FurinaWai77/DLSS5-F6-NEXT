"""CPU-only Present NR experiment: moving tile/luminance state, not leaf history."""

import argparse
from dataclasses import dataclass
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import time

import numpy as np


ROOT = Path(__file__).resolve().parents[2]
FIXTURE = ROOT / 'build/nr-present-turn-warp/production-dump-s02_8pnb'
ARCHIVE = '4c5ebc5e972eb9e3d32e83db277c9e39f9109ad78dbe79ee9189c0ca6bbb9d75'
LUMA = np.array([.2126, .7152, .0722], dtype='f4')
BINS = np.array([0., .08, .18, .32, .48, .65, .82, 1.], dtype='f4')


def decode(rgb):
    return np.where(rgb <= .04045, rgb / 12.92, ((np.maximum(rgb, .04045) + .055) / 1.055) ** 2.4)


def encode(rgb):
    return np.where(rgb <= .0031308, rgb * 12.92, 1.055 * np.maximum(rgb, .0031308) ** (1.0 / 2.4) - .055)


def hard_distrust(mask):
    height, width = np.asarray(mask).shape
    rows = [np.clip((np.arange(height * 2) + offset) // 2, 0, height - 1) for offset in (-1, 1)]
    cols = [np.clip((np.arange(width * 2) + offset) // 2, 0, width - 1) for offset in (-1, 1)]
    return np.logical_or.reduce([mask[np.ix_(row, col)] == 255 for row in rows for col in cols])


def projected_endpoints(flow, rows, cols):
    finite = np.isfinite(flow).all(axis=2)
    delta = np.where(np.isfinite(flow), flow, 0.0)
    old_x = np.rint(cols + delta[..., 0])
    old_y = np.rint(rows + delta[..., 1])
    height, width = rows.shape
    inside = finite & (old_x >= 0) & (old_x < width) & (old_y >= 0) & (old_y < height)
    return inside, old_y.clip(0, height - 1).astype('i4'), old_x.clip(0, width - 1).astype('i4')


def forbidden_by_guide(inside, usable, confidence):
    return ~inside | ~usable | ~np.isfinite(confidence) | (confidence <= 0.0)


@dataclass
class State:
    output_luma: np.ndarray
    raw_luma: np.ndarray
    last_fresh_luma: np.ndarray
    chroma: np.ndarray
    supported: np.ndarray
    eligible: np.ndarray


class BrightnessBuckets:
    """Store aggregate statistics only; never feed a previous RGB pixel to output."""

    def __init__(self, shape, tile=16, tau_seconds=.18, mode='luma'):
        if tile not in (16, 32) or not np.isfinite(tau_seconds) or tau_seconds <= 0:
            raise ValueError('tile must be 16 or 32 and tau must be positive and finite')
        self.shape = tuple(shape)
        self.tile = tile
        self.tau = tau_seconds
        if mode not in ('luma', 'mean-preserving', 'transported-dc'):
            raise ValueError('invalid bucket mode')
        self.mode = mode
        self.height, self.width = shape
        self.tile_rows = (self.height + tile - 1) // tile
        self.tile_cols = (self.width + tile - 1) // tile
        self.bins = len(BINS)
        self.size = self.tile_rows * self.tile_cols * self.bins
        self.rows, self.cols = np.indices(shape, dtype='i4')
        self.tile_ids = self.rows // tile * self.tile_cols + self.cols // tile
        self.state = None

    def reset(self):
        self.state = None

    def _bucket_sets(self, tone):
        position = np.interp(tone, BINS, np.arange(self.bins)).astype('f4')
        lower = position.astype('i4')
        upper = np.minimum(lower + 1, self.bins - 1)
        fraction = position - lower
        return ((lower, 1 - fraction), (upper, fraction))

    def _pool(self, groups, weights, values):
        totals = np.zeros(self.size, dtype='f8')
        sums = [np.zeros_like(totals) for value in values]
        for tones, mix in groups:
            keys = self.tile_ids.ravel() * self.bins + tones.ravel()
            density = (weights * mix).ravel()
            totals += np.bincount(keys, density, minlength=self.size)
            for target, value in zip(sums, values):
                target += np.bincount(keys, density * value.ravel(), minlength=self.size)
        normalization = np.where(totals > 0, totals, 1.0)
        return totals, [(item / normalization).astype('f4') for item in sums]

    def _prior_samples(self, groups, chroma, endpoint, forbidden, confidence):
        state = self.state
        old_tiles = self.tile_ids[endpoint] * self.bins
        safe = ~forbidden & state.eligible[endpoint]
        mass = np.zeros(self.shape, dtype='f4')
        raw = np.zeros_like(mass)
        fresh = np.zeros_like(mass)
        target = np.zeros_like(mass)
        for tones, mix in groups:
            keys = old_tiles + tones
            previous_chroma = state.chroma[keys]
            chroma_delta = np.max(np.abs(chroma - previous_chroma), axis=2)
            affinity = np.clip(1 - (chroma_delta - .035) / .035, 0, 1)
            support = safe * state.supported[keys] * mix * affinity
            mass += support
            raw += support * state.raw_luma[keys]
            fresh += support * state.last_fresh_luma[keys]
            target += support * state.output_luma[keys]
        inverse = 1 / np.maximum(mass, 1e-6)
        confidence_safe = np.where(np.isfinite(confidence), np.clip(confidence, 0, 1), 0.0)
        return mass * confidence_safe, raw * inverse, fresh * inverse, target * inverse

    def _correction(self, groups, estimate, valid):
        def axis(length, tiles):
            origins = np.arange(tiles) * self.tile
            centers = origins + .5 * (np.minimum(length - origins, self.tile) - 1)
            location = np.interp(np.arange(length), centers, np.arange(tiles)).astype('f4')
            lower = location.astype('i4')
            fraction = location - lower
            return ((lower, 1 - fraction), (np.minimum(lower + 1, tiles - 1), fraction))

        adjustment = np.zeros(self.shape, dtype='f4')
        strength = np.zeros_like(adjustment)
        for indices_y, mix_y in axis(self.height, self.tile_rows):
            for indices_x, mix_x in axis(self.width, self.tile_cols):
                weights = mix_y[:, None] * mix_x[None, :]
                tiles = (indices_y[:, None] * self.tile_cols + indices_x[None, :]) * self.bins
                for tones, mix in groups:
                    keys = tiles + tones
                    support = weights * mix * valid[keys]
                    adjustment += support * estimate[keys]
                    strength += support
        return adjustment, strength

    def _project_mean(self, proposal, active, lower, upper, tones, target=None, distribution=None):
        keys = self.tile_ids * self.bins + tones
        indices = keys[active]
        if not indices.size:
            return np.zeros(self.shape, dtype='f4')
        values = proposal[active]
        lo, hi = lower[active], upper[active]
        shares = np.ones_like(values) if distribution is None else distribution[active]
        if target is None:
            target = 0.
        else:
            target = np.clip(target, np.bincount(indices, lo, minlength=self.size),
                             np.bincount(indices, hi, minlength=self.size))
        left_bound = (values - hi) / shares
        right_bound = (values - lo) / shares
        left = np.full(self.size, np.inf, dtype='f8')
        right = np.full(self.size, -np.inf, dtype='f8')
        np.minimum.at(left, indices, left_bound)
        np.maximum.at(right, indices, right_bound)
        occupied = np.isfinite(left)
        left[~occupied] = 0.0
        right[~occupied] = 0.0
        for _ in range(17):
            middle = (left + right) * .5
            signed = np.bincount(indices, np.clip(values - middle[indices] * shares, lo, hi), minlength=self.size)
            left = np.where(signed > target, middle, left)
            right = np.where(signed > target, right, middle)
        result = np.zeros(self.shape, dtype='f4')
        result[active] = np.clip(values - ((left + right) * .5)[indices] * shares, lo, hi)
        return result

    def _mean_preserving_amount(self, groups, edit, trust, active, bounds, low_frequency, old_edit):
        tones = np.where(groups[0][1] >= .5, groups[0][0], groups[1][0])
        keys = self.tile_ids * self.bins + tones
        counts = np.bincount(keys[active], minlength=self.size)
        divisor = np.maximum(counts, 1)
        local_edit = np.bincount(keys[active], edit[active], minlength=self.size) / divisor
        innovation = edit - old_edit
        local_innovation = np.bincount(keys[active], innovation[active], minlength=self.size) / divisor
        supported = counts[keys] >= 4
        active = active & supported
        deviation = edit - local_edit[keys]
        prediction_error = innovation - local_innovation[keys]
        agrees = (deviation * prediction_error) > 0
        shrink = np.where(agrees, np.sign(deviation) * np.minimum(np.abs(deviation), np.abs(prediction_error)), 0.)
        proposal = trust * (low_frequency - .5 * shrink)
        low, high = bounds
        return self._project_mean(proposal, active, low, high, tones)

    def _transported_amount(self, groups, active, trust, raw, fresh, prior_raw, prior_fresh, prior_target, bounds, dt):
        tones = np.where(groups[0][1] >= .5, groups[0][0], groups[1][0])
        keys = self.tile_ids * self.bins + tones

        def pool(values, weights):
            return np.bincount(keys.ravel(), (values * weights).ravel(), minlength=self.size)

        mass = pool(np.ones_like(raw), active * trust)
        denominator = np.maximum(mass, 1e-6)
        count = pool(np.ones_like(raw), active)
        raw_step = pool(raw - prior_raw, active * trust) / denominator
        fresh_step = pool(fresh - prior_fresh, active * trust) / denominator
        old_raw = pool(prior_raw, active * trust) / denominator
        true_light = (mass >= 4.) & (np.abs(raw_step) >= np.maximum(.006, .12 * np.abs(old_raw))) & (
            np.abs(raw_step - fresh_step) <= np.maximum(.004, .35 * np.abs(raw_step)))
        active = active & (mass[keys] >= 4.) & ~true_light[keys]
        if not np.any(active):
            return np.zeros(self.shape, dtype='f4'), true_light
        edit = fresh - raw
        prior_edit = prior_target - prior_raw
        prediction = pool(prior_edit, active * trust) / denominator
        edit_mean = pool(edit, active) / np.maximum(count, 1.)
        innovation = edit - prior_edit
        innovation_mean = pool(innovation, active * trust) / denominator
        deviation = edit - edit_mean[keys]
        error = innovation - innovation_mean[keys]
        shrink = np.where(deviation * error > 0, np.sign(deviation) * np.minimum(np.abs(deviation), np.abs(error)), 0.)
        decay = np.exp(-dt / self.tau)
        target = (prediction - edit_mean) * decay * count
        distribution = np.maximum(trust * np.abs(edit), 1e-6)
        weight_mass = np.maximum(pool(distribution, active), 1e-6)
        normalized = distribution * (count / weight_mass)[keys]
        proposed = (prediction - edit_mean)[keys] * decay * normalized - .5 * shrink
        return self._project_mean(proposed, active, *bounds, tones, target=target, distribution=normalized), true_light

    def frame(self, raw, fresh, *, flow=None, usable=None, confidence=None, protected=None, dt=1 / 30):
        """Resolve one FP16 SDR source frame. Flow is current→prior XY in full pixels."""
        if raw.shape != (*self.shape, 4) or fresh.shape != raw.shape or raw.dtype != np.dtype('<f2') or fresh.dtype != raw.dtype:
            raise ValueError('raw and fresh must be same-extent FP16 RGBA')
        if not np.isfinite(dt) or dt <= 0:
            raise ValueError('source dt must be positive and finite')
        if protected is not None and protected.shape != self.shape:
            raise ValueError('protected/HUD mask must match the picture')
        if flow is not None and (flow.shape != (*self.shape, 2) or usable is None or confidence is None or
                                 usable.shape != self.shape or confidence.shape != self.shape):
            raise ValueError('guide extent or format differs from the picture')
        if protected is None:
            protected = np.zeros(self.shape, dtype=bool)
        if flow is not None:
            inside, old_y, old_x = projected_endpoints(flow, self.rows, self.cols)
            forbidden = forbidden_by_guide(inside, usable, confidence)
            eligible_guide = ~forbidden
        else:
            eligible_guide = True
        raw_rgb = raw[..., :3].astype('f4')
        fresh_rgb = fresh[..., :3].astype('f4')
        finite = np.isfinite(raw_rgb).all(axis=2) & np.isfinite(fresh_rgb).all(axis=2)
        legal = ((raw_rgb >= 0) & (raw_rgb <= 1) & (fresh_rgb >= 0) & (fresh_rgb <= 1)).all(axis=2)
        eligible = (finite & legal & ~protected & eligible_guide &
                    np.any(raw[..., :3].view('<u2') != fresh[..., :3].view('<u2'), axis=2))
        raw_rgb[~finite] = 0
        fresh_rgb[~finite] = 0
        raw_linear = decode(raw_rgb)
        fresh_linear = decode(fresh_rgb)
        raw_luma = raw_linear @ LUMA
        fresh_luma = fresh_linear @ LUMA
        raw_tone = encode(np.clip(raw_luma, 0, 1))
        chroma = raw_rgb[..., [1, 1]] - raw_rgb[..., [0, 2]]
        groups = self._bucket_sets(raw_tone)
        coverage, current = self._pool(groups, eligible, (raw_luma, fresh_luma, chroma[..., 0], chroma[..., 1]))
        now_raw, now_fresh, chroma_gr, chroma_gb = current
        supported = coverage >= 4.0
        corrected = fresh.copy()
        light_follow = np.zeros(self.size, dtype=bool)
        guided_pixels = 0
        direct_light = np.zeros(self.shape, dtype=bool)
        if self.state is not None and flow is not None and dt <= 3 * self.tau:
            trust, prior_raw, prior_fresh, prior_target = self._prior_samples(groups, chroma, (old_y, old_x), forbidden, confidence)
            guided = eligible & (trust > 0.0)
            guided_pixels = int(guided.sum())
            vote, previous = self._pool(groups, eligible * trust, (prior_raw, prior_fresh, prior_target, raw_luma, fresh_luma))
            old_raw, old_fresh, old_target, matched_raw, matched_fresh = previous
            raw_step = matched_raw - old_raw
            fresh_step = matched_fresh - old_fresh
            light_follow = (vote >= 4.0) & (np.abs(raw_step) >= np.maximum(.006, .12 * np.abs(old_raw))) & (
                np.abs(raw_step - fresh_step) <= np.maximum(.004, .35 * np.abs(raw_step)))
            prior_valid = supported & (vote >= 4.0) & ~light_follow
            decay = np.exp(-dt / self.tau).astype('f4')
            density = np.clip(vote / np.maximum(coverage * .25, 1), 0, 1).astype('f4')
            delta = np.where(prior_valid, (old_target + (now_fresh - matched_fresh) - now_fresh) * decay * density, 0.0)
            correction, available = self._correction(groups, delta, prior_valid)
            current_edit = fresh_luma - raw_luma
            bucket_edit, _ = self._correction(groups, np.abs(now_fresh - now_raw), supported)
            edit_strength = np.clip(np.abs(current_edit) / np.maximum(bucket_edit, .002), 0., 1.)
            pixel_raw_step = raw_luma - prior_raw
            direct_light = guided & (np.abs(pixel_raw_step) >= np.maximum(.006, .12 * np.abs(prior_raw))) & (
                np.abs(pixel_raw_step - (fresh_luma - prior_fresh)) <= np.maximum(.004, .35 * np.abs(pixel_raw_step)))
            amount = correction * edit_strength * trust
            bound = .65 * np.abs(current_edit)
            bounds = (np.maximum(-bound, -fresh_linear.min(axis=2)),
                      np.minimum(bound, 1.0 - fresh_linear.max(axis=2)))
            active = guided & (available > 0.0) & ~direct_light
            if self.mode == 'transported-dc':
                active = guided
                amount, light_follow = self._transported_amount(groups, active, trust, raw_luma, fresh_luma,
                                                               prior_raw, prior_fresh, prior_target, bounds, dt)
                direct_light = np.zeros(self.shape, dtype=bool)
            elif self.mode == 'mean-preserving':
                amount = self._mean_preserving_amount(groups, current_edit, trust, active, bounds,
                                                      correction * edit_strength, prior_target - prior_raw)
            else:
                amount = np.clip(amount, *bounds)
            compose = active & (amount != 0)
            corrected[..., :3][compose] = encode(fresh_linear[compose] + amount[compose, None])
        modified = np.any(corrected[..., :3].view('<u2') != fresh[..., :3].view('<u2'), axis=2)
        if np.any(modified & ~eligible) or not np.array_equal(corrected[..., 3].view('<u2'), fresh[..., 3].view('<u2')):
            raise RuntimeError('ineligible pixel or alpha changed')
        delivered_luma = fresh_luma.copy()
        if np.any(modified):
            delivered_luma[modified] = decode(corrected[..., :3][modified].astype('f4')) @ LUMA
        _, (delivered_buckets,) = self._pool(groups, eligible, (delivered_luma,))
        self.state = State(delivered_buckets, now_raw, now_fresh, np.stack((chroma_gr, chroma_gb), axis=1), supported, eligible)
        return corrected, dict(modified_pixels=int(modified.sum()), guided_pixels=guided_pixels,
                               protected_pixels=int(np.count_nonzero(protected)), eligible_pixels=int(eligible.sum()),
                               light_follow_buckets=int(light_follow.sum()), light_follow_pixels=int(direct_light.sum()))


def checksum(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def resource_check(out):
    parent = out.parent
    while not parent.exists():
        parent = parent.parent
    if os.name == 'nt':
        fetch = ['pwsh', '-NoProfile', '-Command', '(Get-CimInstance Win32_OperatingSystem).FreePhysicalMemory']
        physical = int(subprocess.check_output(fetch, text=True, timeout=10).strip()) * 1024
    else:
        physical = os.sysconf('SC_AVPHYS_PAGES') * os.sysconf('SC_PAGE_SIZE')
    free = shutil.disk_usage(parent).free
    status = {'free_physical_gib': physical / 2**30, 'output_volume_free_gib': free / 2**30}
    if physical < 2.5 * 2**30 or free < 2**30:
        raise RuntimeError(f'insufficient free physical memory or disk space: {status}')
    return status


def replay(fixture, forward_half, out, tile, expected_forward, mode='luma', negative_veto=None, expected_veto=None):
    from nr_present_fb import build_fb

    preflight = resource_check(out)
    if checksum(fixture / 'manifest.json') != ARCHIVE:
        raise ValueError('capture is not the pinned 90-frame production archive')
    manifest = json.loads((fixture / 'manifest.json').read_text(encoding='utf-8'))
    inputs = manifest['inputs'] | manifest['guide_sha256']
    for name, expected in inputs.items():
        if checksum(fixture / name) != expected:
            raise ValueError(f'fixture SHA256 differs: {name}')
    forward_sha = checksum(forward_half)
    if forward_sha != expected_forward.lower():
        raise ValueError('forward chronological guide SHA256 differs')
    frames = manifest['frames']
    width, height = manifest['size']
    picture_shape = (frames, height, width, 4)
    motion_shape = (frames, height // 2, width // 2, 4)
    if forward_half.stat().st_size != 2 * np.prod(motion_shape):
        raise ValueError('expected one half-grid forward guide per chronological frame')
    raw, fresh = (np.memmap(fixture / name, '<f2', 'r', shape=picture_shape) for name in
                  ('stage-original.rgba16f', 'stage-fresh.rgba16f'))
    mask = np.memmap(fixture / 'guide-distrust.r8', 'u1', 'r', shape=motion_shape[:-1])
    backward = np.memmap(fixture / 'guide-flow-half.rgba16f', '<f2', 'r', shape=motion_shape)
    forward = np.memmap(forward_half, '<f2', 'r', shape=motion_shape)
    veto = None
    if negative_veto is not None:
        if not expected_veto or checksum(negative_veto) != expected_veto.lower():
            raise ValueError('negative veto SHA256 differs')
        if negative_veto.stat().st_size != frames * height * width:
            raise ValueError('negative veto must have one byte per full-size pixel')
        veto = np.memmap(negative_veto, 'u1', 'r', shape=(frames, height, width))
    out.mkdir(parents=True)
    for name in manifest['inputs']:
        os.link(fixture / name, out / name)
    final = out / 'stage-final.rgba16f'
    forbidden = out / 'fb-forbidden.r8'
    fb_only = out / 'fb-only.r8'
    bucket = BrightnessBuckets((height, width), tile=tile, mode=mode)
    duration = 1 / manifest['reconstruction']['fps']
    started = time.monotonic()
    frames_audit = []
    with final.open('xb') as stream, forbidden.open('xb') as forbidden_stream, fb_only.open('xb') as fb_stream:
        for index in range(frames):
            hard = hard_distrust(mask[index])
            edge_protected = hard.copy()
            edge_protected[[0, -1], :] = True
            edge_protected[:, [0, -1]] = True
            negative = np.zeros((height, width), dtype=bool)
            if veto is not None:
                if np.any((veto[index] != 255) & (veto[index] != 0)):
                    raise ValueError('negative veto image must contain only 0 and 255')
                negative = veto[index] == 255
            if index:
                flow, usable, confidence = build_fb(backward[index], forward[index - 1])
                inside, _, _ = projected_endpoints(flow, bucket.rows, bucket.cols)
                fb_frame = forbidden_by_guide(inside, usable, confidence)
            else:
                flow, usable, confidence = None, None, None
                fb_frame = np.ones((height, width), dtype=bool)
            forbidden_frame = edge_protected | fb_frame | negative
            output, audit = bucket.frame(raw[index], fresh[index], flow=flow, usable=usable, confidence=confidence,
                                         protected=edge_protected | negative, dt=duration)
            if not np.array_equal(output[forbidden_frame].view('<u2'), fresh[index][forbidden_frame].view('<u2')):
                raise RuntimeError('forbidden pixel did not copy fresh')
            output.tofile(stream)
            (forbidden_frame.astype('u1') * 255).tofile(forbidden_stream)
            (fb_frame.astype('u1') * 255).tofile(fb_stream)
            frames_audit.append(dict(frame=index, fb_usable_pixels=int(usable.sum()) if index else 0,
                                     pure_fb_forbidden_pixels=int(fb_frame.sum()),
                                     source_negative_veto_pixels=int(negative.sum()),
                                     extra_negative_veto_pixels=int(np.count_nonzero(negative & ~fb_frame & ~edge_protected)),
                                     extra_fb_forbidden_pixels=int(np.count_nonzero(fb_frame & ~edge_protected)) if index else 0,
                                     hard_distrust_pixels=int(hard.sum()), **audit))
    if (final.stat().st_size != np.prod(picture_shape) * 2 or
            any(path.stat().st_size != frames * height * width for path in (forbidden, fb_only))):
        raise RuntimeError('incomplete replay frame/mask output')
    os.link(final, out / 'grass-output.rgba16f')
    identity = dict(frames=frames, size=[width, height], fps=manifest['reconstruction']['fps'], tile=tile, mode=mode,
                    encoding='SDR FP16', settings=manifest['reconstruction'], time_constant_seconds=bucket.tau,
                    input_sha256=inputs, reverse_forward_chronological=str(forward_half), forward_sha256=forward_sha,
                    helpers_sha256={__name__: checksum(Path(__file__)), 'nr_present_fb': checksum(Path(build_fb.__code__.co_filename))},
                    uses_labels=False, cpu_only=True, preflight=preflight, wall_s=time.monotonic() - started,
                    source_negative_veto=(dict(path=str(negative_veto), sha256=expected_veto.lower()) if veto is not None else None),
                    forbidden_mask=dict(sha256=checksum(forbidden), size=[frames, height, width],
                                        semantics='255=first frame, hard distrust, border, FB invalid/zero confidence, or source negative veto'),
                    fb_only_mask=dict(sha256=checksum(fb_only), size=[frames, height, width],
                                      semantics='255=first frame or FB-only predicate; excludes hard distrust/border as a cause, but not their overlap'),
                    output_sha256=checksum(final), output_bytes=final.stat().st_size, per_frame_audit=frames_audit)
    (out / 'receipt.json').write_text(json.dumps(identity, allow_nan=False, indent=2) + '\n', encoding='utf-8')
    print(f'{out}: {frames} frames, tile={tile}, SHA256={identity["output_sha256"]}')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--fixture', type=Path, default=FIXTURE)
    parser.add_argument('--forward-half', type=Path, required=True)
    parser.add_argument('--expect-forward-sha256', required=True)
    parser.add_argument('--out', type=Path, required=True)
    parser.add_argument('--tile', type=int, choices=(16, 32), default=16)
    parser.add_argument('--mode', choices=('luma', 'mean-preserving', 'transported-dc'), default='luma')
    parser.add_argument('--negative-veto', type=Path)
    parser.add_argument('--expect-negative-veto-sha256')
    args = parser.parse_args()
    target = args.out.resolve()
    if not target.is_relative_to(ROOT / 'build'):
        parser.error('--out must be a new directory below build/')
    if bool(args.negative_veto) != bool(args.expect_negative_veto_sha256):
        parser.error('--negative-veto and --expect-negative-veto-sha256 must be supplied together')
    replay(args.fixture, args.forward_half, target, args.tile, args.expect_forward_sha256,
           args.mode, args.negative_veto, args.expect_negative_veto_sha256)


if __name__ == '__main__':
    main()
