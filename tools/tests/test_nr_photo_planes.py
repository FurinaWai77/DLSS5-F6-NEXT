import unittest

import numpy as np

from render_nr_photo_planes import HEIGHT, PHOTO_QUADS, WIDTH, basis, render


class PhotoPlanesTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        tile = np.arange(256 * 256 * 3, dtype='u1').reshape(256, 256, 3)
        cls.materials = {name: [tile] for name in PHOTO_QUADS}

    def test_static_pair_repeats_exactly(self):
        pose = (1.2, .12)
        frame, depth, motion, labels = render(self.materials, pose, pose)
        self.assertEqual(set(np.unique(labels)), set(range(5)))
        self.assertTrue(np.isinf(depth[labels == 0]).all())
        self.assertFalse(motion.any())
        np.testing.assert_array_equal(frame, render(self.materials, pose, pose)[0])

    def test_motion_reprojects_modelled_points_in_previous_camera(self):
        previous, current = (1.2, .12), (3.4, .25)
        _, depth, motion, labels = render(self.materials, current, previous)
        from render_nr_photo_planes import FOCAL
        for label in (1, 2, 3, 4):
            rows, cols = np.nonzero(labels == label)
            row, col = rows[len(rows) // 2], cols[len(cols) // 2]
            camera_point = np.array([(col + .5 - WIDTH / 2) / FOCAL,
                                     (row + .5 - HEIGHT / 2) / FOCAL, 1.]) * depth[row, col]
            world_point = basis(current[0]).T @ camera_point + [0., 2.3, current[1]]
            old = basis(previous[0]) @ (world_point - [0., 2.3, previous[1]])
            expected = old[:2] / old[2] * FOCAL + [WIDTH / 2 - .5 - col, HEIGHT / 2 - .5 - row]
            np.testing.assert_allclose(motion[row, col], expected, atol=.0001)

    def test_forward_parallax_stronger_on_near_grass(self):
        _, _, motion, labels = render(self.materials, (0., .12), (0., 0.))
        magnitudes = np.linalg.norm(motion, axis=-1)
        medians = [np.median(magnitudes[labels == label]) for label in (1, 2, 3)]
        self.assertGreater(medians[0], medians[1])
        self.assertGreater(medians[1], medians[2])


if __name__ == '__main__':
    unittest.main()
