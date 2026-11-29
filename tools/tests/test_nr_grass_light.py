import unittest

import numpy as np

from check_nr_present_turn import grass_gate
from nr_grass_light import GrassLight


class GrassLightTests(unittest.TestCase):
    def setUp(self):
        self.base = np.repeat([[.2, .8]], 4, axis=0).repeat(4, axis=1)
        self.mask = np.ones_like(self.base, dtype=bool)

    def score(self, output, raw, fresh, prior_output, prior_raw, prior_fresh, mask=None):
        meter = GrassLight(output.shape, 4)
        meter.frame('turn', 12, self.mask, self.mask if mask is None else mask, output, raw, fresh,
                    prior_output, prior_raw, prior_fresh)
        return meter.report()['turn']

    def test_opposite_pulses_do_not_cancel(self):
        pulse = np.where(self.base < .5, .05, -.05)
        self.assertAlmostEqual(float(pulse.mean()), 0.)
        result = self.score(self.base + pulse, self.base, self.base, self.base, self.base, self.base)
        self.assertAlmostEqual(result['brightness_step']['rms'], .05)
        self.assertEqual(result['peak_frame']['frame'], 12)
        self.assertEqual(result['frame_steps'][0]['patches'], 2)
        self.assertAlmostEqual(result['frame_steps'][0]['rms'], .05)

    def test_real_light_step_is_not_nr_flicker(self):
        new_light = self.base * 1.2
        result = self.score(new_light, new_light, new_light, self.base, self.base, self.base)
        self.assertGreater(result['brightness_step']['rms'], .1)
        self.assertEqual(result['step_beyond_raw']['rms'], 0.)
        self.assertEqual(result['bias_from_fresh']['rms'], 0.)
        stale = self.score(self.base, new_light, new_light, self.base, self.base, self.base)
        self.assertGreater(stale['step_beyond_raw']['rms'], .1)
        self.assertGreater(stale['bias_from_fresh']['rms'], .1)

    def test_flattening_or_swapping_light_fails_tone(self):
        for wrong in (np.full_like(self.base, .5), 1. - self.base):
            result = self.score(wrong, self.base, self.base, wrong, self.base, self.base)
            self.assertEqual(result['brightness_step']['rms'], 0.)
            self.assertGreater(result['shade_bias_from_fresh']['signed_mean'], .29)
            self.assertLess(result['light_bias_from_fresh']['signed_mean'], -.29)
            self.assertGreater(result['contrast_error']['rms'], .59)

    def test_grass_detail_can_move_without_brightness_penalty(self):
        detail = np.indices(self.base.shape).sum(axis=0) % 2 * .04
        result = self.score(self.base + detail, self.base, self.base + .02,
                            self.base + .04 - detail, self.base, self.base + .02)
        self.assertAlmostEqual(result['brightness_step']['rms'], 0.)
        self.assertAlmostEqual(result['bias_from_fresh']['rms'], 0.)

    def test_missing_history_is_not_zero_flicker(self):
        result = self.score(*[self.base]*6, mask=~self.mask)
        self.assertNotIn('brightness_step', result)
        self.assertIsNone(result['peak_frame'])

    def test_patch_gate_ignores_leaf_detail_but_not_actor_or_local_flicker(self):
        data = self.score(*[self.base]*6)
        phases = {name: data for name in ('stopped_before', 'turn', 'stopped_after')}
        stats = dict.fromkeys(('bright_rms', 'dark_rms', 'bright_p99', 'dark_p99', 'chroma_rms', 'chroma_p99',
                               'rms_y', 'p99_abs_y'), 0.)
        contour = dict(reveal=49080, matched=40725, near_boundary=29907, all=stats, boundary=stats,
                       mirrored=dict(matched=18835, reveal=stats.copy(), still_grass=stats.copy()))
        result = dict(actor_contour=contour, turn=dict(actor_to_ground=dict(samples=49080, rms=.01), far_signed_mean=.1,
                      picture=dict(fresh_edit_mean=.1, output_leaf_rms=.9, output_screen_rms=.9, leaf_samples=369108)),
                      grass_light={'16': phases, '32': phases})
        self.assertTrue(all(check['passed'] for check in grass_gate(result, result).values()))
        contour['mirrored']['reveal']['rms_y'] = .01
        self.assertFalse(grass_gate(result, result)['actor_contour/mirrored/rms_y']['passed'])
        data['brightness_step']['rms'] = .1
        self.assertFalse(grass_gate(result, result)['16/turn/brightness_step/rms']['passed'])
        contour['near_boundary'] -= 1
        with self.assertRaisesRegex(ValueError, 'population'):
            grass_gate(result, result)


if __name__ == '__main__':
    unittest.main()
