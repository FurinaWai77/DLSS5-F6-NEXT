import unittest

import numpy as np

from nr_bucket_prototype import BrightnessBuckets, LUMA, decode, encode, hard_distrust


class TestBrightnessBuckets(unittest.TestCase):
    def setUp(self):
        self.shape = (32, 48)
        self.bucket = BrightnessBuckets(self.shape)
        self.guide = dict(flow=np.zeros((*self.shape, 2), dtype='f4'), usable=np.ones(self.shape, dtype=bool),
                          confidence=np.ones(self.shape, dtype='f4'))

    def picture(self, value, alpha=.67):
        output = np.full((*self.shape, 4), value, dtype='<f2')
        output[..., 3] = alpha
        return output

    def equal(self, left, right):
        np.testing.assert_array_equal(left.view('<u2'), right.view('<u2'))

    def test_stabilizes_final_brightness_not_only_edit(self):
        raw_first = self.picture(encode(.140))
        raw_second = self.picture(encode(.145))
        first = self.picture(encode(.190))
        second = self.picture(encode(.195))
        seeded, _ = self.bucket.frame(raw_first, first)
        self.equal(seeded, first)
        settled, stats = self.bucket.frame(raw_second, second, **self.guide)
        self.assertTrue(np.all(settled[..., :3] < second[..., :3]))
        self.assertTrue(np.all(settled[..., :3] > raw_second[..., :3]))
        self.assertGreater(stats['modified_pixels'], 0)
        self.equal(settled[..., 3], second[..., 3])

    def test_coherent_rising_and_falling_light_steps_keep_fresh(self):
        for raw_now, raw_then, fresh_now, fresh_then in ((.47, .40, .53, .46), (.40, .47, .46, .53)):
            self.bucket.reset()
            self.bucket.frame(self.picture(raw_then), self.picture(fresh_then))
            fresh = self.picture(fresh_now)
            output, stats = self.bucket.frame(self.picture(raw_now), fresh, **self.guide)
            self.equal(output, fresh)
            self.assertGreater(stats['light_follow_pixels'], 0)

    def test_forbidden_disocclusion_and_zero_edit_hud_copy_fresh(self):
        raw = self.picture(.40)
        seed = self.picture(.46)
        fresh = self.picture(.49)
        raw[9:13, 13:20] = fresh[9:13, 13:20]
        explicit = np.zeros(self.shape, dtype=bool)
        explicit[14:21, 2:10] = True
        self.guide['usable'][7:11, 8:12] = False
        self.guide['flow'][16:24, 30:35, 0] = 100
        self.guide['confidence'][25:29, 12:19] = 0
        self.bucket.frame(raw, seed)
        output, _ = self.bucket.frame(raw, fresh, protected=explicit, **self.guide)
        self.equal(output[9:13, 13:20], fresh[9:13, 13:20])
        self.equal(output[explicit], fresh[explicit])
        self.equal(output[~self.guide['usable']], fresh[~self.guide['usable']])
        self.equal(output[16:24, 30:35], fresh[16:24, 30:35])
        self.equal(output[25:29, 12:19], fresh[25:29, 12:19])
        self.assertNotEqual(float(output[22, 24, 0]), float(fresh[22, 24, 0]))

    def test_masks_follow_the_production_four_point_mapping(self):
        mask = np.zeros((3, 3), dtype='u1')
        mask[1, 1] = 255
        result = hard_distrust(mask)
        expected = np.zeros((6, 6), dtype=bool)
        expected[1:5, 1:5] = True
        np.testing.assert_array_equal(result, expected)

    def test_forbidden_neighbours_do_not_pollute_live_pool_or_delivered_anchor(self):
        baseline = BrightnessBuckets(self.shape)
        raw = self.picture(.40)
        seed = self.picture(.45)
        fresh = self.picture(.49)
        alternate = fresh.copy()
        self.guide['usable'][3:11, 5:14] = False
        self.guide['confidence'][5:13, 17:23] = 0
        forbidden = ~self.guide['usable'] | (self.guide['confidence'] == 0)
        alternate[forbidden, :3] = .80
        self.bucket.frame(raw, seed)
        baseline.frame(raw, seed)
        observed, _ = self.bucket.frame(raw, alternate, **self.guide)
        expected, _ = baseline.frame(raw, fresh, **self.guide)
        self.equal(observed[~forbidden], expected[~forbidden])
        self.equal(observed[forbidden], alternate[forbidden])
        self.assertFalse(np.any(self.bucket.state.eligible[forbidden]))
        self.assertGreater(np.count_nonzero(observed[~forbidden] != alternate[~forbidden]), 0)
        luminance = decode(observed[..., :3].astype('f4')) @ LUMA
        active_bucket = self.bucket.state.supported
        np.testing.assert_allclose(self.bucket.state.output_luma[active_bucket], luminance[~forbidden][0], atol=1e-6)
        np.testing.assert_array_equal(self.bucket.state.output_luma, baseline.state.output_luma)

    def test_mean_preserving_contraction_leaves_raw_texture_and_balances_edit(self):
        bucket = BrightnessBuckets(self.shape, mode='mean-preserving')
        raw_value = np.indices(self.shape).sum(axis=0) % 2 * .001 + .135
        raw = self.picture(.40)
        raw[..., :3] = encode(raw_value)[..., None]
        seed = self.picture(.50)
        seed[..., :3] = encode(raw_value + .075)[..., None]
        edit = np.where(np.indices(self.shape).sum(axis=0) % 2 == 0, .04, .11)
        fresh = self.picture(.50)
        fresh[..., :3] = encode(raw_value + edit)[..., None]
        self.guide['usable'][0:4, 0:7] = False
        bucket.frame(raw, seed)
        output, stats = bucket.frame(raw, fresh, **self.guide)
        eligible = self.guide['usable']
        delivered = decode(output[..., :3].astype('f4')) @ LUMA
        current = decode(fresh[..., :3].astype('f4')) @ LUMA
        original = decode(raw[..., :3].astype('f4')) @ LUMA
        self.assertGreater(stats['modified_pixels'], 0)
        self.assertLess(np.std((delivered - original)[eligible]), .8 * np.std((current - original)[eligible]))
        for row in range(0, self.shape[0], 16):
            for col in range(0, self.shape[1], 16):
                block = (slice(row, row + 16), slice(col, col + 16))
                self.assertLess(abs(np.mean((delivered - current)[block])), .00015)
        self.equal(output[~eligible], fresh[~eligible])

    def test_mean_preserving_does_not_cancel_true_lighting_steps(self):
        bucket = BrightnessBuckets(self.shape, mode='mean-preserving')
        bucket.frame(self.picture(.40), self.picture(.46))
        fresh = self.picture(.53)
        output, _ = bucket.frame(self.picture(.47), fresh, **self.guide)
        self.equal(output, fresh)

    def test_transported_dc_damps_coherent_edit_alternation_over_static_gradient(self):
        bucket = BrightnessBuckets(self.shape, mode='transported-dc')
        yy, xx = np.indices(self.shape)
        raw_linear = .10 + .09 * xx / (self.shape[1] - 1) + .012 * yy / (self.shape[0] - 1)
        raw = self.picture(.40)
        raw[..., :3] = encode(raw_linear)[..., None]
        existing_hud = (slice(4, 8), slice(9, 15))
        forbidden = (slice(11, 15), slice(5, 10))
        self.guide['usable'][forbidden] = False
        for index in range(8):
            look = self.picture(.49)
            look[..., :3] = encode(raw_linear + (.055 if index % 2 else .025))[..., None]
            look[existing_hud] = raw[existing_hud]
            guide = self.guide if index else {}
            output, _ = bucket.frame(raw, look, **guide)
            self.equal(output[existing_hud], look[existing_hud])
            self.equal(output[forbidden], look[forbidden])
            luminance = decode(output[..., :3].astype('f4')) @ LUMA
            if index >= 2:
                self.assertLess(np.max(np.abs(np.mean((luminance - prior).reshape(2, 16, 3, 16), axis=(1, 3)))), .010)
            prior = luminance

    def test_transported_dc_coherent_light_step_is_immediate_on_gradient(self):
        for direction in (1, -1):
            bucket = BrightnessBuckets(self.shape, mode='transported-dc')
            _, xx = np.indices(self.shape)
            raw_linear = .135 + xx * .001
            for index in range(3):
                raw = self.picture(.40)
                look = self.picture(.49)
                current = raw_linear + (.035 * direction if index else 0)
                raw[..., :3] = encode(current)[..., None]
                look[..., :3] = encode(current + .035)[..., None]
                result, stats = bucket.frame(raw, look, **(self.guide if index else {}))
                if index == 1:
                    self.equal(result, look)
                    self.assertGreater(stats['light_follow_buckets'], 0)


if __name__ == '__main__':
    unittest.main()
