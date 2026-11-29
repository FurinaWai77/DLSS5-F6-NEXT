import unittest

import numpy as np

from render_nr_orbit import TAU, camera, scene_pose


class ScenePoseTests(unittest.TestCase):
    frames = 48
    aspect = 640 / 360

    def pose(self, route, frame):
        return scene_pose(route, frame, self.frames, self.aspect)

    def test_existing_routes_preserve_transforms(self):
        for frame in range(-1, self.frames):
            advance = -1.2 + .06 * frame
            forward, actor = self.pose('forward', frame)
            np.testing.assert_array_equal(forward, camera(0., self.aspect, advance))
            self.assertEqual(actor, advance)
            orbit, actor = self.pose('orbit', frame)
            np.testing.assert_array_equal(orbit, camera(TAU*frame/self.frames, self.aspect))
            self.assertEqual(actor, 0.)

    def test_turn_tracks_an_advancing_actor_at_each_frame(self):
        positions, headings = [], []
        for frame in range(-1, self.frames):
            transform, actor = self.pose('forward-turn', frame)
            eye = np.linalg.solve(transform[[0, 1, 3], :3], -transform[[0, 1, 3], 3])
            radial = eye[[0, 2]] - np.array([0, actor])
            headings.append(np.degrees(np.arctan2(radial[0], -radial[1])))
            positions.append(actor)
            np.testing.assert_allclose(np.linalg.norm(radial), 3.65, atol=1e-6)
            focus = transform @ [0., 1.02, actor, 1.]
            np.testing.assert_allclose(focus[:2]/focus[3], 0., atol=1e-7)
        np.testing.assert_allclose(positions, -1.2 + .06 * np.arange(-1, self.frames), atol=1e-8)
        np.testing.assert_allclose(headings, -24 + np.arange(-1, self.frames), atol=1e-5)

    def test_previous_motion_uses_both_previous_transforms(self):
        current, actor = self.pose('forward-turn', 25)
        previous, old_actor = self.pose('forward-turn', 24)

        def project(transform, world):
            clip = transform @ world
            return clip[:2]/clip[3] * [320, -180]

        local_subject = np.array([.28, .85, .14, 1.])
        current_subject = local_subject + [0, 0, actor, 0]
        previous_subject = local_subject + [0, 0, old_actor, 0]
        motion = project(previous, previous_subject) - project(current, current_subject)
        self.assertGreater(np.linalg.norm(motion), .1)
        self.assertGreater(np.linalg.norm(project(previous, current_subject) - project(previous, previous_subject)), .1)
        self.assertGreater(np.linalg.norm(project(current, previous_subject) - project(previous, previous_subject)), .1)
        for world in ([1, .4, 4, 1], [3, .4, 12, 1]):
            motion_from_camera = project(previous, world) - project(current, world)
            self.assertGreater(np.linalg.norm(motion_from_camera), 1.)


if __name__ == '__main__':
    unittest.main()
