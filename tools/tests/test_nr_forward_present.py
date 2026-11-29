import json
import os
from pathlib import Path
import tempfile
import unittest

import numpy as np

from measure_nr_forward_present import GrassEdgeDetail, measure


def camera_track(actor, yaw):
    projection = np.array([[1.7, 0., 0., 0.], [0., 2.3, 0., 0.], [0., 0., -1.01, -.2], [0., 0., -1., 0.]])
    track = []
    for position, angle in zip(actor, yaw):
        centre = np.array([3.65 * np.sin(angle), 1.89, position - 3.65 * np.cos(angle)])
        ray = np.array([0., 1.02, position]) - centre
        ray /= np.linalg.norm(ray)
        right = np.cross([0., 1., 0.], ray)
        right /= np.linalg.norm(right)
        view = np.eye(4)
        view[:3, :3] = [right, np.cross(ray, right), -ray]
        view[:3, 3] = -view[:3, :3] @ centre
        track.append((projection @ view).tolist())
    return track


class GrassEdgeDetailTests(unittest.TestCase):
    def setUp(self):
        self.surface = np.array([[1, 10000, 10000, 10000], [1, 10001, 10001, 10001],
                                 [2, 10002, 10002, 10002], [3, 10003, 10003, 10003]])
        self.depth = np.where(self.surface == 10001, .008, .02)
        self.fresh = np.tile([.25, .75, .75, .75], (4, 1))

    def score(self, output, fresh=None):
        meter = GrassEdgeDetail()
        meter.frame(self.surface, self.depth, output, self.fresh, self.fresh if fresh is None else fresh)
        return meter.report()

    def test_identical_or_uniform_linear_brightness_offset_preserves_projection(self):
        for output in (self.fresh, self.fresh + .125):
            for band in self.score(output).values():
                self.assertEqual(band, dict(samples=1, fresh_gradient_energy=.25, signed_projection=1.))

    def test_half_space_blur_reduces_projection_without_counting_actor_or_stone(self):
        kernel = [.25, .5, .25]
        blurred = np.array([np.convolve(np.pad(row, 1, mode='edge'), kernel, mode='valid') for row in self.fresh])
        for band in self.score(blurred).values():
            self.assertEqual(band['samples'], 1)
            self.assertEqual(band['signed_projection'], .5)
        for band in self.score(1. - self.fresh).values():
            self.assertEqual(band['signed_projection'], -1.)

    def test_empty_band_and_zero_fresh_gradient_have_null_projection(self):
        self.depth[:] = .02
        report = self.score(self.fresh, fresh=np.full_like(self.fresh, .5))
        self.assertEqual(report['near'], dict(samples=2, fresh_gradient_energy=0., signed_projection=None))
        self.assertEqual(report['far'], dict(samples=0, fresh_gradient_energy=0., signed_projection=None))

    def test_vertical_distinct_blades_contribute_but_weak_raw_edges_do_not(self):
        self.surface = np.array([[10000, 10002], [10001, 10003]])
        self.depth = np.full((2, 2), .008)
        self.fresh = np.array([[.25, .25], [.75, .255]])
        output = np.array([[.25, .25], [.50, .255]])
        far = self.score(output)['far']
        self.assertEqual(far['samples'], 2)
        self.assertAlmostEqual(far['fresh_gradient_energy'], .495 ** 2 + .25)
        self.assertAlmostEqual(far['signed_projection'], (.495 * .245 + .125) / (.495 ** 2 + .25))


