import unittest
from copy import deepcopy

from check_nr_present_turn import FIXTURE, present_bucket_gate


CASE_SHA = '1' * 64


def fixture(turn_rms, stop_first=.003, stop_later=.002):
    def phase(first):
        return dict(brightness_step=dict(count=20, rms=.002),
                    shade_bias_from_fresh=dict(count=15, rms=.01, p95_abs=.02),
                    light_bias_from_fresh=dict(count=15, rms=.01, p95_abs=.02),
                    contrast_error=dict(count=2, rms=.01, p95_abs=.02),
                    frame_steps=[dict(frame=first, patches=10, rms=stop_first),
                                 dict(frame=first + 1, patches=10, rms=stop_later)])

    grass_light = {size: {name: phase(first) for name, first in (
        ('stopped_before', 4), ('turn', 24), ('stopped_after', 66))} for size in ('16', '32')}
    grass_light['16']['turn']['brightness_step']['rms'] = turn_rms
    contour = dict(reveal=49080, matched=40725, near_boundary=29907, component_threshold_y=.006,
                   largest_bright_component=10, largest_dark_component=10,
                   all=dict(samples=40725, rms_y=.0012), boundary=dict(samples=29907),
                   mirrored=dict(matched=18835, reveal=dict(samples=18835), still_grass=dict(samples=18835)))
    return dict(grass_light=grass_light, actor_contour=contour,
                turn=dict(picture=dict(fresh_edit_mean=.125), far_signed_mean=.125))


class PresentBucketGateTests(unittest.TestCase):
    def setUp(self):
        self.candidate = fixture(.0047)
        self.product = fixture(.004795, .005, .004)
        self.fresh = fixture(.008, .003, .0035)

    def checks(self, output=CASE_SHA):
        return present_bucket_gate(self.candidate, self.product, self.fresh, output)

    def test_pass_at_inclusive_contour_limits_without_legacy_leaf_stats(self):
        self.assertTrue(all(row['passed'] for row in self.checks().values()))
        self.candidate['actor_contour']['all']['rms_y'] = .0012000001
        self.candidate['actor_contour']['largest_dark_component'] = 11
        self.assertFalse(self.checks()['actor_contour/all/rms_y']['passed'])
        self.assertFalse(self.checks()['actor_contour/largest_dark_component']['passed'])

    def test_turn_must_beat_product_and_absolute_cap_strictly(self):
        candidate = self.candidate['grass_light']['16']['turn']['brightness_step']
        product = self.product['grass_light']['16']['turn']['brightness_step']
        candidate['rms'] = product['rms']
        self.assertFalse(self.checks()['16/turn/brightness_step/rms']['passed'])
        product['rms'] = .006
        candidate['rms'] = .0048
        self.assertFalse(self.checks()['16/turn/brightness_step/rms']['passed'])

    def test_missing_coverage_is_not_zero_artifact(self):
        initial = deepcopy(self.candidate)
        self.candidate['actor_contour']['matched'] -= 1
        with self.assertRaisesRegex(ValueError, 'actor contour population'):
            self.checks()
        self.candidate = initial
        self.candidate['grass_light']['16']['turn']['frame_steps'].pop()
        with self.assertRaisesRegex(ValueError, 'grass frame populations'):
            self.checks()

    def test_exact_raw_and_fresh_cannot_pass_even_if_stats_look_good(self):
        for key in ('stage-original.rgba16f', 'stage-fresh.rgba16f'):
            with self.subTest(key=key):
                self.assertFalse(self.checks(FIXTURE[key])['not_raw_or_fresh']['passed'])

    def test_stop_peak_and_stop_entry_are_independent(self):
        first, later = self.candidate['grass_light']['16']['stopped_after']['frame_steps']
        first['rms'] = .0031
        checks = self.checks()
        self.assertTrue(checks['16/stopped_after/peak_frame/rms']['passed'])
        self.assertFalse(checks['16/stopped_after/first_frame/rms']['passed'])
        first['rms'], later['rms'] = .003, .0036
        checks = self.checks()
        self.assertFalse(checks['16/stopped_after/peak_frame/rms']['passed'])
        self.assertTrue(checks['16/stopped_after/first_frame/rms']['passed'])

    def test_static_brightness_distribution_and_look_cannot_regress(self):
        self.candidate['grass_light']['32']['stopped_after']['light_bias_from_fresh']['p95_abs'] = .0201
        self.candidate['turn']['far_signed_mean'] = .132
        checks = self.checks()
        self.assertFalse(checks['32/stopped_after/light_bias_from_fresh/p95_abs']['passed'])
        self.assertFalse(checks['relative_look_drift']['passed'])


if __name__ == '__main__':
    unittest.main()
