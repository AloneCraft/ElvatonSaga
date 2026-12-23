from math import cos, radians, sin
from pathlib import Path
from types import SimpleNamespace
from unittest import TestCase
from unittest.mock import patch

from ground_chapter import chapter, read
from paint_masks import PaintState
from river_margin import mask, points
from river_reach import resolve, synchronize
from river_stone_bars import deposits
from river_stone_surface import changed as wetness_changed, wetness


class TestRiverReach(TestCase):
    def test_distance_and_heading_follow_the_selected_river(self):
        sketch = {'rivers': [dict(id='RIV-42',dry=True,widthM=18,
                                  points=[dict(x=1,y=2),dict(x=21,y=2),dict(x=21,y=42)])]}
        upstream = resolve(sketch,'Upper','RIV-42',10,24)
        downstream = resolve(sketch,'Lower','RIV-42',35,32)
        self.assertEqual((upstream.center,upstream.yaw),((11.,2.),0.))
        self.assertEqual((downstream.center,downstream.yaw),((21.,17.),90.))
        self.assertEqual(downstream.half_width,16)
        self.assertNotEqual(upstream.tag,downstream.tag)
        with self.assertRaises(ValueError):
            resolve(sketch,'Lower','RIV-42',61,32)
        sketch['rivers'][0]['dry'] = False
        with self.assertRaises(ValueError):
            resolve(sketch,'Lower','RIV-42',35,32)

    def test_existing_w1_paint_drives_a_second_reach(self):
        tools = Path(__file__).parent
        registry = tools/'Registration'
        root = tools.parents[1]
        data = read(registry/'W1PaintState.json')
        state = PaintState.restore(data['data'])
        geometry,_,_,excluded = chapter(root,registry,[])
        self.assertEqual(state.geometry,geometry)
        reach = resolve(read(root/'WorldData/W1/sketch.json'),'Upstream','RIV-001642',90,32)
        protected = mask(excluded,state.manual)
        options = dict(with_driftwood=True,debris_profile=data['river_debris_profile'],**reach.distribution)
        placed = list(points(geometry,state.applied,protected,**options))
        self.assertTrue(any(row[0]=='MossyLog' for row in placed))
        options['debris_profile'] = dict(options['debris_profile'],wrackDensity=1.)
        dense = list(points(geometry,state.applied,protected,**options))
        self.assertEqual(placed,dense[:len(placed)])
        extra = dense[len(placed):]
        self.assertEqual({row[0] for row in extra},
                         {'MossyLog','HovsBeachRock','DeadLeaves_04','DeadLeaves_10'})
        blocked = dict(state.applied,Trail=bytes([255])*len(protected))
        self.assertFalse(list(points(geometry,blocked,protected,**options)))
        placed = dense
        self.assertEqual(placed,list(points(geometry,state.applied,protected,**options)))
        self.assertFalse(list(points(geometry,state.applied,bytes([1])*len(protected),**options)))
        yaw = radians(reach.yaw)
        c,s = cos(yaw),sin(yaw)
        cx,cy = reach.center
        for _,x,y,_,_ in placed:
            self.assertLess(abs(c*(x-cx)+s*(y-cy)),reach.half_length)
            self.assertLess(abs(-s*(x-cx)+c*(y-cy)),reach.half_width)

    def test_brush_save_updates_only_the_affected_reach(self):
        sketch = {'rivers': [dict(id='RIV-42',dry=True,widthM=18,
                                  points=[dict(x=0,y=0),dict(x=100,y=0)])]}
        records = {key:dict(river='RIV-42',distance_m=distance,length_m=24,profile={},counts={'MossyLog':1})
                   for key,distance in [('Upper',20),('Lower',80)]}
        previous = SimpleNamespace(geometry={},applied={'Riverbed':b'\xff'},manual=b'\0')
        edited = SimpleNamespace(geometry={},applied={'Riverbed':b'\0'},manual=b'\1')
        api = SimpleNamespace(get_all_level_actors=lambda:[])
        u = SimpleNamespace(get_editor_subsystem=lambda _:api,EditorActorSubsystem=None)

        def placements(_, layers, excluded, *, frame, **options):
            if frame['position_m'][0] == 80 or not excluded[0]:
                return [('MossyLog', *frame['position_m'], 1, 0)]
            return []

        with (patch('river_margin.points', side_effect=placements),
              patch('river_margin.verify', return_value={'MossyLog':1}) as verify,
              patch('river_margin.install', return_value={}) as install):
            exported = synchronize(u,None,sketch,records,edited,b'\0',previous=previous,export_only=True)
            self.assertEqual(exported['Upper']['counts'],{})
            install.assert_not_called()
            verify.side_effect = [{}, RuntimeError('手直しのある区間')]
            with self.assertRaisesRegex(RuntimeError,'手直し'):
                synchronize(u,None,sketch,records,edited,b'\0',previous=previous)
            install.assert_not_called()
            verify.side_effect = None
            saved = synchronize(u,None,sketch,records,edited,b'\0',previous=previous)
            self.assertEqual(saved,exported)
            self.assertEqual(saved['Lower'],records['Lower'])
            install.assert_called_once()
            self.assertEqual(install.call_args.kwargs['reach'].region_id,'Upper')

    def test_reach_names_are_case_insensitive(self):
        with self.assertRaisesRegex(ValueError,'重複'):
            synchronize(None,None,{}, {'Upper':{},'upper':{}},None,b'')

    def test_saved_stones_are_verified_without_retracing_the_scene(self):
        sketch = {'rivers': [dict(id='RIV-42',dry=True,widthM=18,
                                  points=[dict(x=0,y=0),dict(x=100,y=0)])]}
        counts = {'SM_EvsWaterworn_v2_0':3}
        records = {'Middle':dict(river='RIV-42',distance_m=50,length_m=24,profile={},
                                 counts={},stone_bars=counts,wet_stones=True)}
        saved = SimpleNamespace(geometry={},applied={},manual=b'\0')
        actor = SimpleNamespace(get_actor_label=lambda:'Pebbles',actor_has_tag=lambda _:False)
        api = SimpleNamespace(get_all_level_actors=lambda:[actor])
        u = SimpleNamespace(get_editor_subsystem=lambda _:api,EditorActorSubsystem=None)
        with (patch('river_margin.points',return_value=[]),
              patch('river_margin.verify',return_value={}),
              patch('river_stone_bars.owner',return_value=actor),
              patch('river_stone_bars.update_surface') as surface,
              patch('river_stone_bars.placed') as trace):
            self.assertEqual(synchronize(u,None,sketch,records,saved,b'\0',verify_only=True),records)
            surface.assert_called_once_with(u,actor,saved.geometry,saved.applied,counts,enabled=True,verify=True)
            surface.side_effect = RuntimeError('保存した礫の内訳が一致しません')
            with self.assertRaisesRegex(RuntimeError,'内訳'):
                synchronize(u,None,sketch,records,saved,b'\0',verify_only=True)
            trace.assert_not_called()

    def test_shingle_uses_the_reach_flow_and_keeps_painted_clearings(self):
        sketch = {'rivers': [dict(id='RIV-42',dry=True,widthM=14,
                                  points=[dict(x=0,y=0),dict(x=0,y=100)])]}
        reach = resolve(sketch,'Middle','RIV-42',50,24)
        shape = {'origin':[-20,20],'size':[41,61],'spacing':1}
        cells = 41*61
        layers = {'Riverbed':b'\xff'*cells,'RiverMoisture':b'\x80'*cells,'Trail':b'\0'*cells}
        excluded = bytes(cells)
        stones = list(deposits(shape,layers,excluded,reach=reach))
        self.assertGreater(len(stones),100)
        self.assertEqual(stones,list(deposits(shape,layers,excluded,reach=reach)))
        self.assertTrue(all(abs(x)<7 and 38<y<62 for _,x,y,*_ in stones))
        rules = bytes(int(j<31) for j in range(61) for _ in range(41))
        cleared = list(deposits(shape,layers,rules,reach=reach))
        self.assertEqual(cleared,[row for row in stones if round(row[2]-20)>=31])

    def test_pebble_wetness_respects_painted_moisture_and_grid(self):
        grid = {'origin':[20,-10],'size':[2,2],'spacing':2}
        x,y = 20.75,-9.25
        full = wetness(grid,{'RiverMoisture':b'\xff'*4},x,y)
        part = wetness(grid,{'RiverMoisture':b'\xff\x00\xff\x00'},x,y)
        self.assertGreater(full,part)
        self.assertGreater(part,0)
        self.assertEqual(wetness(grid,{'RiverMoisture':b'\x00'*4},x,y),0)
        self.assertEqual(wetness(grid,{'RiverMoisture':b'\xff'*4},x-100,y),0)

    def test_wetness_only_edit_updates_the_existing_pebble(self):
        grid = {'origin':[0,0],'size':[2,2],'spacing':2}
        stone = SimpleNamespace(
            get_editor_property=lambda key: {
                'static_mesh':SimpleNamespace(get_name=lambda:'SM_EvsWaterworn_v2_0'),
                'per_instance_sm_custom_data':[0.]
            }[key],
            get_instance_count=lambda:1,
            get_instance_transform=lambda *_:SimpleNamespace(translation=SimpleNamespace(x=75,y=75)),
        )
        actor = SimpleNamespace(get_components_by_class=lambda _: [stone])
        u = SimpleNamespace(HierarchicalInstancedStaticMeshComponent=None)
        self.assertFalse(wetness_changed(u,actor,grid,{'RiverMoisture':b'\0'*4}))
        self.assertTrue(wetness_changed(u,actor,grid,{'RiverMoisture':b'\xff'*4}))
