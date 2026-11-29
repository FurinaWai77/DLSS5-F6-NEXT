"""Score brightness and colour attached to a transported actor silhouette, not leaf identity."""

import numpy as np


_RADIUS = 12
_BOUNDARY = 4
_COLOUR_LIMIT = .035
_LOG_DEPTH_LIMIT = .15
CONTOUR_COMPONENT_THRESHOLD_Y = .006
_RGB_TO_YOPP = np.array([[.2126, 1., -.5], [.7152, -1., -.5], [.0722, 0., 1.]], dtype='f4')


def _offsets(radius, step):
    return [(dy, dx) for dy in range(-radius, radius + 1, step)
            for dx in range(-radius, radius + 1, step) if 0 < dx**2 + dy**2 <= radius**2]


_MATCH_OFFSETS = _offsets(_RADIUS, 2)
_BOUNDARY_OFFSETS = _offsets(_BOUNDARY, 1)
_NEIGHBOURS = ((-1, -1), (-1, 0), (-1, 1), (0, -1), (0, 1), (1, -1), (1, 0), (1, 1))


def _linear_rgb(image, shape):
    rgb = np.asarray(image)
    if rgb.ndim != 3 or rgb.shape[:2] != shape or rgb.shape[2] not in (3, 4):
        raise ValueError('expected an RGB or RGBA image matching the depth shape')
    rgb = rgb[..., :3].astype('f4')
    return np.where(rgb <= .04045, rgb / 12.92, ((np.maximum(rgb, .04045) + .055) / 1.055) ** 2.4)


def _matches(reveal, control, raw, fresh, log_depth):
    height, width = reveal.shape
    rows, columns = np.where(reveal)
    origin = rows, columns
    origin_raw, origin_fresh, origin_depth = raw[origin], fresh[origin], log_depth[origin]
    best_score = np.full(rows.shape, np.inf, 'f4')
    best_rows, best_columns = rows.copy(), columns.copy()
    for dy, dx in _MATCH_OFFSETS:
        pair = (rows + dy).clip(0, height - 1), (columns + dx).clip(0, width - 1)
        raw_error = np.abs(raw[pair] - origin_raw).max(axis=1)
        fresh_error = np.abs(fresh[pair] - origin_fresh).max(axis=1)
        depth_error = np.abs(log_depth[pair] - origin_depth)
        score = ((raw_error + fresh_error) / _COLOUR_LIMIT + depth_error / _LOG_DEPTH_LIMIT
                 + .5 * np.hypot(dx, dy) / _RADIUS)
        improve = (control[pair] & (raw_error <= _COLOUR_LIMIT) & (fresh_error <= _COLOUR_LIMIT)
                   & (depth_error <= _LOG_DEPTH_LIMIT) & (score < best_score))
        best_score[improve] = score[improve]
        best_rows[improve], best_columns[improve] = pair[0][improve], pair[1][improve]
    found = np.isfinite(best_score)
    return (rows[found], columns[found]), (best_rows[found], best_columns[found])


def _near_boundary(silhouette, pixels):
    height, width = silhouette.shape
    near = np.zeros(pixels[0].size, dtype=bool)
    for dy, dx in _BOUNDARY_OFFSETS:
        rows, columns = pixels[0] + dy, pixels[1] + dx
        inside = (rows >= 0) & (rows < height) & (columns >= 0) & (columns < width)
        near[inside] |= ~silhouette[rows[inside], columns[inside]]
    return near


def _mirrored_control(exposed, matched, control, raw, fresh, log_depth):
    height, width = control.shape
    rows, columns = (2 * outside - inside for inside, outside in zip(exposed, matched))
    valid = (rows >= 0) & (rows < height) & (columns >= 0) & (columns < width)
    other = rows.clip(0, height - 1), columns.clip(0, width - 1)
    valid &= control[other] & (np.abs(raw[matched] - raw[other]).max(axis=1) <= _COLOUR_LIMIT)
    valid &= np.abs(fresh[matched] - fresh[other]).max(axis=1) <= _COLOUR_LIMIT
    valid &= np.abs(log_depth[matched] - log_depth[other]) <= _LOG_DEPTH_LIMIT
    return other, valid


def _largest_component(pixels, selection):
    pending = set(zip(pixels[0][selection].tolist(), pixels[1][selection].tolist()))
    largest = 0
    while pending:
        frontier = [pending.pop()]
        count = 0
        while frontier:
            row, column = frontier.pop()
            count += 1
            for dy, dx in _NEIGHBOURS:
                neighbour = row + dy, column + dx
                if neighbour in pending:
                    pending.remove(neighbour)
                    frontier.append(neighbour)
        largest = max(largest, count)
    return largest


