import unittest

import numpy as np

from nr_present_fb import build_fb


class ForwardBackwardTests(unittest.TestCase):
    def test_constant_translation_in_full_pixel_units(self):
        backward_half = np.zeros((4, 6, 4), dtype=np.float16)
        forward_half = np.zeros_like(backward_half)
        backward_half[..., 0] = -2
        forward_half[..., 0] = 2
        vectors, usable, confidence = build_fb(backward_half, forward_half, dilation=1)
        self.assertEqual(vectors.shape, (8, 12, 2))
        np.testing.assert_array_equal(vectors[..., 0], -2)
        self.assertFalse(usable[:, :3].any())
        self.assertTrue(usable[:, 3:].all())
        np.testing.assert_array_equal(confidence, usable.astype(np.float32))

    def test_matches_forward_on_previous_projected_grid(self):
        backward_half = np.zeros((4, 8, 2), dtype=np.float16)
        forward_half = np.zeros_like(backward_half)
        backward_half[..., 0] = -4
        forward_half[:, :2, 0] = 4
        _, usable, confidence = build_fb(backward_half, forward_half, threshold_px=.2, relative=0, dilation=0)
        self.assertTrue(usable[3, 5])
        self.assertEqual(confidence[3, 5], 1)
        self.assertFalse(usable[3, 8])

    def test_invalid_forward_and_missing_pair_fail_closed(self):
        backward_half = np.zeros((4, 4, 2), dtype=np.float16)
        forward_half = np.zeros_like(backward_half)
        forward_half[1, 1] = np.nan
        _, usable, confidence = build_fb(backward_half, forward_half, dilation=0)
        self.assertFalse(usable[2, 2])
        self.assertTrue(usable[7, 7])
        self.assertEqual(confidence[2, 2], 0)
        _, usable_missing, confidence_missing = build_fb(backward_half, None)
        self.assertFalse(usable_missing.any())
        self.assertFalse(confidence_missing.any())

    def test_opposite_frame_or_sign_is_inconsistent(self):
        flow = np.zeros((2, 4, 2), dtype=np.float16)
        flow[..., 0] = 2
        _, usable, _ = build_fb(flow, flow, dilation=0)
        self.assertFalse(usable.any())

    def test_outside_return_is_unsafe_even_when_closure_cost_is_small(self):
        backward_half = np.zeros((2, 4, 2), dtype=np.float16)
        forward_half = np.zeros_like(backward_half)
        forward_half[..., 0] = -.5
        _, usable, _ = build_fb(backward_half, forward_half, dilation=0)
        self.assertFalse(usable[:, 0].any())
        self.assertTrue(usable[:, 1:].all())


if __name__ == '__main__':
    unittest.main()
