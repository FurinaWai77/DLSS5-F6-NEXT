import unittest

import numpy as np

from nr_actor_contour import ActorContour


def encode(linear):
    return 1.055 * np.power(linear, 1. / 2.4) - .055


class ActorContourTests(unittest.TestCase):
    def setUp(self):
        self.shape = (24, 40)
        self.linear = np.full((*self.shape, 3), .25, dtype='f4')
        self.source = encode(self.linear)
        self.grass = np.ones(self.shape, dtype=bool)
        self.projection = self.grass.copy()
        self.actor = np.zeros(self.shape, dtype=bool)
        self.actor[7:17, 14:26] = True
        self.depth = np.ones(self.shape, dtype='f4')

    def score(self, final, meter=None):
        if meter is None:
            meter = ActorContour()
        return meter.add(self.source, self.source, encode(final), self.depth,
                         self.grass, self.actor, self.projection)

    def test_whole_grass_shift_is_not_a_silhouette(self):
        for final in (self.linear, self.linear + .018):
            report = self.score(final)
            self.assertEqual(report['matched'], 120)
            self.assertEqual(report['coverage'], 1.)
            self.assertEqual(report['near_boundary'], 112)
            self.assertEqual(report['all']['rms_y'], 0.)
            self.assertEqual(report['all']['chroma_rms'], 0.)

    def test_signed_silhouettes_and_mirrored_still_grass(self):
        meter = ActorContour()
        for amount in (.018, -.018):
            final = self.linear.copy()
            final[self.actor] += amount
            report = self.score(final, meter)
            self.assertAlmostEqual(report['all']['signed_y'], amount, places=6)
            detected, other = ('bright', 'dark') if amount > 0. else ('dark', 'bright')
            self.assertAlmostEqual(report['all'][f'{detected}_p99'], abs(amount), places=6)
            self.assertEqual(report['all'][f'{other}_rms'], 0.)
            mirrored = report['mirrored']
            self.assertGreater(mirrored['matched'], 0)
            self.assertEqual(mirrored['matched'], mirrored['still_grass']['samples'])
            self.assertEqual(mirrored['still_grass']['rms_y'], 0.)
            self.assertAlmostEqual(mirrored['reveal']['rms_y'], abs(amount), places=6)
        combined = meter.summary()
        self.assertEqual(combined['matched'], 240)
        self.assertAlmostEqual(combined['all']['signed_y'], 0., places=6)
        self.assertAlmostEqual(combined['all']['rms_y'], .018, places=6)
        self.assertAlmostEqual(combined['all']['bright_rms'], .018 / np.sqrt(2), places=6)
        self.assertAlmostEqual(combined['all']['dark_rms'], .018 / np.sqrt(2), places=6)

    def test_zero_luminance_chroma_remains_visible(self):
        final = self.linear.copy()
        final[self.actor] += [.02, -.02 * .2126 / .7152, 0.]
        result = self.score(final)['all']
        self.assertAlmostEqual(result['rms_y'], 0., places=6)
        self.assertGreater(result['chroma_p99'], .025)

    def test_unmatched_depth_and_invalid_projection_do_not_score_zero(self):
        self.depth[~self.actor] = .5
        report = self.score(self.linear)
        self.assertEqual(report['reveal'], 120)
        self.assertEqual(report['matched'], 0)
        self.assertEqual(report['coverage'], 0.)
        self.assertIsNone(report['all']['rms_y'])
        self.assertIsNone(report['mirrored']['still_grass']['rms_y'])
        self.projection[self.actor] = False
        report = self.score(self.linear)
        self.assertEqual(report['reveal'], 0)
        self.assertIsNone(report['coverage'])

    def test_mirror_outside_projection_is_not_a_grass_control(self):
        self.projection[:] = False
        self.actor[:] = False
        self.actor[10, 12] = True
        self.projection[10, [12, 14]] = True
        report = self.score(self.linear)
        self.assertEqual(report['matched'], 1)
        self.assertEqual(report['mirrored']['matched'], 0)
        self.projection[10, 16] = True
        self.assertEqual(self.score(self.linear)['mirrored']['matched'], 1)

    def test_signed_components_join_diagonals_but_not_opposite_sign(self):
        mask = np.zeros(self.shape, dtype=bool)
        mask[7, 14] = mask[8, 15] = mask[9, 16] = True
        mask[8, 14] = mask[9, 15] = True
        mask[10, 17] = True
        self.actor = mask
        final = self.linear.copy()
        final[[7, 8, 9], [14, 15, 16]] += .008
        final[[8, 9], [14, 15]] -= .008
        final[10, 17] += .005
        meter = ActorContour()
        report = self.score(final, meter)
        self.assertEqual(report['component_threshold_y'], .006)
        self.assertEqual(report['largest_bright_component'], 3)
        self.assertEqual(report['largest_dark_component'], 2)
        self.score(self.linear, meter)
        self.assertEqual(meter.summary()['largest_bright_component'], 3)
        self.assertEqual(meter.summary()['largest_dark_component'], 2)


if __name__ == '__main__':
    unittest.main()
