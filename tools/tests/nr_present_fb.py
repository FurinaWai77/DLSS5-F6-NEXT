"""CPU-only forward/backward consistency for paired half-grid presentation flow."""

import numpy as np


def _sample_half(flow, full_x, full_y):
    height, width = flow.shape[:2]
    half_x = np.clip((full_x + .5) * .5 - .5, 0, width - 1)
    half_y = np.clip((full_y + .5) * .5 - .5, 0, height - 1)
    base_x = np.floor(half_x).astype(np.intp)
    base_y = np.floor(half_y).astype(np.intp)
    frac_x = (half_x - base_x).astype(np.float32)
    frac_y = (half_y - base_y).astype(np.float32)
    next_x = np.minimum(base_x + 1, width - 1)
    next_y = np.minimum(base_y + 1, height - 1)
    result = np.zeros(np.broadcast_shapes(full_x.shape, full_y.shape) + (2,), dtype=np.float32)
    valid = np.ones(result.shape[:-1], dtype=bool)
    for tap_x, weight_x in ((base_x, 1 - frac_x), (next_x, frac_x)):
        for tap_y, weight_y in ((base_y, 1 - frac_y), (next_y, frac_y)):
            value = flow[tap_y, tap_x, :2].astype(np.float32)
            weight = weight_x * weight_y
            finite = np.all(np.isfinite(value), axis=-1)
            valid &= (weight == 0) | finite
            result += np.where(finite[..., None], value, 0) * weight[..., None]
    return result, valid


def _dilate(mask, radius):
    if radius == 0:
        return mask
    height, width = mask.shape
    padded = np.pad(mask, radius, constant_values=False)
    result = np.zeros_like(mask)
    for row in range(2 * radius + 1):
        for column in range(2 * radius + 1):
            result |= padded[row:row + height, column:column + width]
    return result


def build_fb(backward_half, forward_prev_half, *, threshold_px=1.5, relative=.1, dilation=1):
    """Return float32 full-grid backward XY, bool usable, and float32 confidence.

    Both half-grid inputs are matching (H/2, W/2, 2+) arrays with XY measured in
    full-picture pixels. Backward lives on current t and maps to previous t-1;
    forward_prev lives on t-1 and maps to t. None means unavailable and fails closed.
    The acceptance radius is threshold_px + relative * max of the two vector
    lengths. Dilate vetoes by a square radius in full pixels. Returned confidence
    is a normalized consistency margin, not a probability or texture confidence.
    """
    backward_half = np.asarray(backward_half)
    if (backward_half.ndim != 3 or backward_half.shape[-1] < 2 or
            not all(backward_half.shape[:2]) or not np.issubdtype(backward_half.dtype, np.number) or
            np.iscomplexobj(backward_half)):
        raise ValueError('expected a nonempty half-grid backward array with at least two real channels')
    if (not np.isfinite(threshold_px) or threshold_px <= 0 or not np.isfinite(relative) or relative < 0 or
            not isinstance(dilation, (int, np.integer)) or dilation < 0):
        raise ValueError('require a positive finite threshold, nonnegative baseline expansion and integer dilation')
    height, width = (extent * 2 for extent in backward_half.shape[:2])
    if dilation >= min(height, width):
        raise ValueError('dilation radius must fit the picture')
    full_y, full_x = np.ogrid[:height, :width]
    full_y, full_x = full_y.astype(np.float32), full_x.astype(np.float32)
    backward, backward_valid = _sample_half(backward_half, full_x, full_y)
    backward[~backward_valid] = np.nan
    if forward_prev_half is None:
        return backward, np.zeros((height, width), dtype=bool), np.zeros((height, width), dtype=np.float32)
    forward_prev_half = np.asarray(forward_prev_half)
    if (forward_prev_half.ndim != 3 or forward_prev_half.shape[:2] != backward_half.shape[:2] or
            forward_prev_half.shape[-1] < 2 or not np.issubdtype(forward_prev_half.dtype, np.number) or
            np.iscomplexobj(forward_prev_half)):
        raise ValueError('expected corresponding previous-frame half-grid extent and two real channels')
    previous_x = full_x + backward[..., 0]
    previous_y = full_y + backward[..., 1]
    eligible = backward_valid & (previous_x >= 0) & (previous_x <= width - 1) & (previous_y >= 0) & (previous_y <= height - 1)
    forward, forward_valid = _sample_half(forward_prev_half, np.where(eligible, previous_x, 0),
                                          np.where(eligible, previous_y, 0))
    return_x = previous_x + forward[..., 0]
    return_y = previous_y + forward[..., 1]
    eligible &= (return_x >= 0) & (return_x <= width - 1) & (return_y >= 0) & (return_y <= height - 1)
    closure = np.hypot(backward[..., 0] + forward[..., 0], backward[..., 1] + forward[..., 1])
    speed = np.maximum(np.hypot(backward[..., 0], backward[..., 1]), np.hypot(forward[..., 0], forward[..., 1]))
    allowance = threshold_px + relative * speed
    usable = ~_dilate(~(eligible & forward_valid & np.isfinite(closure) & (closure < allowance)), dilation)
    confidence = np.zeros((height, width), dtype=np.float32)
    confidence[usable] = 1 - closure[usable] / allowance[usable]
    return backward, usable, confidence
