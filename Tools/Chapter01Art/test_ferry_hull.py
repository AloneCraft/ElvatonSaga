import unittest

from ferry_hull import build_ferry, hull_width, rise


class FerryHullTests(unittest.TestCase):
    def test_continuous_side_boards_and_seats_inside_hull(self):
        lofts, boxes = [], []

        def loft(sections, material, smooth_edge=None):
            lofts.append((sections, material, smooth_edge))

        def box(center, dimensions, material):
            boxes.append((center, dimensions, material))

        build_ferry(loft, box)
        sides = [sections for sections, _, smooth in lofts if smooth == 0]
        self.assertEqual(len(sides), 12)
        for sections in sides:
            self.assertEqual(sections[0][0][0], -4)
            self.assertEqual(sections[-1][0][0], 4)
            self.assertTrue(all(b[0][0] > a[0][0] for a, b in zip(sections, sections[1:])))

        seats = [(center, dimensions) for center, dimensions, material in boxes if material == 5]
        self.assertEqual(len(seats), 2)
        for (x, _, z), (length, width, height) in seats:
            end = abs(x) + length / 2
            lower = (z - height / 2 - rise(end)) / .90
            self.assertLessEqual(width / 2, hull_width(end, lower) - .073)
