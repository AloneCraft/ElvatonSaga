import unittest
from types import SimpleNamespace
from unittest.mock import Mock, patch

from forest_floor import fingerprint
from pcg_groundcover import (
    candidates, patch_candidates, placement_identity, placement_tiles, saved_actors, settlement_candidates,
    tree_positions, update, update_settlement,
)


class GroundcoverTests(unittest.TestCase):
    def test_outside_stroke_does_not_spawn_forest_or_meadow(self):
        geometry = {'origin': [-20, -20], 'size': [41, 41], 'spacing': 1}
        empty = bytes(41**2)
        dense = bytes([255])*len(empty)
        before = dict(ForestFloor=dense, BankGrowth=empty, Meadow=dense, Riverbed=empty, Trail=empty)
        after = dict(before, Meadow=bytes([0])+dense[1:])
        with (
            patch('pcg_groundcover.saved_actors', return_value={}),
            patch('pcg_groundcover.tree_positions', return_value=[(0, 0)]),
        ):
            for patches in ((), [(0, 0, 11)]):
                with self.subTest(patches=patches):
                    ue = Mock()
                    update(ue,None,[],geometry,after,empty,(),print,patches=patches,previous_layers=before)
                    ue.get_editor_subsystem.assert_not_called()

    def test_trail_stroke_removes_only_the_forest_tile_it_covers(self):
        width = 201
        geometry = {'origin': [-100, 0], 'size': [width, 21], 'spacing': 1}
        empty = bytes(width*21)
        before = dict(ForestFloor=bytes([255])*len(empty), BankGrowth=empty,
                      Meadow=empty, Riverbed=empty, Trail=empty)
        after = dict(before,Trail=bytes(255 if i % width > 100 else 0 for i in range(len(empty))))
        anchors = [(-80,10), (80,10)]
        left, right = Mock(), Mock()
        old = {'Morning_PcgGroundcover_-2_0':left, 'Morning_PcgGroundcover_1_0':right}
        self.assertEqual(placement_tiles(candidates(geometry,before,empty,anchors)).keys(),old.keys())
        with (
            patch('pcg_groundcover.saved_actors', return_value=old),
            patch('pcg_groundcover.tree_positions', return_value=anchors),
        ):
            ue = Mock()
            update(ue,None,[],geometry,after,empty,(),print,previous_layers=before)
            api = ue.get_editor_subsystem.return_value
            api.destroy_actor.assert_called_once_with(right)
            api.spawn_actor_from_class.assert_not_called()

    def test_persisted_trees_are_read_when_render_bounds_are_unavailable(self):
        geometry = {'origin': [-100, -100], 'size': [10, 10], 'spacing': 1}
        generator = Mock()
        generator.get_class.return_value.get_name.return_value = 'EvsGeneratedActor'
        generator.get_actor_label.return_value = 'EVS_VegetationTile_Test'
        trees = Mock()
        trees.get_name.return_value = 'Veg_0_Cone'
        trees.get_instance_count.return_value = 2
        local = SimpleNamespace(x=-9600, y=-9500)
        distant = SimpleNamespace(x=-4000, y=-3500)
        trees.get_instance_transform.side_effect = [SimpleNamespace(translation=p) for p in (local, distant)]
        generator.get_components_by_class.return_value = [trees]
        ue = Mock()
        zero = SimpleNamespace(x=0, y=0)
        bounds = ue.SystemLibrary.get_component_bounds
        bounds.return_value = (zero, zero, 0)
        self.assertEqual(list(tree_positions(ue, [generator], geometry)), [(-96, -95)])

        trees.get_instance_transform.reset_mock()
        bounds.return_value = (distant, SimpleNamespace(x=20, y=30), 35)
        self.assertEqual(list(tree_positions(ue, [generator], geometry)), [])
        trees.get_instance_transform.assert_not_called()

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

    def test_settlement_cover_reserves_roads_and_fields(self):
        geometry = {'origin': [-12, -12], 'size': [25, 25], 'spacing': 1}
        empty = bytes(25**2)
        dense = bytes([240])*len(empty)
        layers = dict(Meadow=dense, Riverbed=empty, Trail=empty)
        profile = dict(stepM=.35, density=.9, edgeFadeM=3, seed=802, patches=[(0,0,10)])
        original = list(settlement_candidates(geometry,layers,empty,profile))
        self.assertGreater(len(original), 200)
        self.assertEqual(original, list(settlement_candidates(geometry,layers,empty,profile)))
        strip = bytes(255 if i%25>12 else 0 for i in range(len(empty)))
        expected = [point for point in original if round(point[1]+12)<=12
                    and not (abs(point[1]+3)<2 and abs(point[2]-1)<4)]
        fields = [(-3,1,2,4)]
        self.assertEqual(expected,list(settlement_candidates(geometry,{**layers,'Trail':strip},empty,profile,fields)))
        self.assertEqual(expected,list(settlement_candidates(geometry,layers,strip,profile,fields)))

    def test_settlement_tiles_are_owned_by_each_town(self):
        ue = Mock()
        settings = [{}, {'townId': 'TWN-000801'}, {'townId': 'TWN-000802'}]
        tiles = []
        for setting in settings:
            prefix, tag = placement_identity(settlement=setting)
            actor = Mock()
            actor.get_actor_label.return_value = prefix+'-16_-44'
            actor.get_components_by_class.return_value = []
            actor.get_actor_enable_collision.return_value = False
            tags = {tag,fingerprint(ue,actor)}
            actor.actor_has_tag.side_effect = tags.__contains__
            tiles.append(actor)
        for setting, actor in zip(settings,tiles):
            with self.subTest(setting=setting):
                self.assertEqual(saved_actors(ue,tiles,settlement=setting),{actor.get_actor_label():actor})

    def test_settlement_rebuilds_when_a_stroke_excludes_an_existing_clump(self):
        geometry = {'origin': [-12, -12], 'size': [25, 25], 'spacing': 1}
        empty = bytes(25**2)
        layers = dict(Meadow=bytes([240])*len(empty), Riverbed=empty, Trail=empty)
        profile = dict(townId='TWN-000802', stepM=.35, density=.9, edgeFadeM=3, seed=802, patches=[(0,0,8)])
        original = SimpleNamespace(geometry=geometry,applied=layers,manual=empty)
        _,x,y,*_ = next(settlement_candidates(geometry,layers,empty,profile))
        inside = round(y+12)*25+round(x+12)
        with patch('pcg_groundcover.update') as update:
            outside = SimpleNamespace(**{**vars(original),'manual':bytes([1])+empty[1:]})
            update_settlement(None,None,[],outside,empty,profile,print,previous=original)
            update.assert_not_called()
            stroke = bytearray(empty)
            stroke[inside] = 1
            edited = SimpleNamespace(**{**vars(original),'manual':stroke})
            update_settlement(None,None,[],edited,empty,profile,print,previous=original)
            update.assert_called_once()
            self.assertEqual(update.call_args.args[5],bytes(stroke))

    def test_settlement_delta_removes_the_empty_tile_and_excludes_unchanged_tiles(self):
        width, height = 201, 21
        geometry = {'origin': [-100, 0], 'size': [width, height], 'spacing': 1}
        empty = bytes(width * height)
        meadow = bytes([240]) * len(empty)
        layers = dict(Meadow=meadow, Riverbed=empty, Trail=empty)
        profile = dict(townId='TWN-000802', stepM=.35, density=.9, edgeFadeM=2, seed=802,
                       patches=[(-80,10,4), (80,10,4)])
        original = SimpleNamespace(geometry=geometry,applied=layers,manual=empty)
        prefix, _ = placement_identity(settlement=profile)
        initial = placement_tiles(settlement_candidates(geometry,layers,empty,profile),settlement=profile)
        self.assertEqual(set(initial),{prefix+'-2_0',prefix+'1_0'})
        stroke = bytes(1 if i % width > 100 else 0 for i in range(len(empty)))
        edited = SimpleNamespace(geometry=geometry,applied=layers,manual=stroke)
        with patch('pcg_groundcover.update') as update:
            update_settlement(None,None,[],edited,empty,profile,print,previous=original)
            self.assertEqual(update.call_args.kwargs['tile_delta'],{prefix+'1_0': []})
            update.reset_mock()
            update_settlement(None,None,[],edited,empty,profile,print,previous=original,verify=True)
            self.assertIsNone(update.call_args.kwargs['tile_delta'])
