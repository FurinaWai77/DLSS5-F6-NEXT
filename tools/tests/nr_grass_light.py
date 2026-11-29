"""Patch-scale grass luminance measurements in linear SDR light, for offline scoring only."""

import numpy as np


def distribution(samples):
    values = np.concatenate(samples) if samples else np.empty(0)
    return dict(count=values.size, rms=float(np.sqrt(np.mean(values**2))) if values.size else None,
                p95_abs=float(np.quantile(np.abs(values), .95)) if values.size else None,
                signed_mean=float(values.mean()) if values.size else None)


class GrassLight:
    def __init__(self, shape, tile):
        rows, cols = np.indices(shape)
        self.tiles = rows // tile * ((shape[1] + tile - 1) // tile) + cols // tile
        self.area = np.bincount(self.tiles.ravel())
        self.phases = {}
        self.peaks = {}
        self.frame_steps = {}

    def means(self, mask, images):
        ids = self.tiles[mask]
        count = np.bincount(ids, minlength=self.area.size)
        valid = count >= np.maximum(4, self.area * .25)
        return [np.bincount(ids, weights=image[mask], minlength=count.size)[valid] / count[valid] for image in images]

    def frame(self, phase, frame_index, grass, persistent, output, raw, fresh, prior_output, prior_raw, prior_fresh):
        values = self.phases.setdefault(phase, {})

        def add(key, data):
            if data.size:
                values.setdefault(key, []).append(data)

        out_step, raw_step, fresh_step = self.means(persistent,
            (output - prior_output, raw - prior_raw, fresh - prior_fresh))
        add('brightness_step', out_step)
        add('raw_step', raw_step)
        add('fresh_step', fresh_step)
        add('step_beyond_raw', out_step - raw_step)
        add('fresh_step_beyond_raw', fresh_step - raw_step)
        if out_step.size:
            rms = float(np.sqrt(np.mean(out_step**2)))
            self.frame_steps.setdefault(phase, []).append(dict(frame=frame_index, patches=out_step.size, rms=rms))
            if phase not in self.peaks or rms > self.peaks[phase]['rms']:
                self.peaks[phase] = dict(frame=frame_index, rms=rms)

        out_mean, fresh_mean = self.means(grass, (output, fresh))
        bias = out_mean - fresh_mean
        add('bias_from_fresh', bias)
        if bias.size:
            shade, light = np.quantile(fresh_mean, [.25, .75])
            add('shade_bias_from_fresh', bias[fresh_mean <= shade])
            add('light_bias_from_fresh', bias[fresh_mean >= light])
            add('contrast_error', np.array([bias[fresh_mean >= light].mean() - bias[fresh_mean <= shade].mean()]))

    def report(self):
        return {phase: {**{key: distribution(series) for key, series in values.items()},
                        'peak_frame': self.peaks.get(phase), 'frame_steps': self.frame_steps.get(phase, [])}
                for phase, values in self.phases.items()}
