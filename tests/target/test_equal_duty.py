import unittest

import numpy as np

from equal_duty import matching_padding


class MatchingPaddingTest(unittest.TestCase):
    def test_selects_a_padding_between_distinct_thresholds(self):
        thresholds = np.array([0.375, 0.25, 0.0, 0.125])
        padding = matching_padding(thresholds, 3)
        self.assertGreaterEqual(padding, 0.25)
        self.assertLess(padding, 0.375)
        self.assertEqual(np.count_nonzero(thresholds <= padding), 3)

    def test_rejects_tied_cutoff_that_cannot_match(self):
        with self.assertRaisesRegex(ValueError, "cannot match"):
            matching_padding(np.array([0.0, 0.25, 0.25, 0.375]), 2)

    def test_rejects_an_unreachable_baseline(self):
        with self.assertRaisesRegex(ValueError, "cannot match"):
            matching_padding(np.array([0.0, 0.25]), 3)


if __name__ == "__main__":
    unittest.main()
