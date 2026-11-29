import unittest

import numpy as np

from inspect_nr_bucket_veto import partition


class VetoAuditTests(unittest.TestCase):
    def test_only_visible_previous_actor_counts_as_reveal(self):
        previous = np.array([[2, 10001, 10002, 1]])
        current = np.array([[10010, 10011, 10012, 2]])
        motion = np.zeros((1, 4, 2), 'f4')
        motion[0, :, 0] = [-1., -1., -1., 0.]
        grass, actor, valid, persistent = partition(current, previous, motion)
        np.testing.assert_array_equal(grass & actor, [[False, True, False, False]])
        np.testing.assert_array_equal(persistent, [[False, False, True, False]])
        self.assertFalse(valid[0, 0])


if __name__ == '__main__':
    unittest.main()
