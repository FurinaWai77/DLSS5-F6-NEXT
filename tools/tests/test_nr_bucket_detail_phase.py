"""Two-frame phase discriminant for the Present FB16 CPU equation reference.

Run directly to report DC and history-dependent signed detail in linear SDR.
The measured AC amplitudes are observations, not a requirement to lose detail.
"""

import json
import unittest

import numpy as np

from nr_bucket_prototype import BrightnessBuckets, LUMA, decode, encode


SHAPE = (32, 32)


def picture(linear):
    output = np.empty((*SHAPE, 4), dtype='<f2')
    output[..., :3] = encode(linear)[..., None]
    output[..., 3] = .625
    return output


def luma(image):
    return decode(image[..., :3].astype('f4')) @ LUMA


def sample():
    rows, cols = np.indices(SHAPE)
    raw_linear = np.array([.105, .128, .151, .119], dtype='f4')[cols % 4]
    phase = (1.0 - 2.0 * ((rows + cols // 2) % 2)).astype('f4')
    raw = picture(raw_linear)
    fresh = picture(raw_linear + .080)
    protected = (rows < 2) & (cols < 4)
    guide = dict(flow=np.zeros((*SHAPE, 2), dtype='f4'), usable=np.ones(SHAPE, dtype=bool),
                 confidence=np.ones(SHAPE, dtype='f4'), protected=protected)
    directions = (1.0, -1.0)
    seeds = [picture(raw_linear + .035 + sign * .012 * phase) for sign in directions]
    oracle = [picture(raw_linear + .080 + sign * .012 * phase) for sign in directions]
    outputs, initial, stats = [], [], []
    for seed in seeds:
        bucket = BrightnessBuckets(SHAPE, mode='luma')
        seeded, _ = bucket.frame(raw, seed, **guide)
        output, counters = bucket.frame(raw, fresh, **guide)
        initial.append(seeded)
        outputs.append(output)
        stats.append(counters)
    return raw, fresh, protected, phase, seeds, oracle, outputs, initial, stats


def measure(case):
    raw, fresh, protected, phase, seeds, oracle, outputs, _, stats = case
    usable = ~protected

    def differential_phase(answers):
        signed_pair = (luma(answers[0]) - luma(answers[1])) * .5
        return float((signed_pair * phase)[usable].mean())

    return dict(raw_phase=float((luma(raw) * phase)[usable].mean()),
                fresh_phase=float((luma(fresh) * phase)[usable].mean()),
                seed_phase=differential_phase(seeds),
                phase_preserving_oracle=differential_phase(oracle),
                output_history_phase=differential_phase(outputs),
                max_phase_pair_output_delta=float(np.max(np.abs(luma(outputs[0]) - luma(outputs[1])))),
                dc_correction=[float((luma(output) - luma(fresh))[usable].mean()) for output in outputs],
                guided_pixels=[item['guided_pixels'] for item in stats],
                modified_pixels=[item['modified_pixels'] for item in stats])


class TestNrBucketDetailPhase(unittest.TestCase):
    def test_discriminant_and_safe_positive_controls(self):
        case = sample()
        raw, fresh, protected, _, seeds, _, outputs, initial, stats = case
        result = measure(case)
        self.assertLess(abs(result['raw_phase']), 1e-7)
        self.assertLess(abs(result['fresh_phase']), 1e-7)
        self.assertGreater(result['seed_phase'], .010)
        self.assertGreater(result['phase_preserving_oracle'], .010)
        for seed, seeded, output, counters in zip(seeds, initial, outputs, stats):
            np.testing.assert_array_equal(seeded.view('<u2'), seed.view('<u2'))
            self.assertTrue(np.all((luma(fresh) - luma(raw))[~protected] > .075))
            self.assertEqual(counters['guided_pixels'], int((~protected).sum()))
            np.testing.assert_array_equal(output[protected].view('<u2'), fresh[protected].view('<u2'))
            np.testing.assert_array_equal(output[..., 3].view('<u2'), fresh[..., 3].view('<u2'))
        self.assertTrue(all(-.05 < value < -.02 for value in result['dc_correction']))


if __name__ == '__main__':
    print(json.dumps(measure(sample()), indent=2), flush=True)
    unittest.main()