def _distribution(values):
    result = {'samples': len(values)}
    luminance = values[:, 0]
    result['signed_y'] = float(luminance.mean(dtype='f8')) if luminance.size else None
    for name, amount in (('abs_y', np.abs(luminance)), ('bright', np.maximum(luminance, 0.)),
                         ('dark', np.maximum(-luminance, 0.)), ('chroma', np.linalg.norm(values[:, 1:], axis=1))):
        rms = float(np.sqrt(np.square(amount).mean(dtype='f8'))) if amount.size else None
        p99 = float(np.quantile(amount, .99)) if amount.size else None
        if name == 'abs_y':
            result.update(rms_y=rms, p99_abs_y=p99, peak_abs_y=float(amount.max()) if amount.size else None)
        else:
            result[f'{name}_rms'] = rms
            result[f'{name}_p99'] = p99
    return result


def _summary(reveal, all_samples, boundary_samples, mirrored_reveal, mirrored_still, bright, dark):
    return dict(reveal=reveal, matched=len(all_samples), coverage=len(all_samples) / reveal if reveal else None,
                near_boundary=len(boundary_samples), all=_distribution(all_samples),
                boundary=_distribution(boundary_samples),
                component_threshold_y=CONTOUR_COMPONENT_THRESHOLD_Y,
                largest_bright_component=bright, largest_dark_component=dark,
                mirrored=dict(matched=len(mirrored_reveal), reveal=_distribution(mirrored_reveal),
                              still_grass=_distribution(mirrored_still)))


class ActorContour:
    """Aggregate per-pixel residual contrast; bright/dark are one-sided across all matches.

    Use one instance per scoring phase. A lack of samples yields None, not zero error.
    """

    def __init__(self):
        self._reveal = 0
        self._all = []
        self._boundary = []
        self._mirrored_reveal = []
        self._mirrored_still = []
        self._bright = 0
        self._dark = 0

    def add(self, raw_rgb, fresh_rgb, final_rgb, depth, grass_mask, previous_actor_projected_mask,
            projection_valid_mask):
        """Score one frame of SDR sRGB and positive depth; masks use current-frame coordinates.

        `previous_actor_projected_mask` marks current pixels whose known background projection hits
        the old silhouette. Its transport is scoring input only, not candidate motion or prior flow.
        Match only valid projected grass against nearby non-revealed grass with similar raw/fresh/depth.
        """
        depth = np.asarray(depth, dtype='f4')
        if depth.ndim != 2 or not depth.size:
            raise ValueError('expected non-empty two-dimensional depth')
        masks = tuple(np.asarray(mask, dtype=bool) for mask in (
            grass_mask, previous_actor_projected_mask, projection_valid_mask))
        if any(mask.shape != depth.shape for mask in masks):
            raise ValueError('grass, previous silhouette and projection masks must match the depth shape')
        grass, actor, projection = masks
        silhouette = actor & projection
        reveal = grass & silhouette
        count = int(reveal.sum())
        empty = np.empty((0, 3), dtype='f4')
        if not count:
            return _summary(0, empty, empty, empty, empty, 0, 0)

        raw, fresh, final = (_linear_rgb(image, depth.shape) for image in (raw_rgb, fresh_rgb, final_rgb))
        valid_depth = np.isfinite(depth) & (depth > 0.)
        log_depth = np.log2(np.where(valid_depth, np.maximum(depth, 1e-8), 1.))
        control = grass & projection & ~silhouette & valid_depth
        exposed, matched = _matches(reveal & valid_depth, control, raw, fresh, log_depth)
        placebo, mirrored = _mirrored_control(exposed, matched, control, raw, fresh, log_depth)
        correction = final - fresh
        local = (correction[exposed] - correction[matched]) @ _RGB_TO_YOPP
        mirrored_reveal = local[mirrored]
        mirrored_still = (correction[matched] - correction[placebo])[mirrored] @ _RGB_TO_YOPP
        if not np.isfinite(local).all() or not np.isfinite(mirrored_still).all():
            raise ValueError('non-finite final RGB at a matched contour pair')
        boundary = local[_near_boundary(silhouette, exposed)]
        bright = _largest_component(exposed, local[:, 0] >= CONTOUR_COMPONENT_THRESHOLD_Y)
        dark = _largest_component(exposed, local[:, 0] <= -CONTOUR_COMPONENT_THRESHOLD_Y)
        self._reveal += count
        self._all.append(local)
        self._boundary.append(boundary)
        self._mirrored_reveal.append(mirrored_reveal)
        self._mirrored_still.append(mirrored_still)
        self._bright = max(self._bright, bright)
        self._dark = max(self._dark, dark)
        return _summary(count, local, boundary, mirrored_reveal, mirrored_still, bright, dark)

    def summary(self):
        empty = np.empty((0, 3), dtype='f4')
        groups = (self._all, self._boundary, self._mirrored_reveal, self._mirrored_still)
        return _summary(self._reveal, *(np.concatenate(group) if group else empty for group in groups),
                        self._bright, self._dark)
