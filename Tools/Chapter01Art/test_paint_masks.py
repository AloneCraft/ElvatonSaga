import json
import unittest
from paint_masks import PaintState


class PaintTest(unittest.TestCase):
    def test_reapply(self):
        geo = {"size": [3, 1], "origin": [0, 0], "spacing": 200}
        old = {"forest": bytes([200, 255, 0]), "river": bytes([0, 0, 0])}
        seen = {"forest": bytes([0, 0, 0]), "river": bytes([128, 0, 0])}
        new = {"forest": bytes([255, 255, 32]), "river": bytes([0, 0, 80])}
        result, conflicts = PaintState.start(geo, old).refresh(geo, seen, new, bytes([1, 0, 0]))
        self.assertEqual(conflicts, [0])
        self.assertEqual(result.applied, {"forest": bytes([0, 0, 32]), "river": bytes([128, 0, 80])})
        saved = json.loads(json.dumps(result.export()))
        loaded = PaintState.restore(saved)
        self.assertEqual(loaded.refresh(geo, loaded.applied, new), (result, []))
        fresh, _ = loaded.refresh(geo, loaded.applied, new, release=bytes([0, 1, 0]))
        self.assertEqual(fresh.applied["forest"], bytes([0, 255, 32]))
        with self.assertRaises(ValueError):
            loaded.refresh(dict(geo, origin=[100, 0]), seen, new)
        saved["manual"]["sha256"] = "0"*64
        with self.assertRaises(ValueError):
            PaintState.restore(saved)


if __name__ == "__main__":
    unittest.main()
