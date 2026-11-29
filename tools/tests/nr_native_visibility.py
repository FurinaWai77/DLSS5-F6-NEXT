"""Offline-only model of a bounded, optional native geometry veto.

The input is a captured pair of texture planes, never ideal full-resolution motion
or surface IDs. A matching pair permits a veto, not acceptance of final colour.
"""

from dataclasses import dataclass

import numpy as np


@dataclass(frozen=True)
class Source:
    stream: int
    generation: int
    queue: int
    ordinal: int
    evaluate: int
    width: int
    height: int


@dataclass(frozen=True)
class Guide:
    source: Source
    previous_source: Source
    depth: np.ndarray
    motion: np.ndarray
    depth_origin: tuple
    motion_origin: tuple
    render_extent: tuple
    mv_scale: tuple
    jitter: tuple
    previous_jitter: tuple
    reversed_z: bool


@dataclass(frozen=True)
class Evidence:
    proposal: np.ndarray
    valid: np.ndarray
    predicted_occlusion: np.ndarray
    flow_and_predicted_occlusion: np.ndarray


def compatible(guide, source, previous):
    if (guide is None or guide.source != source or guide.previous_source != previous or
            min(source.stream, source.generation, source.queue, source.ordinal, source.evaluate,
                previous.ordinal, previous.evaluate, source.width, source.height) <= 0 or
            source.ordinal != previous.ordinal + 1 or
            source.evaluate <= previous.evaluate or
            (source.stream, source.generation, source.queue, source.width, source.height) !=
            (previous.stream, previous.generation, previous.queue, previous.width, previous.height)):
        return False
    width, height = guide.render_extent
    if not (0 < width < source.width and 0 < height < source.height and
            all(np.isfinite(v) and v != 0 for v in guide.mv_scale) and
            all(np.isfinite(v) and abs(v) <= .5 for v in (*guide.jitter, *guide.previous_jitter))):
        return False
    for texture, origin, channels in ((guide.depth, guide.depth_origin, ()),
                                       (guide.motion, guide.motion_origin, (2,))):
        left, top = origin
        if (texture.shape[2:] != channels or texture.ndim != 2 + len(channels) or
                not (0 <= left <= texture.shape[1] - width and 0 <= top <= texture.shape[0] - height)):
            return False
    return guide.depth.dtype == np.dtype('<f4') and guide.motion.dtype == np.dtype('<f2')


def inverse_depth(device_depth, reversed_z):
    reciprocal = device_depth if reversed_z else 1. - device_depth
    return reciprocal * (1. - 1. / 1800.) + 1. / 1800.


def sample_coordinates(x, y, source, extent, jitter):
    width, height = extent
    return ((x + .5) * (width / source.width) - .5 + jitter[0],
            (y + .5) * (height / source.height) - .5 + jitter[1])


def depth_neighbourhood(guide, x, y):
    width, height = guide.render_extent
    left, top = guide.depth_origin
    crop = guide.depth[top:top + height, left:left + width]
    valid = (x >= 0) & (y >= 0) & (x < width - 1) & (y < height - 1)
    column = np.floor(x.clip(0, width - 1)).astype('i4')
    row = np.floor(y.clip(0, height - 1)).astype('i4')
    taps = np.stack([crop[(row + dy).clip(0, height - 1), (column + dx).clip(0, width - 1)]
                     for dy, dx in ((0, 0), (0, 1), (1, 0), (1, 1))])
    valid &= np.all(np.isfinite(taps) & (taps > 0) & (taps < 1), axis=0)
    depths = inverse_depth(taps, guide.reversed_z)
    return valid, depths.min(axis=0), depths.max(axis=0)


def visibility(current, previous, source, prior, older, x, y, flow, scene_coverage):
    """Return a sparse proposal and two negative-only geometry hypotheses.

    `scene_coverage` is an external proof of scene contribution, not inferred from
    the native depth plane. False or unknown coverage may not veto composited HUD.
    Requiring both endpoints to be occluded trades recall for a stronger witness.
    """
    empty = np.zeros(x.shape, dtype=bool)
    if (not compatible(current, source, prior) or not compatible(previous, prior, older) or
            current.render_extent != previous.render_extent or current.reversed_z != previous.reversed_z or
            current.depth_origin != previous.depth_origin or current.motion_origin != previous.motion_origin or
            current.depth.shape != previous.depth.shape or current.motion.shape != previous.motion.shape or
            current.mv_scale != previous.mv_scale or current.previous_jitter != previous.jitter):
        return Evidence(np.zeros((*x.shape, 2), 'f4'), empty, empty, empty)
    width, height = current.render_extent
    grid_x, grid_y = sample_coordinates(x, y, source, current.render_extent, current.jitter)
    left, top = current.motion_origin
    crop = current.motion[top:top + height, left:left + width]
    grid_column = np.floor(grid_x.clip(0, width - 1) + .5).astype('i4')
    grid_row = np.floor(grid_y.clip(0, height - 1) + .5).astype('i4')
    native = crop[grid_row, grid_column].astype('f4')
    native *= np.array(current.mv_scale, 'f4')
    native -= np.array(current.previous_jitter, 'f4') - current.jitter
    native *= np.array((source.width / width, source.height / height), 'f4')
    proposal_valid, this_low, this_high = depth_neighbourhood(current, grid_x, grid_y)
    proposal_valid &= np.isfinite(native).all(axis=-1) & (this_high <= 1.15 * this_low) & scene_coverage

    def prior_depth(vector):
        finite = np.isfinite(vector).all(axis=-1)
        safe = np.where(finite[..., None], vector, 0.)
        endpoint_x, endpoint_y = sample_coordinates(x + safe[..., 0], y + safe[..., 1], prior,
                                                   previous.render_extent, previous.jitter)
        in_depth, low, high = depth_neighbourhood(previous, endpoint_x, endpoint_y)
        return finite & in_depth & (high <= 1.15 * low), low

    predicted_inside, predicted_low = prior_depth(native)
    valid = proposal_valid & predicted_inside
    predicted_occlusion = valid & (predicted_low > 1.35 * this_high)
    flow_and_predicted_occlusion = empty
    if flow is not None:
        flow_inside, flow_low = prior_depth(flow)
        flow_and_predicted_occlusion = predicted_occlusion & flow_inside & (flow_low > 1.35 * this_high)
    return Evidence(native, valid, predicted_occlusion, flow_and_predicted_occlusion)