class ForwardPresentTests(unittest.TestCase):
    def setUp(self):
        folder = Path(self.enterContext(tempfile.TemporaryDirectory()))
        self.scene, self.case = folder / 'scene', folder / 'case'
        self.scene.mkdir()
        self.case.mkdir()
        self.shape = (4, 48, 64)
        steps = np.arange(self.shape[0]) * .06
        self.spec = dict(path='forward', frames=4, height=48, width=64, actor_positions=steps.tolist(), fps=30,
                         forward_units_per_second=1.8, view_projection=camera_track(steps, np.zeros(steps.size)),
                         frozen_wind=True)
        self.labels = np.full(self.shape, 10000, dtype='<u4')
        self.labels[:, :, 32:] = 10001
        self.labels[:, 18:34, 23:27] = 2
        self.labels[:, :3] = 1
        self.depth = np.full(self.shape, .02, dtype='<f4')
        self.depth[:, :, 32:] = .008
        self.motion = np.zeros((*self.shape, 2), dtype='<f2')
        self.motion[1:, :, :32, 0] = 2.
        self.motion[1:, :, 32:, 0] = 1.
        self.motion[self.labels == 2] = 0.
        self.raw = np.ones((*self.shape, 4), dtype='<f2')
        self.raw[..., :3] = (.31 + np.arange(self.shape[0]) * .03)[:, None, None, None]
        self.fresh = self.raw.copy()
        self.fresh[self.labels >= 10000, :3] += .04
        self.final = self.fresh.copy()
        self.records = '0,15,16\n1,16,17\n2,17,18\n3,18,19\n'

    def set_turn_route(self):
        yaw = np.radians(np.arange(4) - 24)
        self.spec.update(path='forward-turn', turn_start_degrees=-24, turn_degrees_per_second=30, orbit_radius=3.65,
                         camera_yaw_radians=yaw.tolist(), view_projection=camera_track(self.spec['actor_positions'], yaw))

    def write_capture(self):
        (self.scene / 'scene.json').write_text(json.dumps(self.spec), encoding='utf-8')
        self.labels.tofile(self.scene / 'surface-ids.u32')
        with (self.scene / 'grass-input.bin').open('wb') as stream:
            for colour, depth, motion in zip(self.raw, self.depth, self.motion):
                for plane in (colour, depth, motion):
                    plane.tofile(stream)
        os.link(self.scene / 'grass-input.bin', self.case / 'grass-input.bin')
        (self.case / 'stage-frames.csv').write_text(self.records, encoding='ascii')
        for name, image in (('stage-original', self.raw), ('stage-fresh', self.fresh),
                            ('stage-final', self.final), ('grass-output', self.final)):
            image.tofile(self.case / f'{name}.rgba16f')

    def test_reports_real_brightness_steps_without_inventing_reconstruction_flicker(self):
        self.write_capture()
        report = measure(self.scene, self.case)
        self.assertIsNone(report['visual_acceptance'])
        self.assertIsNone(report['hud_acceptance'])
        self.assertEqual(report['route']['path'], 'forward')
        self.assertTrue(report['route']['fixed_heading_camera'])
        self.assertEqual(report['route']['camera_yaw_sweep_degrees'], 0.)
        self.assertEqual(report['route']['actor_travel'], .18)
        self.assertGreater(report['no_edit_samples'], 0)
        self.assertEqual(report['grass']['near']['parallax']['mean_pixels'], 2.)
        self.assertEqual(report['grass']['far']['parallax']['mean_pixels'], 1.)
        self.assertEqual(report['near_minus_far_parallax'], dict(paired_frames=3, mean_pixels=1.))
        for band in report['grass'].values():
            for patches in band['patches'].values():
                self.assertGreater(patches['raw_step']['rms'], .01)
                self.assertAlmostEqual(patches['brightness_step']['rms'], patches['fresh_step']['rms'])
                self.assertAlmostEqual(patches['step_beyond_raw']['rms'], patches['fresh_step_beyond_raw']['rms'])
                self.assertEqual(patches['step_beyond_fresh']['rms'], 0.)
                self.assertEqual(patches['bias_from_fresh']['rms'], 0.)
        self.assertGreater(report['actor_contour']['matched'], 0)
        self.assertEqual(report['actor_contour']['all']['rms_y'], 0.)

    def test_separates_region_pulse_and_actor_contour(self):
        self.final[2, 18:34, 21:23, :3] += .12
        self.final[2, 4:, 34:, :3] -= .05
        self.write_capture()
        report = measure(self.scene, self.case)
        near = report['grass']['near']['patches']['16']['step_beyond_fresh']['rms']
        far = report['grass']['far']['patches']['16']['step_beyond_fresh']['rms']
        self.assertGreater(far, max(.01, near))
        self.assertGreater(report['actor_contour']['all']['rms_y'], .01)
        self.assertGreater(report['actor_contour']['largest_bright_component'], 0)

    def test_edge_detail_is_reported_per_band_from_same_evaluate(self):
        self.raw[:, :3, :, :3] = .15
        self.fresh[:, :3, :, :3] = .15
        self.final = self.fresh.copy()
        self.write_capture()
        report = measure(self.scene, self.case)
        for band in report['grass'].values():
            self.assertEqual(band['edge_detail']['samples'], 4 * 32)
            self.assertEqual(band['edge_detail']['signed_projection'], 1.)

    def test_pixels_from_other_grass_blades_are_not_persistent(self):
        for index in range(self.shape[0]):
            self.labels[index, self.labels[index] >= 10000] += 2 * index
        self.labels[self.labels == 2] = 1
        self.write_capture()
        report = measure(self.scene, self.case)
        self.assertIsNone(report['near_minus_far_parallax']['mean_pixels'])
        self.assertIsNone(report['actor_contour']['all']['rms_y'])
        for band in report['grass'].values():
            self.assertEqual(band['parallax']['same_blade_samples'], 0)
            self.assertIsNone(band['patches']['16']['step_beyond_fresh']['rms'])

    def test_rejects_capture_not_linked_to_scene(self):
        self.write_capture()
        linked = self.case / 'grass-input.bin'
        linked.unlink()
        linked.write_bytes((self.scene / 'grass-input.bin').read_bytes())
        with self.assertRaisesRegex(ValueError, 'hard-link'):
            measure(self.scene, self.case)

    def test_rejects_truncated_or_nonlinear_stage_sequence(self):
        self.write_capture()
        sequence = self.case / 'stage-frames.csv'
        for records in (self.records.replace('2,17,18', '2,16,18'), self.records[:9], self.records + '4,19,20\n'):
            sequence.write_text(records, encoding='ascii')
            with self.assertRaisesRegex(ValueError, 'same-Evaluate stage'):
                measure(self.scene, self.case)

    def test_rejects_stage_size_nonfinite_and_output_mismatch(self):
        self.write_capture()
        stage = self.case / 'stage-fresh.rgba16f'
        stage.write_bytes(stage.read_bytes()[:-1])
        with self.assertRaisesRegex(ValueError, 'wrong byte size'):
            measure(self.scene, self.case)
        corrupt = self.fresh.copy()
        corrupt[1, 18, 32, 0] = np.inf
        corrupt.tofile(stage)
        with self.assertRaisesRegex(ValueError, 'nonfinite'):
            measure(self.scene, self.case)
        self.fresh.tofile(stage)
        self.raw.tofile(self.case / 'grass-output.rgba16f')
        with self.assertRaisesRegex(ValueError, 'delivered by the host'):
            measure(self.scene, self.case)

    def test_rejects_static_actor_or_turning_camera(self):
        self.write_capture()
        scene_json = self.scene / 'scene.json'
        for change, failure in ((dict(actor_positions=[0.] * 4), 'actor translation'), (dict(path='orbit'), 'forward route'),
                                (dict(path='forward-turn'), 'yaw sweep')):
            scene_json.write_text(json.dumps({**self.spec, **change}), encoding='utf-8')
            with self.assertRaisesRegex(ValueError, failure):
                measure(self.scene, self.case)
        self.spec['view_projection'][1][0][2] += .1
        scene_json.write_text(json.dumps(self.spec), encoding='utf-8')
        with self.assertRaisesRegex(ValueError, 'heading and follow'):
            measure(self.scene, self.case)

    def test_scores_forward_turn_without_mixing_the_straight_route(self):
        self.set_turn_route()
        self.write_capture()
        report = measure(self.scene, self.case, expected_path='forward-turn')
        self.assertEqual(report['route']['path'], 'forward-turn')
        self.assertFalse(report['route']['fixed_heading_camera'])
        self.assertAlmostEqual(report['route']['camera_yaw_sweep_degrees'], 3.)
        self.assertGreater(report['grass']['near']['patches']['16']['brightness_step']['count'], 0)
        with self.assertRaisesRegex(ValueError, 'expected forward scene'):
            measure(self.scene, self.case, expected_path='forward')

    def test_rejects_false_or_tampered_forward_turn(self):
        straight_camera = self.spec['view_projection']
        self.set_turn_route()
        self.write_capture()
        scene_json = self.scene / 'scene.json'
        yaw = self.spec['camera_yaw_radians']
        actor = self.spec['actor_positions']
        for change, failure in (
            (dict(view_projection=straight_camera), 'heading and follow'),
            (dict(view_projection=camera_track(np.zeros(len(actor)), yaw)), 'heading and follow'),
            (dict(camera_yaw_radians=[angle + .1 for angle in yaw]), 'yaw sweep'),
            (dict(turn_degrees_per_second=10800, camera_yaw_radians=np.radians(np.arange(4) * 360 - 24).tolist()),
             'yaw sweep'),
            (dict(actor_positions=[position + .13 for position in actor]), 'heading and follow'),
            (dict(actor_positions=[position / 2 for position in actor]), 'actor translation'),
            (dict(path='forward'), 'cannot declare a turn'),
        ):
            with self.subTest(change=tuple(change)):
                scene_json.write_text(json.dumps({**self.spec, **change}), encoding='utf-8')
                with self.assertRaisesRegex(ValueError, failure):
                    measure(self.scene, self.case)


if __name__ == '__main__':
    unittest.main()
