import io
import struct
import unittest

import numpy as np

from worker import RECORD, read_grid, restore_labels, write_labels


class PipeTests(unittest.TestCase):
    def test_grid_sort_and_inverse(self):
        vox = np.array([(9, [1., -2., 0.], 110000000),
                        (2, [-1., 0., 4.], 90000000)], dtype=RECORD)
        xyz, counts, order = read_grid(io.BytesIO(vox.tobytes()), 2, 200000000)
        np.testing.assert_array_equal(xyz, [[-1, 0, 4], [1, -2, 0]])
        np.testing.assert_array_equal(counts, [90000000, 110000000])
        labels, semantic, score = restore_labels(
            np.array([5, -1]), np.array([1, 2]), np.array([0, 0, 0, 0, 0, .95]), order)
        np.testing.assert_array_equal(labels, [0, 1])
        np.testing.assert_array_equal(semantic, [2, 1])
        np.testing.assert_allclose(score, [0, .95])

    def test_invalid_input(self):
        a = np.array([(1, [1., 0., 0.], 2)], dtype=RECORD)
        for stream, n, count in [(b"", 0, 0), (a.tobytes()[:-1], 1, 2),
                                 (a.tobytes(), 1, 3), (a.tobytes()*2, 2, 4)]:
            with self.assertRaises(ValueError):
                read_grid(io.BytesIO(stream), n, count)
        a["xyz"][0, 0] = np.nan
        with self.assertRaises(ValueError):
            read_grid(io.BytesIO(a.tobytes()), 1, 2)

    def test_wire_format(self):
        out = io.BytesIO()
        write_labels(out, 3, np.array([1, 0, 1]), np.array([2, 0, 1]), np.array([0, 0.875]))
        self.assertEqual(out.getvalue(), struct.pack("<4sII3I3B2f", b"SAT2", 3, 1,
                                                        1, 0, 1, 2, 0, 1, 0, 0.875))

    def test_no_detected_trees(self):
        out = io.BytesIO()
        write_labels(out, 1, np.array([0]), np.array([1]), np.array([0.]))
        self.assertEqual(len(out.getvalue()), 21)

    def test_invalid_output_is_not_streamed(self):
        for ids, classes, score in [([2], [1], [0, 1]), ([0], [3], [0]),
                                     ([0], [0], [np.nan]), ([-1], [1], [0]), ([0], [], [0])]:
            out = io.BytesIO()
            with self.assertRaises(ValueError):
                write_labels(out, 1, np.array(ids), np.array(classes), np.array(score))
            self.assertFalse(out.getvalue())


if __name__ == "__main__":
    unittest.main()
