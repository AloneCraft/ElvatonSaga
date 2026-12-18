import unittest

from pcg_groundcover import candidates, patch_candidates


class GroundcoverTests(unittest.TestCase):
    def test_paint_exclusion_and_stability(self):
        geometry = {'origin': [-10, -10], 'size': [21, 21], 'spacing': 1}
        empty = bytes(441)
        forest = bytes([255])*441
        layers = dict(ForestFloor=forest, BankGrowth=empty, Meadow=empty, Riverbed=empty, Trail=empty)
        anchors = [(-4, -4), (4, 4)]
        original = list(candidates(geometry, layers, empty, anchors))
        self.assertTrue(original)
        self.assertEqual(original, list(candidates(geometry, layers, empty, anchors[::-1])))
        for layer in ('Trail', 'Riverbed'):
            self.assertEqual([], list(candidates(geometry, {**layers, layer: forest}, empty, anchors)))
        self.assertEqual([], list(candidates(geometry, layers, bytes([1])*441, anchors)))
        self.assertEqual([], list(candidates(geometry, {**layers, 'ForestFloor': empty}, empty, anchors)))
        local = list(candidates(geometry, layers, empty, anchors, [(-4, -4, 4)]))
        self.assertTrue(local)
        self.assertEqual(local, list(candidates(geometry, layers, empty, anchors[1:])))

    def test_meadow_patches_preserve_unpainted_positions(self):
        geometry = {'origin': [-20, -20], 'size': [41, 41], 'spacing': 1}
        empty = bytes(41**2)
        dense = bytes([255])*len(empty)
        layers = dict(ForestFloor=empty, BankGrowth=empty, Meadow=dense, Riverbed=empty, Trail=empty)
        patches = [(-5, 0, 11), (4, 3, 9)]
        original = list(patch_candidates(geometry, layers, empty, patches))
        self.assertGreater(len(original), 100)
        self.assertEqual(original, list(patch_candidates(geometry, layers, empty, patches[::-1])))
        strip = bytes(255 if index % 41 > 20 else 0 for index in range(len(empty)))
        retained = [row for row in original if round(row[1]+20) <= 20]
        for layer in ('Trail', 'Riverbed'):
            with self.subTest(layer=layer):
                self.assertEqual(retained, list(patch_candidates(geometry, {**layers, layer: strip}, empty, patches)))
        self.assertEqual(retained, list(patch_candidates(geometry, layers, strip, patches)))
