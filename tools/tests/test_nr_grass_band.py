import unittest

import numpy as np

from measure_nr_grass_band import OFFSETS, components, interpolate, reduce_stages, segment_steps


class TestGrassBand(unittest.TestCase):
    def test_geometric_registration_erases_injected_camera_translation(self):
        rows, cols = np.indices((28, 28))
        before = rows * 5. + cols * .2
        after = (rows - 2.) * 5. + (cols + 3.) * .2
        probes = np.asarray([[8.5, 11.25], [12., 15.]])
        np.testing.assert_allclose(interpolate(before, probes), interpolate(after, probes + (-3., 2.)))
        self.assertGreater(np.max(abs(interpolate(before, probes) - interpolate(after, probes))), 1.)

    def test_output_edge_can_move_without_being_reselected(self):
        profile = lambda offset: .13 + .17 / (1. + np.exp(-(OFFSETS - offset)))
        raw = np.stack([profile(0.), profile(0.)])[:, None, :]
        shifted = np.stack([profile(0.), profile(1.25)])[:, None, :]
        stage = reduce_stages({'raw': components(raw), 'shifted': components(shifted)},
                              np.ones((2, 1), dtype=bool), [(0, 1)])['stages']
        self.assertGreater(stage['shifted']['stepBeyondRawRms']['position'], 1.)
        self.assertEqual(stage['raw']['stepBeyondRawRms']['position'], 0.)
        self.assertGreater(stage['shifted']['gradientProjectionOnRaw'], .8)

    def test_flat_temporal_control_exposes_lost_contrast_and_position(self):
        bright = np.stack((.13 + .15 / (1. + np.exp(-OFFSETS)), .13 + .20 / (1. + np.exp(-OFFSETS))))[:, None, :]
        raw = np.repeat(bright[:1], 2, axis=0)
        flat = np.full_like(bright, .12)
        stage = reduce_stages({'raw': components(raw), 'fresh': components(bright), 'flat': components(flat)},
                              np.ones((2, 1), dtype=bool), [(0, 1)])['stages']
        self.assertEqual(stage['flat']['stepBeyondRawRms']['bright'], 0.)
        self.assertGreater(stage['fresh']['stepBeyondRawRms']['bright'], .04)
        self.assertEqual(stage['flat']['levelMean']['contrast'], 0.)
        self.assertEqual(stage['flat']['gradientProjectionOnRaw'], 0.)
        self.assertEqual(stage['flat']['positionUnavailableOnGeometry'], 1)
        self.assertIsNone(stage['flat']['stepBeyondRawRms']['position'])

    def test_segments_do_not_cross_motion_or_warmup_transitions(self):
        poses = np.asarray([[0., 0.], [0., 0.], [0., 0.], [0., 0.], [1., 0.], [2., 0.],
                            [2., 2.], [2., 3.], [3., 4.], [4., 5.]])
        segments = [dict(name=name, scored=name != 'warmup', frame_start=start, frame_stop=stop) for name, start, stop in
                    [('warmup', 0, 2), ('still', 2, 4), ('yaw', 4, 6),
                     ('forward', 6, 8), ('forward-turn', 8, 10)]]
        self.assertEqual(segment_steps(poses, segments, 2), {'stationary': [(2, 3)], 'turn': [(4, 5)],
                                                            'forward': [(6, 7)], 'forward-turn': [(8, 9)]})


if __name__ == '__main__':
    unittest.main()
