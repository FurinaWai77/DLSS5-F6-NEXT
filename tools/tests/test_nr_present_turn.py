import math
import unittest

import numpy as np

from check_nr_present_turn import quality_gate
from measure_nr_turn import check_picture_contract, fresh_blend_gap, luma


class PresentTurnGateTests(unittest.TestCase):
    def setUp(self):
        self.turn = {
            'picture': dict(output_leaf_rms=.01045, output_screen_rms=.001185,
                            fresh_edit_mean=.02, leaf_samples=369108),
            'actor_to_ground': dict(rms=.000927, samples=49080), 'far_signed_mean': .02,
        }

    def test_boundary_is_accepted(self):
        self.assertTrue(all(check['passed'] for check in quality_gate(self.turn).values()))

    def test_final_pixels_not_residual_or_raw(self):
        self.turn['picture'].update(output_leaf_rms=.014, raw_leaf_rms=0.)
        self.turn['far_same_leaf'] = {'rms': 0.}
        self.assertFalse(quality_gate(self.turn)['final_leaf_rms']['passed'])

    def test_screen_and_reveal_cannot_compensate_each_other(self):
        for field, name, metric, limit in [('picture', 'output_screen_rms', 'screen_mean_delta_rms', .001185),
                                            ('actor_to_ground', 'rms', 'actor_reveal_rms', .000927)]:
            for value in [limit + 1e-9, None, math.nan, math.inf, -1.]:
                with self.subTest(field=name, value=value):
                    self.turn[field][name] = value
                    self.assertFalse(quality_gate(self.turn)[metric]['passed'])

    def test_look_missing_reversed_or_nonfinite(self):
        for fresh, output in [(0., 0.), (None, .02), (.02, 0.), (.02, -.02), (.02, math.nan)]:
            with self.subTest(fresh=fresh, output=output):
                self.turn['picture']['fresh_edit_mean'] = fresh
                self.turn['far_signed_mean'] = output
                self.assertFalse(quality_gate(self.turn)['relative_look_drift']['passed'])

    def test_missing_samples_do_not_pass(self):
        for field, name in [('actor_to_ground', 'samples'), ('picture', 'leaf_samples')]:
            with self.subTest(field=field):
                self.turn[field][name] -= 1
                with self.assertRaisesRegex(ValueError, 'sample population'):
                    quality_gate(self.turn)
                self.turn[field][name] += 1

    def test_no_edit_and_alpha_remain_bit_exact(self):
        raw = np.zeros((1, 2, 4), dtype='<f2')
        fresh = raw.copy()
        fresh[0, 1, 1] = .5
        result = fresh.copy()
        result[0, 1, 1] = .375
        self.assertEqual(check_picture_contract(raw, fresh, result), 1)
        for index, value, failure in [((0, 0, 2), .01, 'no NR edit'), ((0, 1, 3), .5, 'alpha'),
                                      ((0, 1, 0), math.inf, 'nonfinite')]:
            with self.subTest(failure=failure):
                changed = result.copy()
                changed[index] = value
                with self.assertRaisesRegex(ValueError, failure):
                    check_picture_contract(raw, fresh, changed)

    def test_fixed_and_overlapping_rgb_boxes(self):
        pixels = np.array([[0., 0., 0., 1.], [1., 1., 1., 0.], [1., 0., 0., 1.],
                           [0., 1., 0., 0.], [.9, .9, 0., 1.]], dtype='<f2')
        black, white, red, green, yellow = pixels
        self.assertAlmostEqual(float(fresh_blend_gap(black, black, white, white)), 1., places=6)
        self.assertGreater(luma(yellow), luma(green))
        self.assertEqual(float(fresh_blend_gap(red, green, yellow, yellow)), 0.)
        gap = fresh_blend_gap(pixels, pixels, white, white)
        np.testing.assert_allclose(gap, luma(white) - luma(pixels), atol=1e-7)


if __name__ == '__main__':
    unittest.main()
