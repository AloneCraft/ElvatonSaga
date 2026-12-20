"""円形ブラシの強さ、座標、境界、川の重ね合わせを確認する。"""
import unittest
from pathlib import Path
from ground_chapter import read
from surface import Surface, ground_area, rivers, terrain


class TestSurface(unittest.TestCase):
    def setUp(self):
        self.geo = terrain({"sizeM": 16, "gridSpacingM": 2})

    def test_circle(self):
        s = Surface(self.geo)
        s.stroke([(0,0)],4,4)
        self.assertEqual(list(s.weights[36:45]), [0,0,0,128,255,128,0,0,0])
        s.stroke([(0,0)],1,0,erase=True)
        self.assertEqual(s.weights[40],0)
        self.assertEqual(s.weights[39],128)

    def test_coordinates_and_edges(self):
        s = Surface(self.geo)
        s.stroke([(-8,8),(-8,8)],3,0,.5)
        self.assertEqual([i for i,a in enumerate(s.weights) if a], [63,64,72,73])
        self.assertEqual(s.weights[72],128)

    def test_river(self):
        r = {"widthM":4, "points":[{"x":-8,"y":2},{"x":8,"y":2}]}
        one = rivers(self.geo,{"rivers":[r]})
        self.assertEqual(one,rivers(self.geo,{"rivers":[r,r]}))
        self.assertEqual(one['Riverbed'][45:54], bytes([255])*9)
        self.assertTrue(all(x<=y for x,y in zip(one['Riverbed'],one['RiverMoisture'])))
        self.assertGreater(one['RiverMoisture'][27],one['Riverbed'][27])


    def test_tile_edges(self):
        from surface import region,ground_layers
        sketch = {"rivers":[{"widthM":4,"points":[{"x":-5,"y":-8},{"x":1,"y":4}]}]}
        args = (sketch,42,[(2,3,6)],[([(5,0),(7,4)],2)],[],[])
        whole,_=ground_layers(self.geo,*args)
        for box in [(-8,-8,0,8),(0,-8,8,8)]:
            tile,(a,b,w,h)=region(self.geo,box)
            part,_=ground_layers(tile,*args)
            for name,data in part.items():
                for y in range(h):
                    start=(y+b)*9+a
                    self.assertEqual(data[y*w:y*w+w],whole[name][start:start+w])

    def test_exclusions(self):
        from surface import ground_layers,street_lines
        town={"center":{"x":2,"y":-4},"yawDeg":90,"streets":[
              {"widthM":2,"points":[{"x":0,"y":0},{"x":8,"y":0}]}]}
        layers,excluded=ground_layers(self.geo,{"rivers":[]},7,[(0,0,7)],
            street_lines(town),[(-6,-6,1,1)],[(0,6,1)])
        for i in [10,41,67]:
            self.assertEqual(excluded[i],1)
            self.assertEqual(layers["ForestFloor"][i]+layers["Meadow"][i],0)
        self.assertGreater(layers["ForestFloor"][39],0)
        self.assertGreater(layers["Meadow"][-1],0)

    def test_area_on_another_world(self):
        world_dir = Path(__file__).resolve().parents[2] / 'WorldData/T1'
        world = read(world_dir/'world.json')
        sketch = read(world_dir/'sketch.json')
        bounds = (-30,-180,30,-120)
        geo,rect,layers,excluded = ground_area(
            world,sketch,bounds,trees=(),streets=(),buildings=(),keep_clear=(),edge_fade_m=6)
        self.assertEqual(geo,dict(origin=[-30., -180.],size=[61,61],spacing=1.))
        self.assertEqual(rect,(1986,1836,61,61))
        self.assertEqual(len(layers),6)
        self.assertTrue(all(weights[:61]==bytes(61) and weights[-61:]==bytes(61) for weights in layers.values()))
        river_center = 30*61+30
        self.assertEqual(layers['Riverbed'][river_center],255)
        self.assertEqual(layers['Meadow'][river_center],0)
        self.assertGreater(layers['BankGrowth'].count(0),0)
        self.assertGreater(max(layers['BankGrowth']),0)
        self.assertEqual(excluded,bytes(61*61))

    def test_settlement_profile_adds_cover_without_spilling_into_protected_ground(self):
        world = {"sizeM": 16, "gridSpacingM": 2, "seed": 42}
        town = {"center": {"x": 0, "y": 0}, "radiusM": 7, "seed": 81}
        river = {"widthM": 2, "points": [{"x": -8, "y": -6}, {"x": 8, "y": -6}]}
        sketch = {"rivers": [river]}
        bounds = (-8, -8, 8, 8)
        inputs = dict(trees=(), streets=([[(0, -8), (0, 8)], 2],),
                      buildings=((-4, 2, 1, 1),), keep_clear=(), edge_fade_m=2)
        profile = {"density": 1, "patchSizeM": 4, "edgeFadeM": 2}
        _, _, ordinary, excluded = ground_area(world, sketch, bounds, **inputs)
        _, _, dense, new_excluded = ground_area(world, sketch, bounds, **inputs,
                                               settlement=(town, profile))
        self.assertEqual(excluded, new_excluded)
        for key in ordinary.keys() - {"Meadow"}:
            self.assertEqual(ordinary[key], dense[key])
        changed = [i for i, (before, after) in enumerate(zip(ordinary["Meadow"], dense["Meadow"]))
                   if before != after]
        self.assertTrue(changed)
        for i in changed:
            self.assertGreater(dense["Meadow"][i], ordinary["Meadow"][i])
            self.assertFalse(excluded[i] or ordinary["Riverbed"][i] or ordinary["Trail"][i] >= 72)
            y, x = divmod(i, 9)
            self.assertLess((x * 2 - 8) ** 2 + (y * 2 - 8) ** 2, town["radiusM"] ** 2)
        _, _, disabled, _ = ground_area(world, sketch, bounds, **inputs,
                                       settlement=(town, dict(profile, density=0)))
        self.assertEqual(ordinary, disabled)

if __name__ == '__main__':
    unittest.main()
